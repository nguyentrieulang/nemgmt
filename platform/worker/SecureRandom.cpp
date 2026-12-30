#include "SecureRandom.h"
#include <memory>
#include <random>
#include "../lock/ILock.h"

namespace CCWorker {
	uint32_t secureRandom32() {
		static std::random_device dev;
		static std::unique_ptr<CCLock::ILock> lock(CCLock::LockFactory::createLock(STD_MUTEX_LOCK));
		CCLock::LockGuard g(*lock);
		return static_cast<uint32_t>(dev());
	}
}
