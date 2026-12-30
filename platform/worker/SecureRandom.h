#ifndef SECURE_RANDOM_H_NEMGMT
#define SECURE_RANDOM_H_NEMGMT
#include <stdint.h>

namespace CCWorker {
	// 32 bits from std::random_device, serialised by an ILock.
	// std::random_device may throw; the lock is released if it does.
	uint32_t secureRandom32();
}
#endif
