#ifndef WORKER_H_CCPLATFORM
#define WORKER_H_CCPLATFORM
#include <stdint.h>
#include <atomic>
#include <chrono>
#include <deque>
#include <functional>
#include <map>
#include <memory>
#include <string>
#include <tuple>
#include <type_traits>
#include <unordered_map>
#include <utility>
#include <vector>
#include "../thread/IThread.h"
#include "../lock/ILock.h"
#include "../command/CommandTypes.h"
#include "../command/ICommand.h"
#include "../message/IMessage.h"
#include "../peermgmt/IPeer.h"
#include "Event.h"
#include "Context.h"
#include "TimerHeap.h"
#include "TxLedger.h"
#include "ISender.h"
#include "JobResult.h"
#include "BlockingPool.h"
#include "WorkerConfig.h"

namespace CCWorker {
	// Snapshot of one worker's counters (WorkerManagement::getStats). Counters only grow.
	struct WorkerStats {
		uint16_t index = 0;
		size_t   liveCommands = 0;            // load(): live commands + pending Start events
		size_t   queueLength = 0;             // now
		size_t   queueHighWater = 0;          // max queue length seen right after a push
		uint64_t droppedStart = 0, droppedMessage = 0, droppedReply = 0, droppedJobResult = 0;
		std::map<uint16_t, uint64_t> droppedStartByMsgId;   // Start whose initial is an IIPBaseMessage
		int64_t  lastDropUnixMs = 0;          // system_clock, 0 = never
		uint64_t dropWarnings = 0;            // WARN lines written for drops
		uint64_t callbacks = 0;               // callbacks run (guarded)
		uint64_t slowCallbacks = 0;           // longer than slowCallbackMs
		uint64_t maxCallbackUs = 0;
		uint64_t currentCallbackUs = 0;       // 0 if idle; how long the running callback has been running
		uint64_t timersFired = 0, lateTimers = 0, maxTimerLagUs = 0;
	};

	// One thread with an event queue. Owns its commands: they are built, called and destroyed
	// on this thread only.
	class Worker {
		public:
			// pool: where runBlocking() submits jobs; may be null (runBlocking then returns 0).
			// It must outlive this worker's use of it (WorkerManagement stops it first).
			// cfg: queueLimit, dropWarnIntervalMs (and the metric thresholds) are copied.
			explicit Worker(uint16_t index, BlockingPool* pool = nullptr, const WorkerConfig& cfg = WorkerConfig());
			~Worker();                              // calls stop()
			Worker(const Worker&) = delete;
			Worker& operator=(const Worker&) = delete;

			void     start();
			// Idempotent. Stops the loop, calls onShutdown of every live command, drops queued events
			// and destroys every command on the worker thread, then joins it. Must not be called from this worker's own thread.
			void     stop();
			// Any thread. false (event freed, outside the lock) if not running or the queue is full
			// (queueLimit events queued). A full queue counts the drop and WARNs at most once
			// per dropWarnIntervalMs.
			bool     post(Event ev);
			WorkerStats stats() const;              // any thread
			// steady_clock nanoseconds when the running callback started; 0 if idle. Any thread.
			int64_t  callbackStartNs() const { return mCallbackStartNs.load(); }
			uint16_t index() const { return mIndex; }
			size_t   load() const { return mLoad.load(); }   // live commands + pending Start events
			void     addLoad() { mLoad.fetch_add(1); }        // create() calls this before posting Start
			void     subLoad() { mLoad.fetch_sub(1); }

			// Worker thread only (called through Context). Elsewhere: logs an error and returns 0 / does nothing.
			uint64_t startTimer (CCCommand::CmdId cmd, uint64_t ms);
			void     cancelTimer(CCCommand::CmdId cmd, uint64_t timerId);
			// Worker thread only. See Context::sendRequest / reply / requestPeer / sendNotify.
			uint64_t sendRequest(CCCommand::CmdId cmd, std::unique_ptr<CCMessage::IIPBaseMessage> req,
			                     const CCPeer::PeerPtr& to, uint64_t timeoutMs);
			bool     reply      (CCCommand::CmdId cmd, std::unique_ptr<CCMessage::IIPBaseMessage> rsp);
			CCPeer::PeerPtr requestPeer(CCCommand::CmdId cmd) const;
			bool     sendNotify (std::unique_ptr<CCMessage::IIPBaseMessage> msg, const CCPeer::PeerPtr& to);
			// Worker thread only. See Context::runBlocking.
			uint64_t runBlocking(CCCommand::CmdId cmd, BlockingFn fn, uint64_t timeoutMs);

		private:
			friend void* workerThreadMain(void* usrData);
			void run();
			void dispatch(Event& ev);
			void dispatchStart(Event& ev);
			void dispatchReply(Event& ev);
			void dispatchJobResult(Event& ev);
			void dispatchTimers();
			void stopCommand(CCCommand::CmdId id);   // cancelAll, ledger commandStopped, erase, subLoad
			template <class F> int guarded(CCCommand::CmdId id, F&& call);
			int  invoke(CCCommand::ICommand& cmd, Event& ev);
			void dropEvents(std::deque<Event>& events);
			void shutdownCommands();                 // onShutdown of every live command, once each
			void destroyAllCommands();

			const uint16_t                  mIndex;
			std::atomic<size_t>             mLoad{0};

			// Shared with posting threads: guarded by mLock.
			std::unique_ptr<CCLock::ILock>      mLock;
			std::unique_ptr<CCLock::ICondition> mCond;
			std::deque<Event>                   mQueue;
			bool                                mRunning = false;
			size_t                              mQueueHighWater = 0;
			std::map<uint16_t, uint64_t>        mDropByMsgId;
			bool                                mOverloaded = false;     // dropped since the last swap
			uint64_t                            mDropsSinceWarn = 0;
			bool                                mDropWarned = false;     // mLastDropWarn is set
			std::chrono::steady_clock::time_point mLastDropWarn;

			// Fixed at construction.
			const size_t                        mQueueLimit;             // 0 = unlimited
			const std::chrono::milliseconds     mDropWarnInterval;
			const std::chrono::milliseconds     mSlowCallback;
			const std::chrono::milliseconds     mLateTimer;

			// Counters: written by posting threads or the worker thread, read by any thread.
			std::atomic<uint64_t>               mDroppedStart{0};
			std::atomic<uint64_t>               mDroppedMessage{0};
			std::atomic<uint64_t>               mDroppedReply{0};
			std::atomic<uint64_t>               mDroppedJobResult{0};
			std::atomic<int64_t>                mLastDropUnixMs{0};
			std::atomic<uint64_t>               mDropWarnings{0};
			std::atomic<uint64_t>               mCallbacks{0};
			std::atomic<uint64_t>               mSlowCallbacks{0};
			std::atomic<uint64_t>               mMaxCallbackUs{0};
			std::atomic<int64_t>                mCallbackStartNs{0};     // 0 = idle
			std::atomic<uint64_t>               mTimersFired{0};
			std::atomic<uint64_t>               mLateTimers{0};
			std::atomic<uint64_t>               mMaxTimerLagUs{0};

			// Slow-callback WARN rate limit: worker thread only.
			bool                                  mSlowWarned = false;
			uint64_t                              mSlowSinceWarn = 0;
			std::chrono::steady_clock::time_point mLastSlowWarn;
			bool                                  mTimerOomWarned = false;   // collectExpired hit bad_alloc: rate-limited WARN
			std::chrono::steady_clock::time_point mLastTimerOomWarn;

			// Worker thread only.
			struct CommandSlot {
				std::unique_ptr<CCCommand::ICommand> cmd;
				RequestOrigin                        origin;   // reply() / requestPeer(); goes away with the slot
			};
			std::deque<Event>                                                          mBatch;   // swapped with mQueue under mLock; built here so run() allocates nothing
			std::unordered_map<CCCommand::CmdId, CommandSlot>                          mCmds;
			TimerHeap                                                                  mTimers;
			std::vector<TimerHeap::Fired>                                              mFired;   // reused buffer
			TxLedger                                                                   mLedger;  // keep AFTER mTimers: borrows it at construction

			bool                                mShuttingDown = false;   // worker thread only: onShutdown phase

			BlockingPool* const                 mPool;   // not owned; may be null

			std::unique_ptr<CCThread::IThread>  mThread;
	};

	namespace detail {
		// Type create() stores for one argument: a decayed copy; std::reference_wrapper<U> is
		// unwrapped to a copy of U, so nothing on the caller's stack is used on the worker thread.
		template <class A> struct StoredArg { using type = A; };
		template <class U> struct StoredArg<std::reference_wrapper<U>> { using type = std::remove_cv_t<U>; };
		template <class A> using StoredArgT = typename StoredArg<std::decay_t<A>>::type;
	}

	// Process-wide set of workers. All static functions may be called from any thread,
	// including from inside a command callback -- except Shutdown().
	//
	// Calling Shutdown() on a worker thread (from a command callback or a command destructor)
	// is not allowed: it is detected, logged as an error and ignored.
	//
	// Call Init() once at startup and Shutdown() before returning from main(): workers and
	// their commands must be gone before static objects are destroyed.
	class WorkerManagement {
		public:
			~WorkerManagement();

			// No-op if already initialised. Same as Init(cfg) with cfg.numberWorker = numberWorker and
			// the other fields at their defaults; 0 is treated as 1.
			static void Init(uint16_t numberWorker);
			static void Init(const WorkerConfig& cfg);
			// Stops the monitor thread, then the blocking pool (queued jobs are dropped, running jobs are waited for), then
			// stops and joins every worker: each live command gets onShutdown once, then is destroyed.
			// create() returns an invalid ref from the start of Shutdown(). Init can be called again afterwards.
			// Standard order in an app: MessageRouter::Stop() (no new events from the network), then
			// Shutdown() (onShutdown may still send), then MessageRouter::Close() (close the endpoints).
			// Must be called before returning from main(). Not allowed on a worker thread or a
			// blocking-pool thread: there it logs an error and returns without doing anything.
			static void Shutdown();

			// Any thread. True between Init() with blockingThreads > 0 and Shutdown(): without a
			// blocking pool Context::runBlocking() returns 0.
			static bool hasBlockingPool();

			// Builds T from copies of args... on the least-loaded worker, then calls onStart(initial).
			// The copies are taken here, at create() time: std::ref(x) passes a copy of x, not a reference.
			// Returns an invalid ref (id == 0) if not initialised / shutting down; initial is freed then.
			// A command that has to reply must be built with createFromRequest() (also true for createIn()).
			template <class T, class... Args>
			static CCCommand::CommandRef create(std::unique_ptr<CCMessage::IMessage> initial, Args&&... args);
			// Like create(), but picks the least-loaded worker of the named group (WorkerConfig::groups).
			// Unknown or empty group: logs ERROR, returns an invalid ref, initial is freed.
			template <class T, class... Args>
			static CCCommand::CommandRef createIn(const std::string& group,
			                                      std::unique_ptr<CCMessage::IMessage> initial, Args&&... args);

			// Delivers ev to the command ref (ev.cmd is set to ref.id). Start and Reply events are
			// rejected: use create() and deliverReply(). Returns false if the event could not be
			// queued (it is freed). true does not mean the command still exists: events for a
			// finished command are dropped.
			static bool post(CCCommand::CommandRef ref, Event ev);
			// Like create(), with req as the initial message, and records `from` and req's TID as the
			// command's origin, so Context::reply works (only if req's MsgID is a request).
			// A null req returns an invalid ref. A null from creates the command without an origin
			// (reply returns false).
			template <class T, class... Args>
			static CCCommand::CommandRef createFromRequest(std::unique_ptr<CCMessage::IIPBaseMessage> req,
			                                               CCPeer::PeerPtr from, Args&&... args);
			static void SetSender(std::shared_ptr<ISender> sender);
			static std::shared_ptr<ISender> GetSender();
			// Queues a Reply. Rejects a null message. Does not go through post().
			static bool deliverReply(CCCommand::CommandRef ref, uint64_t tid,
			                         std::unique_ptr<CCMessage::IMessage> msg);
			static bool sendMessage(CCCommand::CommandRef ref, std::unique_ptr<CCMessage::IMessage> msg);
			// Queues a JobResult (result may be null). Called by the job runBlocking() submits;
			// does not go through post(). false (result freed) if it cannot be queued. Never throws.
			static bool deliverJobResult(CCCommand::CommandRef ref, uint64_t jobId, std::unique_ptr<JobResult> result);

			// One entry per worker, by index. Empty if not initialised. Any thread.
			static std::vector<WorkerStats> getStats();
			// One INFO line per worker. Nothing if not initialised. Any thread.
			static void logStats();

		private:
			explicit WorkerManagement(const WorkerConfig& cfg);
			template <class T, class... Args>
			static CommandFactory makeFactory(Args&&... args);
			// group: nullptr = any worker, else the workers of that group.
			static CCCommand::CommandRef startCommand(CommandFactory factory,
			                                          std::unique_ptr<CCMessage::IMessage> initial,
			                                          const std::string* group = nullptr,
			                                          RequestOrigin origin = {});
			// among: nullptr = every worker.
			Worker* leastLoaded(const std::vector<Worker*>* among) const;
			std::vector<WorkerStats> collectStats() const;
			static void writeStats(const std::vector<WorkerStats>& stats);

			// Monitor thread (only if monitorIntervalMs > 0): reads worker counters and logs.
			// It never calls into a worker's commands. stopMonitor() is idempotent.
			friend void* monitorThreadMain(void* usrData);
			void monitorRun();
			void stopMonitor();
			const uint64_t                      mMonitorIntervalMs;
			const uint64_t                      mStuckWorkerMs;
			const uint64_t                      mStatsLogIntervalMs;
			std::unique_ptr<CCLock::ILock>      mMonitorLock;
			std::unique_ptr<CCLock::ICondition> mMonitorCond;
			bool                                mMonitorStopping = false;   // guarded by mMonitorLock
			std::unique_ptr<CCThread::IThread>  mMonitorThread;             // null: no monitor

			// Declared before mWorkers: destroyed after them. The destructor stops it first.
			std::unique_ptr<BlockingPool>        mPool;   // null when cfg.blockingThreads == 0
			std::vector<std::unique_ptr<Worker>> mWorkers;
			std::map<std::string, std::vector<Worker*>> mGroups;   // fixed after construction

			// Read with std::atomic_load, written with std::atomic_store / std::atomic_exchange.
			static std::shared_ptr<WorkerManagement> sInstance;
			static std::shared_ptr<ISender>          sSender;
			static std::atomic<CCCommand::CmdId>     sNextCmdId;
	};

	template <class T, class... Args>
	CommandFactory WorkerManagement::makeFactory(Args&&... args) {
		static_assert(std::is_base_of<CCCommand::ICommand, T>::value, "T must derive from CCCommand::ICommand");
		return [packed = std::tuple<detail::StoredArgT<Args>...>(std::forward<Args>(args)...)]() {
			return std::apply([](const auto&... a) -> std::unique_ptr<CCCommand::ICommand> {
				return std::make_unique<T>(a...);
			}, packed);
		};
	}

	template <class T, class... Args>
	CCCommand::CommandRef WorkerManagement::create(std::unique_ptr<CCMessage::IMessage> initial, Args&&... args) {
		return startCommand(makeFactory<T>(std::forward<Args>(args)...), std::move(initial));
	}

	template <class T, class... Args>
	CCCommand::CommandRef WorkerManagement::createIn(const std::string& group,
	                                                 std::unique_ptr<CCMessage::IMessage> initial, Args&&... args) {
		return startCommand(makeFactory<T>(std::forward<Args>(args)...), std::move(initial), &group);
	}

	template <class T, class... Args>
	CCCommand::CommandRef WorkerManagement::createFromRequest(std::unique_ptr<CCMessage::IIPBaseMessage> req,
	                                                          CCPeer::PeerPtr from, Args&&... args) {
		if (!req) return CCCommand::CommandRef{};
		RequestOrigin origin;
		origin.tid = req->getTID();
		if (CCMessage::msgKindOf(req->getMsgID()) == CCMessage::MsgKind::Request)
			origin.replyId = static_cast<uint16_t>((req->getMsgID() & MSG_BASE_MSK) | MSG_BASE_REPLY_MSK);
		origin.from = std::move(from);
		return startCommand(makeFactory<T>(std::forward<Args>(args)...), std::move(req),
		                    nullptr, std::move(origin));
	}
}

#endif
