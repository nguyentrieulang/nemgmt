#ifndef DEVICE_MSG_CODEC_H_CCPLATFORM
#define DEVICE_MSG_CODEC_H_CCPLATFORM
#include <stdint.h>
#include <string.h>
#include <arpa/inet.h>

namespace CCMessage {
	// Big-endian read/write of whole fields at any alignment. The caller has checked the bounds.
	// Byte order only: no bit packing anywhere in the message classes (C13).
	inline uint16_t getU16(const uint8_t* p) { uint16_t v; memcpy(&v, p, 2); return ntohs(v); }
	inline uint32_t getU32(const uint8_t* p) { uint32_t v; memcpy(&v, p, 4); return ntohl(v); }
	inline void putU16(uint8_t* p, uint16_t x) { uint16_t v = htons(x); memcpy(p, &v, 2); }
	inline void putU32(uint8_t* p, uint32_t x) { uint32_t v = htonl(x); memcpy(p, &v, 4); }
	// u64 is two u32, high half first.
	inline uint64_t getU64(const uint8_t* p) { return (static_cast<uint64_t>(getU32(p)) << 32) | getU32(p + 4); }
	inline void putU64(uint8_t* p, uint64_t x) { putU32(p, static_cast<uint32_t>(x >> 32)); putU32(p + 4, static_cast<uint32_t>(x)); }
}
#endif
