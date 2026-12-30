#ifndef SECURE_RANDOM_H_CCPLATFORM
#define SECURE_RANDOM_H_CCPLATFORM
#include <stdint.h>

namespace CCWorker {
	// 32 bits from std::random_device, serialised by an ILock.
	// std::random_device may throw; the lock is released if it does.
	uint32_t secureRandom32();
}
#endif
