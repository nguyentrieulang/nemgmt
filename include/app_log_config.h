#ifndef APP_LOG_CONFIG_H_CCPLATFORM
#define APP_LOG_CONFIG_H_CCPLATFORM
#include <exception>
#include <fstream>
#include <string>
#include <utility>
#include "../platform/ini/IniSection.h"
#include "../platform/ini/inicpp.h"
#include "../platform/log/ILog.h"

// Section [log] of an application ini file. Application header: nothing in platform/ includes it.
namespace CCApp {
	namespace LogConfigDetail {
		using CCIni::parseBool;
		using CCIni::parseCount;

		inline bool parseLevel(const std::string& text, int& out) {
			if (text == "fatal") out = FATAL_LOG;
			else if (text == "error") out = ERROR_LOG;
			else if (text == "warn") out = WARN_LOG;
			else if (text == "info") out = INFO_LOG;
			else if (text == "debug") out = DEBUG_LOG;
			else return false;
			return true;
		}
	}

	// Reads section [log] of an ini file into cfg; keys not present keep their value,
	// unknown keys are ignored.
	// present: the section exists. false: cannot read the file or a value is invalid
	// (cfg is then unchanged).
	inline bool loadLogConfig(const std::string& path, CCLog::LogConfig& cfg, bool& present) {
		present = false;
		try {
			std::ifstream is(path.c_str());
			if (!is.is_open()) {
				LogPrint(ERROR_LOG, "log config: cannot open %s", path.c_str());
				return false;
			}
			ini::IniFile file;
			file.decode(is);
			auto section = file.find("log");
			if (section == file.end()) return true;
			present = true;
			CCLog::LogConfig next = cfg;          // assigned to cfg only if everything parses
			for (const auto& field : section->second) {
				const std::string& key = field.first;
				const std::string value = field.second.as<std::string>();
				bool ok = true;
				size_t number = 0;
				if (key == "enabled") {
					ok = LogConfigDetail::parseBool(value, next.enabled);
				} else if (key == "level") {
					ok = LogConfigDetail::parseLevel(value, next.level);
				} else if (key == "to_stdout") {
					ok = LogConfigDetail::parseBool(value, next.toStdout);
				} else if (key == "to_file") {
					ok = LogConfigDetail::parseBool(value, next.toFile);
				} else if (key == "file") {
					next.filePath = value;
				} else if (key == "max_size_mb") {
					ok = LogConfigDetail::parseCount(value, 1024, number);
					if (ok) next.maxFileSize = number * 1024 * 1024;
				} else if (key == "max_files") {
					ok = LogConfigDetail::parseCount(value, 100, number);
					if (ok) next.maxFiles = number;
				}
				if (!ok) {
					LogPrint(ERROR_LOG, "log config: [log] %s has an invalid value", key.c_str());
					return false;
				}
			}
			cfg = std::move(next);
			return true;
		} catch (const std::exception& e) {
			LogPrint(ERROR_LOG, "log config: cannot read %s: %s", path.c_str(), e.what());
			return false;
		} catch (...) {
			LogPrint(ERROR_LOG, "log config: cannot read %s", path.c_str());
			return false;
		}
	}
}
#endif
