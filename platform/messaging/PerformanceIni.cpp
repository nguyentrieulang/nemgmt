#include "PerformanceIni.h"

#include "../ini/IniSection.h"

namespace CCMessaging {
	bool readPerformanceIni(const std::string& path, bool& enabled, uint32_t& intervalMs) {
		bool nextEnabled = enabled;          // assigned only if everything parses
		uint32_t nextMs = intervalMs;
		const bool ok = CCIni::readSection(path, "performance config", "performance",
			[&nextEnabled, &nextMs](const std::string& key, const std::string& value) {
				if (key == "enabled") return CCIni::parseBool(value, nextEnabled);
				if (key == "interval_s") {
					size_t seconds = 0;
					if (!CCIni::parseCount(value, 86400, seconds)) return false;
					nextMs = static_cast<uint32_t>(seconds * 1000);    // at most 86 400 000
				} else {
					LogPrint(WARN_LOG, "performance config: [performance] unknown key %s is ignored", key.c_str());
				}
				return true;
			});
		if (ok) {
			enabled = nextEnabled;
			intervalMs = nextMs;
		}
		return ok;
	}
}
