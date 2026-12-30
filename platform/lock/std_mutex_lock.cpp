#include "std_mutex_lock.h"

namespace CCLock {
	void StdMutexLock::lock() { mMutex.lock(); }
	void StdMutexLock::unlock() { mMutex.unlock(); }
}
