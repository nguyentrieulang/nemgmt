#ifndef PERFORMANCE_INI_H_CCPLATFORM
#define PERFORMANCE_INI_H_CCPLATFORM
#include <stdint.h>
#include <string>

namespace CCMessaging {
	// Section [performance]: enabled, interval_s (1..86400, returned in milliseconds). Used by both
	// sides, each with its own default. An absent section or key keeps the value; an unknown key is
	// ignored with a warning. false (reason logged, values unchanged): the file cannot be read or a
	// value is invalid; the caller must not load the feature. Never throws.
	bool readPerformanceIni(const std::string& path, bool& enabled, uint32_t& intervalMs);
}
#endif
