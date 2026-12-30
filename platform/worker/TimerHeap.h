#ifndef TIMER_HEAP_H_CCPLATFORM
#define TIMER_HEAP_H_CCPLATFORM
#include <stdint.h>
#include <chrono>
#include <queue>
#include <unordered_map>
#include <unordered_set>
#include <vector>
#include "../command/CommandTypes.h"

namespace CCWorker {
	enum class TimerKind : uint8_t { User, ReplyTimeout, JobTimeout };

	// Timers of one worker. Single-threaded: only that worker's thread uses it (no lock).
	// Cancelling only unregisters the id; its heap entry is skipped when it reaches the top.
	class TimerHeap {
		public:
			using Clock = std::chrono::steady_clock;
			static constexpr uint64_t kMaxTimerMs   = 1ull << 40;  // larger ms is clamped
			static constexpr size_t   kCompactSlack = 1024;        // see compactIfNeeded()

			struct Fired {
				CCCommand::CmdId cmd;
				uint64_t         timerId;
				TimerKind        kind = TimerKind::User;
				uint64_t         arg  = 0;
				Clock::time_point deadline{};   // when it was due (for the timer-lag metric)
			};

			// Registers a one-shot timer for cmd, due at now + min(ms, kMaxTimerMs).
			// Returns its id: 1, 2, 3 ... (never 0, never reused).
			// arg is the tid for a ReplyTimeout, the jobId for a JobTimeout; unused for a User timer.
			uint64_t add(CCCommand::CmdId cmd, Clock::time_point now, uint64_t ms,
			             TimerKind kind = TimerKind::User, uint64_t arg = 0);

			// true if timerId was an active User timer owned by cmd (it is then unregistered).
			// A ReplyTimeout or JobTimeout is not cancelled here: it is removed by take() or cancelAll().
			bool     cancel(CCCommand::CmdId cmd, uint64_t timerId);

			// Unregisters every active timer of cmd, of either kind.
			void     cancelAll(CCCommand::CmdId cmd);

			// Earliest deadline among active timers. Pops cancelled entries off the top.
			// false if there is no active timer.
			bool     nextDeadline(Clock::time_point& out);

			// Pops every heap entry with deadline <= now, in (deadline, timerId) order, and appends
			// those still active to out. They STAY ACTIVE until take(): a cancel() in between wins.
			void     collectExpired(Clock::time_point now, std::vector<Fired>& out);

			// Unregisters an active timer of either kind. true if it was active.
			bool     take(uint64_t timerId);

			size_t   activeCount() const { return mActive.size(); }
			size_t   heapSize()    const { return mHeap.size(); }   // for tests

		private:
			struct Owner { CCCommand::CmdId cmd; TimerKind kind; uint64_t arg; };
			struct Entry {
				Clock::time_point deadline;
				uint64_t          timerId;
				CCCommand::CmdId  cmd;
				TimerKind         kind;
				uint64_t          arg;
			};
			struct Later {   // min-heap on (deadline, timerId)
				bool operator()(const Entry& a, const Entry& b) const {
					if (a.deadline != b.deadline) return a.deadline > b.deadline;
					return a.timerId > b.timerId;
				}
			};
			void unregister(uint64_t timerId, CCCommand::CmdId cmd);
			void compactIfNeeded();

			std::priority_queue<Entry, std::vector<Entry>, Later>              mHeap;
			std::unordered_map<uint64_t, Owner>                                mActive;  // timerId -> owner
			std::unordered_map<CCCommand::CmdId, std::unordered_set<uint64_t>> mByCmd;   // owner -> timerIds
			uint64_t                                                           mNextId = 1;
	};
}
#endif
