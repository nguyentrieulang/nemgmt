#include "MemorySource.h"

#include <charconv>
#include <fstream>
#include <sstream>
#include <utility>

#include "PerfCounterIds.h"

namespace CCPerformance {
	MemorySource::MemorySource(std::string path) : mPath(std::move(path)) {}

	std::vector<uint16_t> MemorySource::ids() const { return {kPerfRamUsed, kPerfRamTotal}; }

	void MemorySource::collect(std::vector<PerfValue>& out) {
		uint64_t total = 0, available = 0;
		bool hasTotal = false, hasAvailable = false;
		std::ifstream file(mPath);
		std::string line;
		while (!(hasTotal && hasAvailable) && std::getline(file, line)) {
			// "MemTotal:       16318480 kB"
			std::istringstream words(line);
			std::string key, number, unit;
			if (!(words >> key >> number >> unit)) continue;
			const bool isTotal = key == "MemTotal:";
			if (!isTotal && key != "MemAvailable:") continue;
			uint64_t value = 0;
			const char* end = number.data() + number.size();
			const auto parsed = std::from_chars(number.data(), end, value);
			if (unit != "kB" || parsed.ec != std::errc() || parsed.ptr != end) return;
			(isTotal ? total : available) = value;
			(isTotal ? hasTotal : hasAvailable) = true;
		}
		if (!hasTotal || !hasAvailable || available > total || out.size() < 2) return;
		out[0].valid = true;
		out[0].value = total - available;
		out[1].valid = true;
		out[1].value = total;
	}
}
