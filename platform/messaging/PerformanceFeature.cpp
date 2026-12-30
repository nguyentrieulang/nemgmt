#include "PerformanceFeature.h"

#include <exception>
#include <utility>

#include "PerfMessages.h"
#include "../log/ILog.h"
#include "../performancemgmt/PerformanceMgmt.h"

using CCPerformance::PerformanceMgmt;

namespace CCMessaging {
	namespace {
		// The module was turned on by loadPerformance() and not unloaded yet. Main thread only.
		bool gPerformanceLoaded = false;
	}

	LoadResult loadPerformance(PerformanceConfig cfg) {
		if (!cfg.enabled) return LoadResult::kOff;
		bool initialisedHere = false;
		try {
			// Init() refuses, and changes nothing, if the module already runs.
			if (!PerformanceMgmt::Init(std::move(cfg.module))) return LoadResult::kFailed;
			initialisedHere = true;
			if (registerPerfResponder()) {
				gPerformanceLoaded = true;
				return LoadResult::kOn;
			}
			LogPrint(ERROR_LOG, "performance monitoring: cannot register the request handler");
		} catch (const std::exception& e) {
			LogPrint(ERROR_LOG, "performance monitoring: load failed: %s", e.what());
		} catch (...) {
			LogPrint(ERROR_LOG, "performance monitoring: load failed");
		}
		if (initialisedHere) PerformanceMgmt::Reset();
		return LoadResult::kFailed;
	}

	void stopPerformance() {
		if (gPerformanceLoaded) PerformanceMgmt::Stop();
	}

	void unloadPerformance() {
		if (!gPerformanceLoaded) return;
		PerformanceMgmt::Reset();
		gPerformanceLoaded = false;
	}
}
