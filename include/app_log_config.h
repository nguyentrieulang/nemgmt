#ifndef APP_LOG_CONFIG_H_NEMGMT
#define APP_LOG_CONFIG_H_NEMGMT
#include <string>
#include "../platform/ini/LogIni.h"

// Section [log] of an application ini file, for the applications built with the C++ platform.
// The reader is in platform/ini/LogIni.h.
namespace CCApp {
	// See CCIni::loadLogConfig.
	inline bool loadLogConfig(const std::string& path, CCLog::LogConfig& cfg, bool& present) {
		return CCIni::loadLogConfig(path, cfg, present);
	}
}
#endif
