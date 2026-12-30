#ifndef MEMORY_SOURCE_H_CCPLATFORM
#define MEMORY_SOURCE_H_CCPLATFORM
#include <stdint.h>
#include <string>
#include <vector>

#include "ICounterSource.h"

namespace CCPerformance {
	// kPerfRamUsed (MemTotal - MemAvailable) and kPerfRamTotal, from one read of /proc/meminfo.
	// Both or neither.
	class MemorySource : public ICounterSource {
		public:
			explicit MemorySource(std::string path = "/proc/meminfo");
			const char* name() const override { return "memory"; }
			std::vector<uint16_t> ids() const override;
			void collect(std::vector<PerfValue>& out) override;

		private:
			const std::string mPath;
	};
}
#endif
