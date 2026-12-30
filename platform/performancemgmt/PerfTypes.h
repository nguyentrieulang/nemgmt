#ifndef PERF_TYPES_H_CCPLATFORM
#define PERF_TYPES_H_CCPLATFORM
#include <chrono>
#include <stdint.h>
#include <vector>

namespace CCPerformance {
	struct PerfValue { uint16_t id = 0; bool valid = false; uint64_t value = 0; };   // value: 0 if not valid

	// One round of the collector. Never changes once published.
	struct PerfSnapshot {
		uint32_t seq = 0;                                  // 0: nothing collected yet
		std::chrono::steady_clock::time_point sampledAt;   // meaningless while seq is 0
		uint32_t intervalMs = 0;                           // as configured, not the span measured
		std::vector<PerfValue> values;                     // every counter, fixed order; empty while seq is 0
	};
}
#endif
