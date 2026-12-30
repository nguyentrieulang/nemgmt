#ifndef PERFORMANCE_FEATURE_H_CCPLATFORM
#define PERFORMANCE_FEATURE_H_CCPLATFORM
#include "FeatureLoad.h"
#include "../performancemgmt/PerfMgmtConfig.h"

// Server side of performance monitoring in one call. All functions: main thread only.
namespace CCMessaging {
	struct PerformanceConfig {
		bool enabled = true;
		CCPerformance::PerfMgmtConfig module;
	};

	// After WorkerManagement::Init and MessageRouter::Init, before opening an endpoint. Never throws.
	// kFailed (reason logged): this call left no module running. A second load is kFailed and leaves
	// the first one running.
	LoadResult loadPerformance(PerformanceConfig cfg);
	void stopPerformance();      // between MessageRouter::Stop() and WorkerManagement::Shutdown()
	void unloadPerformance();    // after MessageRouter::Close()
	// stop and unload do nothing unless loadPerformance() turned the module on; calling twice is fine.
	// After stop, unload before loading again. Between loadPerformance() and unloadPerformance() do not call
	// PerformanceMgmt::Init() or Reset() directly.
}
#endif
