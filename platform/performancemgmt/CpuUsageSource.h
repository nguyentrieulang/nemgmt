#ifndef CPU_USAGE_SOURCE_H_CCPLATFORM
#define CPU_USAGE_SOURCE_H_CCPLATFORM
#include <stdint.h>
#include <string>
#include <vector>

#include "ICounterSource.h"

namespace CCPerformance {
	// kPerfCpuUsage: the share of time all CPUs were busy between two reads of /proc/stat. Not valid
	// after the first read, and again after a read that failed: the two reads are of following rounds,
	// unless a whole round was skipped before collect() was called.
	class CpuUsageSource : public ICounterSource {
		public:
			explicit CpuUsageSource(std::string path = "/proc/stat");
			const char* name() const override { return "cpu"; }
			std::vector<uint16_t> ids() const override;
			void collect(std::vector<PerfValue>& out) override;

		private:
			// The "cpu" line: total of its first 8 columns, and idle + iowait. false: not there or bad.
			bool read(uint64_t& total, uint64_t& idle) const;

			const std::string mPath;
			bool mHasPrevious = false;
			uint64_t mTotal = 0, mIdle = 0;           // of the previous read
	};
}
#endif
