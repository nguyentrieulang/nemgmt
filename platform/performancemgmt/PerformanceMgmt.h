#ifndef PERFORMANCE_MGMT_H_CCPLATFORM
#define PERFORMANCE_MGMT_H_CCPLATFORM
#include <memory>
#include <vector>

#include "PerfTypes.h"

namespace CCPerformance {
	struct PerfMgmtConfig;                             // PerfMgmtConfig.h, needed to call Init()

	// Counters of this machine: a thread of its own collects them and keeps the last rounds.
	// Static like MessageRouter.
	class PerformanceMgmt {
		public:
			// ---- life cycle: main thread only ----
			// After Stop() the module is still initialised: Init is refused until Reset(). In the shutdown
			// order of an app, Stop() goes between MessageRouter::Stop() and WorkerManagement::Shutdown(),
			// Reset() after MessageRouter::Close().
			// Publishes an empty snapshot (seq 0), then starts the collector; does not wait for the first
			// round. false (reason logged): already initialised, no id or the same id twice, more than
			// kPerfMaxCounters, a null source, no thread. historySize above 1024 is cut to 1024.
			static bool Init(PerfMgmtConfig cfg);
			static void Stop();                             // idempotent; wakes and joins the collector
			static void Reset();                            // implies Stop(), drops everything
			// ---- any thread, never blocks on /proc ----
			static std::shared_ptr<const PerfSnapshot> latest();   // null before Init and after Reset
			// Oldest first, the last one is latest(). At most historySize rounds, without the empty
			// snapshot (seq 0): empty before the first round, before Init and after Reset.
			static std::vector<std::shared_ptr<const PerfSnapshot>> history();
	};
}
#endif
