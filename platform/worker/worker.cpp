#include "worker.h"
#include <exception>
#include <new>
#include <vector>
#include "../log/ILog.h"

using namespace CCThread ;
using namespace CCLock ;

namespace CCWorker {
	// ---------------------------------------------------------------- Worker

	namespace {
		// The worker whose loop runs on this thread (set for the whole of run(), including the
		// final command destruction); nullptr on any other thread.
		thread_local const Worker* tCurrentWorker = nullptr;
	}

	void* workerThreadMain(void* usrData) {
		IThread* thread = static_cast<IThread*>(usrData);
		Worker* worker = static_cast<Worker*>(thread->getUsrData());
		if (worker != nullptr) {
			tCurrentWorker = worker;
			worker->run();
			tCurrentWorker = nullptr;
		}
		return nullptr;
	}

	Worker::Worker(uint16_t index, BlockingPool* pool, const WorkerConfig& cfg)
		: mIndex(index),
		  mLock(LockFactory::createLock(STD_MUTEX_LOCK)),
		  mCond(LockFactory::createCondition()),
		  mQueueLimit(cfg.queueLimit),
		  mDropWarnInterval(cfg.dropWarnIntervalMs),
		  mSlowCallback(cfg.slowCallbackMs),
		  mLateTimer(cfg.lateTimerMs),
		  mLedger(index, mTimers),
		  mPool(pool),
		  mThread(ThreadFactory::createThread(STD_THREAD, workerThreadMain, this, nullptr, 0)) {
	}

	Worker::~Worker() {
		stop();
	}

	void Worker::start() {
		{
			LockGuard g(*mLock);
			if (mRunning) return;
			mRunning = true;
		}
		mThread->start();
	}

	void Worker::stop() {
		{
			LockGuard g(*mLock);
			mRunning = false;
			mCond->notifyAll();
		}
		mThread->join();
	}

	bool Worker::post(Event ev) {
		// A dropped ev is not moved from: it is destroyed when this function returns, after the
		// lock block below. Nothing is logged or freed while mLock is held.
		bool     logWarn = false;
		uint64_t dropsInWindow = 0;
		{
			LockGuard g(*mLock);
			if (!mRunning) return false;
			if (mQueueLimit == 0 || mQueue.size() < mQueueLimit) {
				mQueue.push_back(std::move(ev));
				if (mQueue.size() > mQueueHighWater) mQueueHighWater = mQueue.size();
				mCond->notifyOne();
				return true;
			}
			switch (ev.type) {
				case EventType::Start: {
					mDroppedStart.fetch_add(1);
					auto* ip = dynamic_cast<const CCMessage::IIPBaseMessage*>(ev.msg.get());
					if (ip != nullptr) ++mDropByMsgId[ip->getMsgID()];
					break;
				}
				case EventType::Message:   mDroppedMessage.fetch_add(1); break;
				case EventType::Reply:     mDroppedReply.fetch_add(1); break;
				case EventType::JobResult: mDroppedJobResult.fetch_add(1); break;
			}
			mLastDropUnixMs.store(std::chrono::duration_cast<std::chrono::milliseconds>(
				std::chrono::system_clock::now().time_since_epoch()).count());
			++mDropsSinceWarn;
			mOverloaded = true;
			auto now = std::chrono::steady_clock::now();
			if (!mDropWarned || now - mLastDropWarn >= mDropWarnInterval) {
				logWarn        = true;
				dropsInWindow  = mDropsSinceWarn;
				mDropsSinceWarn = 0;
				mDropWarned    = true;
				mLastDropWarn  = now;
				mDropWarnings.fetch_add(1);
			}
		}
		if (logWarn)
			LogPrint(WARN_LOG, "worker %u: queue full (%zu), dropped %llu event(s) in the last window",
			         (unsigned)mIndex, mQueueLimit, (unsigned long long)dropsInWindow);
		return false;
	}

	WorkerStats Worker::stats() const {
		WorkerStats s;
		s.index        = mIndex;
		s.liveCommands = load();
		{
			LockGuard g(*mLock);
			s.queueLength         = mQueue.size();
			s.queueHighWater      = mQueueHighWater;
			s.droppedStartByMsgId = mDropByMsgId;
		}
		s.droppedStart     = mDroppedStart.load();
		s.droppedMessage   = mDroppedMessage.load();
		s.droppedReply     = mDroppedReply.load();
		s.droppedJobResult = mDroppedJobResult.load();
		s.lastDropUnixMs   = mLastDropUnixMs.load();
		s.dropWarnings     = mDropWarnings.load();
		s.callbacks        = mCallbacks.load();
		s.slowCallbacks    = mSlowCallbacks.load();
		s.maxCallbackUs    = mMaxCallbackUs.load();
		int64_t start = mCallbackStartNs.load();
		if (start != 0) {
			int64_t nowNs = std::chrono::duration_cast<std::chrono::nanoseconds>(
				std::chrono::steady_clock::now().time_since_epoch()).count();
			s.currentCallbackUs = nowNs > start ? static_cast<uint64_t>((nowNs - start) / 1000) : 0;
			if (s.currentCallbackUs == 0) s.currentCallbackUs = 1;   // running: never reported as idle
		}
		s.timersFired      = mTimersFired.load();
		s.lateTimers       = mLateTimers.load();
		s.maxTimerLagUs    = mMaxTimerLagUs.load();
		return s;
	}

	void Worker::run() {
		std::deque<Event>& batch = mBatch;       // member: no allocation outside guarded on this thread
		for (;;) {
			bool running;
			bool recovered = false;
			uint64_t unreported = 0;
			{
				LockGuard g(*mLock);
				while (mQueue.empty() && mRunning) {
					TimerHeap::Clock::time_point deadline;
					if (mTimers.nextDeadline(deadline)) {
						if (!mCond->waitUntil(*mLock, deadline)) break;   // deadline reached
					} else {
						mCond->wait(*mLock);
					}
				}
				running = mRunning;
				batch.swap(mQueue);
				if (mOverloaded) {                   // the queue is empty now: well below 80% of the limit
					mOverloaded = false;
					recovered = true;
					unreported = mDropsSinceWarn;   // drops after the last WARN, else never logged
					mDropsSinceWarn = 0;
				}
			}
			if (recovered && running)
				LogPrint(INFO_LOG, "worker %u: queue below 80%% of limit again (%llu drop(s) since the last WARN)",
				         (unsigned)mIndex, (unsigned long long)unreported);
			if (!running) break;
			for (auto& ev : batch) dispatch(ev);   // events before timers
			batch.clear();
			dispatchTimers();
		}
		// Shutdown, all on this thread: onShutdown of each live command, then queued events are
		// dropped and live commands destroyed. post() fails from now on (mRunning is false).
		shutdownCommands();
		dropEvents(batch);
		{
			{
				LockGuard g(*mLock);
				batch.swap(mQueue);                  // batch is empty after dropEvents; swap never allocates
			}
			dropEvents(batch);                       // normally empty; events freed here, outside the lock
		}
		destroyAllCommands();
	}

	void Worker::shutdownCommands() {
		mShuttingDown = true;
		auto shutdownOne = [this](CCCommand::CmdId id, CCCommand::ICommand& cmd) {
			guarded(id, [&](Context& ctx) {
				cmd.onShutdown(ctx);
				return CMD_CONTINUE;
			});                                      // return value ignored; an exception is only logged
		};
		std::vector<CCCommand::CmdId> ids;
		bool walkDirect = false;
		try {
			ids.reserve(mCmds.size());
			for (const auto& c : mCmds) ids.push_back(c.first);
		} catch (const std::bad_alloc&) {
			walkDirect = true;                       // no callback inside the handler: the exception object must not be visible
		}
		if (walkDirect) {
			// Out of memory: walk mCmds directly. Safe because nothing inserts into or erases from
			// mCmds during this phase (stopCommand and dispatchStart are not reachable from onShutdown;
			// the CMD_STOP result is ignored), so iterators stay valid and each command is visited once.
			for (auto& c : mCmds) shutdownOne(c.first, *c.second.cmd);
			return;
		}
		for (CCCommand::CmdId id : ids) {
			auto c = mCmds.find(id);
			if (c == mCmds.end()) continue;
			shutdownOne(id, *c->second.cmd);
		}
	}

	void Worker::dropEvents(std::deque<Event>& events) {
		for (auto& ev : events)
			if (ev.type == EventType::Start) subLoad();   // its command will never be built
		events.clear();
	}

	void Worker::destroyAllCommands() {
		mLedger.clearAll();                      // before the new heap: it renumbers timers from 1
		mTimers = TimerHeap();
		while (!mCmds.empty()) {
			auto it = mCmds.begin();
			std::unique_ptr<CCCommand::ICommand> cmd = std::move(it->second.cmd);
			mCmds.erase(it);
			cmd.reset();
			subLoad();
		}
	}

	void Worker::dispatch(Event& ev) {
		if (ev.type == EventType::Start) {
			dispatchStart(ev);
			return;
		}
		if (ev.type == EventType::Reply) {
			dispatchReply(ev);
			return;
		}
		if (ev.type == EventType::JobResult) {
			dispatchJobResult(ev);
			return;
		}
		auto it = mCmds.find(ev.cmd);
		if (it == mCmds.end()) return;           // command finished: drop, ev.msg is freed with the batch
		if (invoke(*it->second.cmd, ev) == CMD_STOP) stopCommand(ev.cmd);
	}

	void Worker::dispatchStart(Event& ev) {
		std::unique_ptr<CCCommand::ICommand> cmd;
		try {
			if (ev.factory) cmd = ev.factory();
		} catch (const std::exception& e) {
			LogPrint(ERROR_LOG, "worker %u: command %llu factory threw: %s",
			         (unsigned)mIndex, (unsigned long long)ev.cmd, e.what());
		} catch (...) {
			LogPrint(ERROR_LOG, "worker %u: command %llu factory threw an unknown exception",
			         (unsigned)mIndex, (unsigned long long)ev.cmd);
		}
		ev.factory = nullptr;                    // release the copied constructor arguments now
		if (!cmd || ev.cmd == 0 || mCmds.count(ev.cmd) != 0) {
			if (cmd) LogPrint(ERROR_LOG, "worker %u: duplicate or invalid command id %llu",
			                  (unsigned)mIndex, (unsigned long long)ev.cmd);
			cmd.reset();
			subLoad();
			return;
		}
		CCCommand::ICommand& ref = *cmd;
		decltype(mCmds)::iterator slot;
		try {
			// Inserts an empty slot first: if this throws, cmd is still owned here and destroyed once.
			slot = mCmds.try_emplace(ev.cmd).first;
		} catch (...) {
			LogPrint(ERROR_LOG, "worker %u: cannot register command %llu, dropped",
			         (unsigned)mIndex, (unsigned long long)ev.cmd);
			cmd.reset();
			subLoad();
			return;
		}
		slot->second.cmd    = std::move(cmd);        // noexcept
		slot->second.origin = std::move(ev.origin);  // noexcept
		if (invoke(ref, ev) == CMD_STOP) stopCommand(ev.cmd);
	}

	template <class F>
	int Worker::guarded(CCCommand::CmdId id, F&& call) {
		using std::chrono::steady_clock;
		const steady_clock::time_point t0 = steady_clock::now();
		int64_t startNs = std::chrono::duration_cast<std::chrono::nanoseconds>(t0.time_since_epoch()).count();
		mCallbackStartNs.store(startNs != 0 ? startNs : 1);
		int ret = CMD_STOP;
		{
			Context ctx(*this, id);
			try {
				ret = call(ctx);
			} catch (const std::exception& e) {
				LogPrint(ERROR_LOG, "worker %u: command %llu callback threw: %s -- stopping it",
				         (unsigned)mIndex, (unsigned long long)id, e.what());
				ret = CMD_STOP;
			} catch (...) {
				LogPrint(ERROR_LOG, "worker %u: command %llu callback threw an unknown exception -- stopping it",
				         (unsigned)mIndex, (unsigned long long)id);
				ret = CMD_STOP;
			}
		}
		const steady_clock::time_point t1 = steady_clock::now();
		mCallbackStartNs.store(0);
		mCallbacks.fetch_add(1);
		const steady_clock::duration took = t1 - t0;
		uint64_t us = static_cast<uint64_t>(std::chrono::duration_cast<std::chrono::microseconds>(took).count());
		uint64_t prev = mMaxCallbackUs.load();
		while (us > prev && !mMaxCallbackUs.compare_exchange_weak(prev, us)) {}
		if (took > mSlowCallback) {
			mSlowCallbacks.fetch_add(1);
			++mSlowSinceWarn;
			if (!mSlowWarned || t1 - mLastSlowWarn >= mDropWarnInterval) {
				LogPrint(WARN_LOG, "worker %u: command %llu callback took %llu ms (%llu slow callback(s) in the last window)",
				         (unsigned)mIndex, (unsigned long long)id, (unsigned long long)(us / 1000),
				         (unsigned long long)mSlowSinceWarn);
				mSlowWarned    = true;
				mLastSlowWarn  = t1;
				mSlowSinceWarn = 0;
			}
		}
		return ret;
	}

	int Worker::invoke(CCCommand::ICommand& cmd, Event& ev) {
		return guarded(ev.cmd, [&](Context& ctx) {
			switch (ev.type) {
				case EventType::Start:
					return cmd.onStart(ctx, ev.msg.get());
				case EventType::Message:
					if (!ev.msg) return CMD_CONTINUE;
					return cmd.onMessage(ctx, *ev.msg);
				case EventType::Reply:
					return CMD_CONTINUE;             // handled by dispatchReply, not invoke
				case EventType::JobResult:
					return CMD_CONTINUE;             // handled by dispatchJobResult, not invoke
			}
			return CMD_CONTINUE;
		});
	}

	void Worker::dispatchReply(Event& ev) {
		// Erased before the callback, so a second reply is dropped.
		if (!mLedger.matchReply(ev.tid, ev.cmd)) return;   // late, duplicate, or not ours
		auto cmd = mCmds.find(ev.cmd);
		if (cmd == mCmds.end() || !ev.msg) return;
		int ret = guarded(ev.cmd, [&](Context& ctx) {
			return cmd->second.cmd->onMessage(ctx, *ev.msg);
		});
		if (ret == CMD_STOP) stopCommand(ev.cmd);
	}

	void Worker::dispatchJobResult(Event& ev) {
		// Erased before the callback: exactly one outcome.
		if (!mLedger.matchJobResult(ev.jobId, ev.cmd)) return;   // late or command gone: result freed
		auto cmd = mCmds.find(ev.cmd);
		if (cmd == mCmds.end()) return;
		int ret = guarded(ev.cmd, [&](Context& ctx) {
			return cmd->second.cmd->onJobResult(ctx, ev.jobId, std::move(ev.result));
		});
		if (ret == CMD_STOP) stopCommand(ev.cmd);
	}

	void Worker::dispatchTimers() {
		mFired.clear();
		const TimerHeap::Clock::time_point now = TimerHeap::Clock::now();
		try {
			mTimers.collectExpired(now, mFired);                   // one snapshot per turn
		} catch (const std::bad_alloc&) {
			// Entries collected so far are in mFired; the rest stay in the heap and fire next turn.
			if (!mTimerOomWarned || now - mLastTimerOomWarn >= mDropWarnInterval) {
				LogPrint(WARN_LOG, "worker %u: out of memory collecting expired timers, deferring the rest",
				         (unsigned)mIndex);
				mTimerOomWarned   = true;
				mLastTimerOomWarn = now;
			}
		}
		for (const TimerHeap::Fired& f : mFired) {
			if (!mTimers.take(f.timerId)) continue;                // cancelled or taken earlier in this turn
			const TimerHeap::Clock::duration lag = now - f.deadline;
			uint64_t lagUs = lag.count() > 0
				? static_cast<uint64_t>(std::chrono::duration_cast<std::chrono::microseconds>(lag).count()) : 0;
			mTimersFired.fetch_add(1);
			uint64_t prev = mMaxTimerLagUs.load();
			while (lagUs > prev && !mMaxTimerLagUs.compare_exchange_weak(prev, lagUs)) {}
			if (lag > mLateTimer) mLateTimers.fetch_add(1);
			if (f.kind == TimerKind::ReplyTimeout) {
				if (!mLedger.matchReplyTimeout(f.arg, f.cmd)) {
					LogPrint(ERROR_LOG, "worker %u: orphan reply-timeout tid %llx",
					         (unsigned)mIndex, (unsigned long long)f.arg);
					continue;
				}
				auto cmd = mCmds.find(f.cmd);
				if (cmd == mCmds.end()) continue;
				int ret = guarded(f.cmd, [&](Context& ctx) {
					return cmd->second.cmd->onReplyTimeout(ctx, f.arg);
				});
				if (ret == CMD_STOP) stopCommand(f.cmd);
			} else if (f.kind == TimerKind::JobTimeout) {
				if (!mLedger.matchJobTimeout(f.arg, f.cmd)) {   // if true, a late result is now dropped
					LogPrint(ERROR_LOG, "worker %u: orphan job-timeout job %llu",
					         (unsigned)mIndex, (unsigned long long)f.arg);
					continue;
				}
				auto cmd = mCmds.find(f.cmd);
				if (cmd == mCmds.end()) continue;
				int ret = guarded(f.cmd, [&](Context& ctx) {
					return cmd->second.cmd->onJobTimeout(ctx, f.arg);
				});
				if (ret == CMD_STOP) stopCommand(f.cmd);
			} else {
				auto it = mCmds.find(f.cmd);
				if (it == mCmds.end()) continue;
				int ret = guarded(f.cmd, [&](Context& ctx) {
					return it->second.cmd->onTimeout(ctx, f.timerId);
				});
				if (ret == CMD_STOP) stopCommand(f.cmd);           // remaining timers of this cmd fail take()
			}
		}
	}

	void Worker::stopCommand(CCCommand::CmdId id) {
		mTimers.cancelAll(id);                   // first: no timer of id may outlive its ledger entry
		mLedger.commandStopped(id);
		auto it = mCmds.find(id);
		if (it == mCmds.end()) return;
		std::unique_ptr<CCCommand::ICommand> cmd = std::move(it->second.cmd);
		mCmds.erase(it);
		subLoad();
		cmd.reset();                             // destructor runs with mCmds and load already consistent
	}

	uint64_t Worker::startTimer(CCCommand::CmdId cmd, uint64_t ms) {
		if (tCurrentWorker != this) {
			LogPrint(ERROR_LOG, "worker %u: startTimer called off the worker thread", (unsigned)mIndex);
			return 0;
		}
		if (mShuttingDown) return 0;             // onShutdown: no timer would ever fire
		return mTimers.add(cmd, TimerHeap::Clock::now(), ms);
	}

	void Worker::cancelTimer(CCCommand::CmdId cmd, uint64_t timerId) {
		if (tCurrentWorker != this) {
			LogPrint(ERROR_LOG, "worker %u: cancelTimer called off the worker thread", (unsigned)mIndex);
			return;
		}
		mTimers.cancel(cmd, timerId);
	}

	uint64_t Worker::sendRequest(CCCommand::CmdId cmd, std::unique_ptr<CCMessage::IIPBaseMessage> req,
	                             const CCPeer::PeerPtr& to, uint64_t timeoutMs) {
		if (tCurrentWorker != this) {
			LogPrint(ERROR_LOG, "worker %u: sendRequest called off the worker thread", (unsigned)mIndex);
			return 0;
		}
		if (!req || CCMessage::msgKindOf(req->getMsgID()) != CCMessage::MsgKind::Request) {
			LogPrint(ERROR_LOG, "worker %u: sendRequest needs a request message", (unsigned)mIndex);
			return 0;
		}
		if (!to) {
			LogPrint(ERROR_LOG, "worker %u: sendRequest with no destination", (unsigned)mIndex);
			return 0;
		}
		std::shared_ptr<ISender> sender = WorkerManagement::GetSender();
		if (!sender) {
			LogPrint(ERROR_LOG, "worker %u: sendRequest with no sender", (unsigned)mIndex);
			return 0;
		}
		// onShutdown: fire and forget, no reply is awaited.
		return mLedger.sendRequest(cmd, *sender, *req, *to, timeoutMs, !mShuttingDown);
	}

	bool Worker::reply(CCCommand::CmdId cmd, std::unique_ptr<CCMessage::IIPBaseMessage> rsp) {
		if (tCurrentWorker != this) {
			LogPrint(ERROR_LOG, "worker %u: reply called off the worker thread", (unsigned)mIndex);
			return false;
		}
		if (!rsp || CCMessage::msgKindOf(rsp->getMsgID()) != CCMessage::MsgKind::Reply) {
			LogPrint(ERROR_LOG, "worker %u: reply needs a reply message", (unsigned)mIndex);
			return false;
		}
		auto it = mCmds.find(cmd);
		if (it == mCmds.end()) return false;
		// Stays valid across send(): the only re-entry send() may cause is post() / create(),
		// which never touches mCmds.
		RequestOrigin& origin = it->second.origin;
		if (!origin.from || origin.replyId == 0) {
			LogPrint(ERROR_LOG, "worker %u: reply from command %llu, which is not serving a request",
			         (unsigned)mIndex, (unsigned long long)cmd);
			return false;
		}
		if (rsp->getMsgID() != origin.replyId) {
			LogPrint(ERROR_LOG, "worker %u: reply id 0x%04x does not match request 0x%04x", (unsigned)mIndex,
			         (unsigned)rsp->getMsgID(),
			         (unsigned)((origin.replyId & MSG_BASE_MSK) | MSG_BASE_REQ_MSK));
			return false;
		}
		if (origin.replied) {
			LogPrint(ERROR_LOG, "worker %u: command %llu already replied to its request",
			         (unsigned)mIndex, (unsigned long long)cmd);
			return false;
		}
		std::shared_ptr<ISender> sender = WorkerManagement::GetSender();
		if (!sender) {
			LogPrint(ERROR_LOG, "worker %u: reply with no sender", (unsigned)mIndex);
			return false;
		}
		if (!mLedger.sendReply(*sender, *rsp, *origin.from, origin.tid)) return false;
		origin.replied = true;
		return true;
	}

	CCPeer::PeerPtr Worker::requestPeer(CCCommand::CmdId cmd) const {
		if (tCurrentWorker != this) {
			LogPrint(ERROR_LOG, "worker %u: requestPeer called off the worker thread", (unsigned)mIndex);
			return nullptr;
		}
		auto it = mCmds.find(cmd);
		if (it == mCmds.end()) return nullptr;
		return it->second.origin.from;
	}

	bool Worker::sendNotify(std::unique_ptr<CCMessage::IIPBaseMessage> msg, const CCPeer::PeerPtr& to) {
		if (tCurrentWorker != this) {
			LogPrint(ERROR_LOG, "worker %u: sendNotify called off the worker thread", (unsigned)mIndex);
			return false;
		}
		if (!msg || CCMessage::msgKindOf(msg->getMsgID()) != CCMessage::MsgKind::Notify) {
			LogPrint(ERROR_LOG, "worker %u: sendNotify needs a notify message", (unsigned)mIndex);
			return false;
		}
		if (!to) {
			LogPrint(ERROR_LOG, "worker %u: sendNotify with no destination", (unsigned)mIndex);
			return false;
		}
		std::shared_ptr<ISender> sender = WorkerManagement::GetSender();
		if (!sender) {
			LogPrint(ERROR_LOG, "worker %u: sendNotify with no sender", (unsigned)mIndex);
			return false;
		}
		return mLedger.sendNotify(*sender, *msg, *to);
	}

	uint64_t Worker::runBlocking(CCCommand::CmdId cmd, BlockingFn fn, uint64_t timeoutMs) {
		if (tCurrentWorker != this) {
			LogPrint(ERROR_LOG, "worker %u: runBlocking called off the worker thread", (unsigned)mIndex);
			return 0;
		}
		if (mShuttingDown) return 0;             // onShutdown: no result would ever be delivered
		if (!fn) {
			LogPrint(ERROR_LOG, "worker %u: runBlocking with an empty function", (unsigned)mIndex);
			return 0;
		}
		if (mPool == nullptr) {
			LogPrint(ERROR_LOG, "worker %u: runBlocking with no blocking pool", (unsigned)mIndex);
			return 0;
		}
		const uint64_t jobId = mLedger.newJobId();
		CCCommand::CommandRef ref;
		ref.worker = mIndex;
		ref.id     = cmd;
		// Never throws: fn's exceptions become a JobError; deliverJobResult does not throw.
		auto job = [fn = std::move(fn), ref, jobId]() mutable {
			std::unique_ptr<JobResult> r;
			try {
				r = fn();
			} catch (const std::exception& e) {
				r = std::make_unique<JobError>(e.what());
			} catch (...) {
				r = std::make_unique<JobError>("unknown exception");
			}
			WorkerManagement::deliverJobResult(ref, jobId, std::move(r));   // false: dropped, r freed
		};
		// Submit before arming the timer: the result is handled only after this callback
		// returns, by which time the ledger has the job.
		if (!mPool->submit(std::move(job))) {
			LogPrint(WARN_LOG, "worker %u: blocking pool full or stopped, job rejected", (unsigned)mIndex);
			return 0;
		}
		mLedger.armJob(cmd, jobId, timeoutMs);
		return jobId;
	}

	// ---------------------------------------------------------------- WorkerManagement

	std::shared_ptr<WorkerManagement> WorkerManagement::sInstance;
	std::shared_ptr<ISender>          WorkerManagement::sSender;
	std::atomic<CCCommand::CmdId>     WorkerManagement::sNextCmdId{1};

	void* monitorThreadMain(void* usrData) {
		IThread* thread = static_cast<IThread*>(usrData);
		WorkerManagement* wm = static_cast<WorkerManagement*>(thread->getUsrData());
		if (wm != nullptr) wm->monitorRun();
		return nullptr;
	}

	WorkerManagement::WorkerManagement(const WorkerConfig& cfg)
		: mMonitorIntervalMs(cfg.monitorIntervalMs),
		  mStuckWorkerMs(cfg.stuckWorkerMs),
		  mStatsLogIntervalMs(cfg.statsLogIntervalMs),
		  mMonitorLock(LockFactory::createLock(STD_MUTEX_LOCK)),
		  mMonitorCond(LockFactory::createCondition()) {
		uint16_t numberWorker = cfg.numberWorker == 0 ? 1 : cfg.numberWorker;
		if (cfg.blockingThreads > 0) {
			mPool = std::make_unique<BlockingPool>(cfg.blockingThreads, cfg.blockingQueueLimit);
			mPool->start();
		}
		for (uint16_t i = 0; i < numberWorker; ++i)
			mWorkers.push_back(std::make_unique<Worker>(i, mPool.get(), cfg));
		for (const auto& g : cfg.groups) {
			std::vector<Worker*>& members = mGroups[g.first];
			for (uint16_t idx : g.second) {
				if (idx >= mWorkers.size()) {
					LogPrint(WARN_LOG, "worker group '%s': index %u out of range (%u workers), ignored",
					         g.first.c_str(), (unsigned)idx, (unsigned)mWorkers.size());
					continue;
				}
				Worker* w = mWorkers[idx].get();
				bool dup = false;
				for (Worker* m : members) dup = dup || m == w;
				if (!dup) members.push_back(w);
			}
		}
		for (auto& w : mWorkers) w->start();
		if (mMonitorIntervalMs > 0) {
			mMonitorThread.reset(ThreadFactory::createThread(STD_THREAD, monitorThreadMain, this, nullptr, 0));
			mMonitorThread->start();
		}
	}

	WorkerManagement::~WorkerManagement() {
		stopMonitor();                           // monitor first: it reads the workers
		if (mPool) mPool->stop();                // pool next: no job may outlive the workers
		for (auto& w : mWorkers) w->stop();
	}

	void WorkerManagement::stopMonitor() {
		if (!mMonitorThread) return;
		{
			LockGuard g(*mMonitorLock);
			mMonitorStopping = true;
			mMonitorCond->notifyAll();
		}
		mMonitorThread->join();
	}

	void WorkerManagement::monitorRun() {
		using std::chrono::steady_clock;
		const std::chrono::milliseconds period(mMonitorIntervalMs);
		std::vector<int64_t> warnedStart(mWorkers.size(), 0);   // callback start already warned about
		steady_clock::time_point nextTick = steady_clock::now() + period;
		steady_clock::time_point lastStatsLog = steady_clock::now();
		for (;;) {
			{
				LockGuard g(*mMonitorLock);
				while (!mMonitorStopping && steady_clock::now() < nextTick)
					mMonitorCond->waitUntil(*mMonitorLock, nextTick);
				if (mMonitorStopping) break;
			}
			const steady_clock::time_point now = steady_clock::now();
			nextTick = now + period;
			const int64_t nowNs = std::chrono::duration_cast<std::chrono::nanoseconds>(now.time_since_epoch()).count();
			for (size_t i = 0; i < mWorkers.size(); ++i) {
				int64_t start = mWorkers[i]->callbackStartNs();
				if (start == 0 || start == warnedStart[i]) continue;
				uint64_t runningMs = nowNs > start ? static_cast<uint64_t>((nowNs - start) / 1000000) : 0;
				if (runningMs > mStuckWorkerMs) {
					warnedStart[i] = start;
					LogPrint(WARN_LOG, "worker %u: one callback has been running for %llu ms (stuck?)",
					         (unsigned)i, (unsigned long long)runningMs);
				}
			}
			if (mStatsLogIntervalMs > 0 && now - lastStatsLog >= std::chrono::milliseconds(mStatsLogIntervalMs)) {
				writeStats(collectStats());
				lastStatsLog = now;
			}
		}
	}

	std::vector<WorkerStats> WorkerManagement::collectStats() const {
		std::vector<WorkerStats> out;
		out.reserve(mWorkers.size());
		for (const auto& w : mWorkers) out.push_back(w->stats());
		return out;
	}

	void WorkerManagement::writeStats(const std::vector<WorkerStats>& stats) {
		for (const WorkerStats& s : stats) {
			LogPrint(INFO_LOG, "worker %u stats: commands %zu, queue %zu (max %zu), dropped start %llu "
			         "message %llu reply %llu job %llu, drop warnings %llu, callbacks %llu (slow %llu, max %llu us), "
			         "timers %llu (late %llu, max lag %llu us)",
			         (unsigned)s.index, s.liveCommands, s.queueLength, s.queueHighWater,
			         (unsigned long long)s.droppedStart, (unsigned long long)s.droppedMessage,
			         (unsigned long long)s.droppedReply, (unsigned long long)s.droppedJobResult,
			         (unsigned long long)s.dropWarnings, (unsigned long long)s.callbacks,
			         (unsigned long long)s.slowCallbacks, (unsigned long long)s.maxCallbackUs,
			         (unsigned long long)s.timersFired, (unsigned long long)s.lateTimers,
			         (unsigned long long)s.maxTimerLagUs);
		}
	}

	void WorkerManagement::Init(uint16_t numberWorker) {
		WorkerConfig cfg;
		cfg.numberWorker = numberWorker;
		Init(cfg);
	}

	void WorkerManagement::Init(const WorkerConfig& cfg) {
		if (std::atomic_load(&sInstance)) return;
		std::shared_ptr<WorkerManagement> fresh(new WorkerManagement(cfg));
		std::shared_ptr<WorkerManagement> expected;
		// Lost a race with a concurrent Init: fresh's destructor stops its (unused) workers.
		std::atomic_compare_exchange_strong(&sInstance, &expected, fresh);
	}

	void WorkerManagement::Shutdown() {
		if (tCurrentWorker != nullptr) {
			// Stopping here would destroy this worker while run() is still on this thread's stack.
			LogPrint(ERROR_LOG, "WorkerManagement::Shutdown() called on worker %u's thread: not allowed, ignored",
			         (unsigned)tCurrentWorker->index());
			return;
		}
		if (BlockingPool::onPoolThread()) {
			// Stopping the pool here would make this pool thread join itself.
			LogPrint(ERROR_LOG, "WorkerManagement::Shutdown() called on a blocking-pool thread: not allowed, ignored");
			return;
		}
		std::shared_ptr<WorkerManagement> inst = std::atomic_exchange(&sInstance, std::shared_ptr<WorkerManagement>());
		if (!inst) return;
		// Order (an app calls MessageRouter::Stop() before this and MessageRouter::Close() after it):
		// monitor -> pool (drop queued jobs,
		// wait running ones) -> workers (onShutdown, destroy commands).
		// Monitor first: it only reads worker counters, and is joined before anything is stopped.
		inst->stopMonitor();
		// Pool next: queued jobs are dropped, running jobs finish (their deliverJobResult sees no
		// instance and drops the result), every pool thread is joined. After this no pool thread
		// holds a copy of inst, so the last copy is released on this thread.
		if (inst->mPool) inst->mPool->stop();
		// Callers still holding a copy keep the Worker objects alive; their post() now returns false.
		for (auto& w : inst->mWorkers) w->stop();
	}

	bool WorkerManagement::hasBlockingPool() {
		std::shared_ptr<WorkerManagement> inst = std::atomic_load(&sInstance);
		return inst && inst->mPool != nullptr;   // mPool is fixed after construction
	}

	std::vector<WorkerStats> WorkerManagement::getStats() {
		std::shared_ptr<WorkerManagement> inst = std::atomic_load(&sInstance);
		if (!inst) return std::vector<WorkerStats>();
		return inst->collectStats();
	}

	void WorkerManagement::logStats() {
		writeStats(getStats());
	}

	Worker* WorkerManagement::leastLoaded(const std::vector<Worker*>* among) const {
		Worker* best = nullptr;
		if (among == nullptr) {
			for (auto& w : mWorkers)
				if (best == nullptr || w->load() < best->load()) best = w.get();   // ties: lowest index
		} else {
			for (Worker* w : *among)
				if (best == nullptr || w->load() < best->load()) best = w;         // ties: first listed
		}
		return best;
	}

	CCCommand::CommandRef WorkerManagement::startCommand(CommandFactory factory,
	                                                     std::unique_ptr<CCMessage::IMessage> initial,
	                                                     const std::string* group,
	                                                     RequestOrigin origin) {
		std::shared_ptr<WorkerManagement> inst = std::atomic_load(&sInstance);
		if (!inst) return CCCommand::CommandRef{};
		const std::vector<Worker*>* among = nullptr;
		if (group != nullptr) {
			auto it = inst->mGroups.find(*group);
			if (it == inst->mGroups.end() || it->second.empty()) {
				LogPrint(ERROR_LOG, "createIn: unknown or empty worker group '%s'", group->c_str());
				return CCCommand::CommandRef{};
			}
			among = &it->second;
		}
		Worker* worker = inst->leastLoaded(among);
		if (worker == nullptr) return CCCommand::CommandRef{};

		Event ev;
		ev.type    = EventType::Start;
		ev.cmd     = sNextCmdId.fetch_add(1, std::memory_order_relaxed);
		ev.msg     = std::move(initial);
		ev.factory = std::move(factory);
		ev.origin  = std::move(origin);
		const CCCommand::CmdId id = ev.cmd;

		worker->addLoad();
		bool posted = false;
		try {
			posted = worker->post(std::move(ev));
		} catch (...) {                          // e.g. bad_alloc in the queue: keep load accounting right
			worker->subLoad();
			throw;
		}
		if (!posted) {
			worker->subLoad();
			return CCCommand::CommandRef{};
		}
		CCCommand::CommandRef ref;
		ref.worker = worker->index();
		ref.id     = id;
		return ref;
	}

	bool WorkerManagement::post(CCCommand::CommandRef ref, Event ev) {
		if (!ref.valid() || ev.type == EventType::Start || ev.type == EventType::Reply ||
		    ev.type == EventType::JobResult) return false;
		std::shared_ptr<WorkerManagement> inst = std::atomic_load(&sInstance);
		if (!inst || ref.worker >= inst->mWorkers.size()) return false;
		ev.cmd = ref.id;
		return inst->mWorkers[ref.worker]->post(std::move(ev));
	}

	bool WorkerManagement::sendMessage(CCCommand::CommandRef ref, std::unique_ptr<CCMessage::IMessage> msg) {
		if (!msg) return false;
		Event ev;
		ev.type = EventType::Message;
		ev.msg  = std::move(msg);
		return post(ref, std::move(ev));
	}

	void WorkerManagement::SetSender(std::shared_ptr<ISender> sender) {
		std::atomic_store(&sSender, std::move(sender));
	}

	std::shared_ptr<ISender> WorkerManagement::GetSender() {
		return std::atomic_load(&sSender);
	}

	bool WorkerManagement::deliverReply(CCCommand::CommandRef ref, uint64_t tid,
	                                    std::unique_ptr<CCMessage::IMessage> msg) {
		if (!msg || !ref.valid()) return false;
		std::shared_ptr<WorkerManagement> inst = std::atomic_load(&sInstance);
		if (!inst || ref.worker >= inst->mWorkers.size()) return false;
		Event ev;
		ev.type = EventType::Reply;
		ev.cmd  = ref.id;
		ev.tid  = tid;
		ev.msg  = std::move(msg);
		return inst->mWorkers[ref.worker]->post(std::move(ev));
	}

	bool WorkerManagement::deliverJobResult(CCCommand::CommandRef ref, uint64_t jobId,
	                                        std::unique_ptr<JobResult> result) {
		try {
			if (!ref.valid() || jobId == 0) return false;
			std::shared_ptr<WorkerManagement> inst = std::atomic_load(&sInstance);
			if (!inst || ref.worker >= inst->mWorkers.size()) return false;
			Event ev;
			ev.type   = EventType::JobResult;
			ev.cmd    = ref.id;
			ev.jobId  = jobId;
			ev.result = std::move(result);
			return inst->mWorkers[ref.worker]->post(std::move(ev));
		} catch (...) {                          // e.g. bad_alloc in the queue: the result is dropped
			return false;
		}
	}
}
