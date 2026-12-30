#ifndef CRC32_H_CCPLATFORM
#define CRC32_H_CCPLATFORM
#include <stddef.h>
#include <stdint.h>

namespace CCUtils {
	// CRC-32 IEEE 802.3 (same result as zlib crc32). data may be null only if len == 0.
	// Incremental: start from 0, feed the previous return value back in.
	uint32_t crc32Update(uint32_t crc, const void* data, size_t len);
	// One shot: crc32Update(0, data, len).
	uint32_t crc32(const void* data, size_t len);
}
#endif
