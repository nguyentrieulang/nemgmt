#ifndef PERF_COUNTER_IDS_H_CCPLATFORM
#define PERF_COUNTER_IDS_H_CCPLATFORM
#include <stddef.h>
#include <stdint.h>

// The counters of PerformanceMgmt: constants and lookups only, so that a client can name what it
// receives without the module. An id keeps its meaning for good and is never given again.
namespace CCPerformance {
	constexpr uint16_t kPerfCpuUsage = 1;       // whole machine, 0.01 % (0..10000)
	constexpr uint16_t kPerfRamUsed  = 2;       // KiB, MemTotal - MemAvailable
	constexpr uint16_t kPerfRamTotal = 3;       // KiB, MemTotal

	constexpr size_t kPerfMaxCounters = 64;     // Init refuses more

	// "unknown" and "" for an id this build does not have.
	inline const char* perfCounterName(uint16_t id) {
		switch (id) {
			case kPerfCpuUsage: return "cpu_usage";
			case kPerfRamUsed:  return "ram_used";
			case kPerfRamTotal: return "ram_total";
			default:            return "unknown";
		}
	}

	inline const char* perfCounterUnit(uint16_t id) {
		switch (id) {
			case kPerfCpuUsage: return "0.01%";
			case kPerfRamUsed:
			case kPerfRamTotal: return "KiB";
			default:            return "";
		}
	}
}
#endif
