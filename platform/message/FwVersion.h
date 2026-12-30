#ifndef FW_VERSION_H_CCPLATFORM
#define FW_VERSION_H_CCPLATFORM
#include <stddef.h>
#include <stdint.h>
#include <string>

// Firmware version as a number and as text. 0 (0.0.0) means "not known".
namespace CCMessage {
	constexpr uint32_t fwVersion(uint8_t major, uint8_t minor, uint16_t patch) {
		return (static_cast<uint32_t>(major) << 24) | (static_cast<uint32_t>(minor) << 16) | patch;
	}

	// "major.minor.patch", decimal digits only, major/minor <= 255, patch <= 65535, nothing else
	// around it. false leaves out unchanged.
	inline bool parseFwVersion(const std::string& text, uint32_t& out) {
		const uint32_t limit[3] = { 255, 255, 65535 };
		uint32_t part[3] = { 0, 0, 0 };
		size_t index = 0;
		bool hasDigit = false;
		for (char c : text) {
			if (c == '.') {
				if (!hasDigit || index == 2) return false;
				++index;
				hasDigit = false;
				continue;
			}
			if (c < '0' || c > '9') return false;
			part[index] = part[index] * 10 + static_cast<uint32_t>(c - '0');
			if (part[index] > limit[index]) return false;   // also stops before any overflow
			hasDigit = true;
		}
		if (index != 2 || !hasDigit) return false;
		out = fwVersion(static_cast<uint8_t>(part[0]), static_cast<uint8_t>(part[1]),
			static_cast<uint16_t>(part[2]));
		return true;
	}

	inline std::string formatFwVersion(uint32_t ver) {
		return std::to_string(ver >> 24) + "." + std::to_string((ver >> 16) & 0xFF) + "."
			+ std::to_string(ver & 0xFFFF);
	}
}
#endif
