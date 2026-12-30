#include "std_condition.h"

namespace CCLock {
	// ILock provides lock()/unlock(), i.e. it is BasicLockable.
	void StdCondition::wait(ILock& lock) { mCond.wait(lock); }
	bool StdCondition::waitUntil(ILock& lock, std::chrono::steady_clock::time_point deadline) {
		return mCond.wait_until(lock, deadline) == std::cv_status::no_timeout;
	}
	void StdCondition::notifyOne() { mCond.notify_one(); }
	void StdCondition::notifyAll() { mCond.notify_all(); }
}
