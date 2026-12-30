#ifndef PERF_MGMT_CONFIG_H_CCPLATFORM
#define PERF_MGMT_CONFIG_H_CCPLATFORM
#include <memory>
#include <stdint.h>
#include <vector>

#include "ICounterSource.h"

// For whoever calls PerformanceMgmt::Init. Kept apart from PerfTypes.h so that the command layer
// does not see the sources.
namespace CCPerformance {
	struct PerfMgmtConfig {
		uint32_t intervalMs = 30000;                            // 0 is taken as the default
		// Below about one jiffy the CPU counter is valid only now and then: an app asks for 1 s or more.
		std::vector<std::unique_ptr<ICounterSource>> sources;   // empty: the built-in list (CPU, RAM)
		uint32_t historySize = 16;                              // rounds kept; 0: the default; at most 1024
	};
}
#endif
