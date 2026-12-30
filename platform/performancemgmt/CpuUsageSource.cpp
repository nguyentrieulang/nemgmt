#include "CpuUsageSource.h"

#include <algorithm>
#include <charconv>
#include <fstream>
#include <limits>
#include <sstream>
#include <utility>

#include "PerfCounterIds.h"

namespace CCPerformance {
	namespace {
		constexpr int kColumns = 8;               // user .. steal; guest is already part of user
		constexpr int kIdleColumn = 3, kIowaitColumn = 4;
		constexpr uint64_t kScale = 10000;        // 0.01 %
	}

	CpuUsageSource::CpuUsageSource(std::string path) : mPath(std::move(path)) {}

	std::vector<uint16_t> CpuUsageSource::ids() const { return {kPerfCpuUsage}; }

	bool CpuUsageSource::read(uint64_t& total, uint64_t& idle) const {
		std::ifstream file(mPath);
		std::string line;
		while (std::getline(file, line)) {
			std::istringstream words(line);
			std::string word;
			if (!(words >> word) || word != "cpu") continue;
			total = 0;
			idle = 0;
			for (int column = 0; column < kColumns; ++column) {
				uint64_t value = 0;
				if (!(words >> word)) return false;
				const char* end = word.data() + word.size();
				const auto parsed = std::from_chars(word.data(), end, value);
				if (parsed.ec != std::errc() || parsed.ptr != end) return false;
				if (value > std::numeric_limits<uint64_t>::max() - total) return false;
				total += value;
				// Part of total, so it cannot overflow either.
				if (column == kIdleColumn || column == kIowaitColumn) idle += value;
			}
			return true;
		}
		return false;
	}

	void CpuUsageSource::collect(std::vector<PerfValue>& out) {
		// Dropped first: whatever goes wrong below, no later value spans two intervals (unless a whole
		// round is skipped before this is called).
		const bool hadPrevious = mHasPrevious;
		mHasPrevious = false;
		uint64_t total = 0, idle = 0;
		if (!read(total, idle)) return;
		const uint64_t previousTotal = mTotal, previousIdle = mIdle;
		mTotal = total;
		mIdle = idle;
		mHasPrevious = true;

		// Unsigned: compare before subtracting.
		if (!hadPrevious || out.empty() || total <= previousTotal) return;
		const uint64_t elapsed = total - previousTotal;
		if (elapsed > std::numeric_limits<uint64_t>::max() / kScale) return;
		// iowait may go down.
		const uint64_t unused = idle > previousIdle ? std::min(idle - previousIdle, elapsed) : 0;
		out[0].valid = true;
		out[0].value = (elapsed - unused) * kScale / elapsed;
	}
}
