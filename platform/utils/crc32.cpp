#include "crc32.h"

namespace {
	// Reflected form of the IEEE 802.3 polynomial 0x04C11DB7.
	constexpr uint32_t kPolynomial = 0xEDB88320u;
	constexpr uint32_t kXorMask = 0xFFFFFFFFu;

	struct Crc32Table {
		uint32_t value[256];

		constexpr Crc32Table() : value() {
			for (uint32_t i = 0; i < 256; ++i) {
				uint32_t r = i;
				for (int bit = 0; bit < 8; ++bit) {
					r = (r & 1u) ? (kPolynomial ^ (r >> 1)) : (r >> 1);
				}
				value[i] = r;
			}
		}
	};

	// Built at compile time, read only afterwards: safe to use from any thread.
	constexpr Crc32Table kTable;
}

namespace CCUtils {
	uint32_t crc32Update(uint32_t crc, const void* data, size_t len) {
		const uint8_t* bytes = static_cast<const uint8_t*>(data);
		uint32_t r = crc ^ kXorMask;
		for (size_t i = 0; i < len; ++i) {
			r = kTable.value[(r ^ bytes[i]) & 0xFFu] ^ (r >> 8);
		}
		return r ^ kXorMask;
	}

	uint32_t crc32(const void* data, size_t len) {
		return crc32Update(0, data, len);
	}
}
