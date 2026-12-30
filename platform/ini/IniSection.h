#ifndef INI_SECTION_H_NEMGMT
#define INI_SECTION_H_NEMGMT
#include <sys/stat.h>
#include <stddef.h>
#include <exception>
#include <fstream>
#include <string>
#include "inicpp.h"
#include "../log/ILog.h"

// What the readers of one ini section share.
namespace CCIni {
	inline bool parseBool(const std::string& text, bool& out) {
		if (text == "true") out = true;
		else if (text == "false") out = false;
		else return false;
		return true;
	}

	// Whole string must be a decimal number in 1..maxValue.
	inline bool parseCount(const std::string& text, size_t maxValue, size_t& out) {
		size_t v = 0;
		for (char c : text) {
			if (c < '0' || c > '9') return false;
			v = v * 10 + static_cast<size_t>(c - '0');
			if (v > maxValue) return false;   // also stops before any overflow
		}
		if (v == 0) return false;             // empty or zero
		out = v;
		return true;
	}

	// Calls onKey(key, value) for every key of [name]; onKey returns false for an invalid value.
	// true also when there is no such section. false (reason logged): the file cannot be read or a
	// value is invalid. who starts every log line. Never throws.
	// present (optional): set to true when the file has the section, also an empty one; else untouched.
	template <class OnKey>
	bool readSection(const std::string& path, const char* who, const char* name, OnKey onKey,
	                 bool* present = nullptr) {
		try {
			// A directory opens as a stream and then reads as an empty file.
			struct stat st;
			if (::stat(path.c_str(), &st) != 0 || !S_ISREG(st.st_mode)) {
				LogPrint(ERROR_LOG, "%s: %s is not a readable file", who, path.c_str());
				return false;
			}
			std::ifstream is(path.c_str());
			if (!is.is_open()) {
				LogPrint(ERROR_LOG, "%s: cannot open %s", who, path.c_str());
				return false;
			}
			ini::IniFile file;
			file.decode(is);
			if (is.bad()) {
				LogPrint(ERROR_LOG, "%s: cannot read %s", who, path.c_str());
				return false;
			}
			auto section = file.find(name);
			if (section == file.end()) return true;
			if (present != nullptr) *present = true;
			for (const auto& field : section->second) {
				const std::string& key = field.first;
				if (!onKey(key, field.second.template as<std::string>())) {
					LogPrint(ERROR_LOG, "%s: [%s] %s has an invalid value", who, name, key.c_str());
					return false;
				}
			}
			return true;
		} catch (const std::exception& e) {
			LogPrint(ERROR_LOG, "%s: cannot read %s: %s", who, path.c_str(), e.what());
			return false;
		} catch (...) {
			LogPrint(ERROR_LOG, "%s: cannot read %s", who, path.c_str());
			return false;
		}
	}
}
#endif
