#ifndef ILOCK_H_CCPLATFORM
#define ILOCK_H_CCPLATFORM
#include <chrono>



enum eLockType
{
	MUTEX_LOCK,
    	SPIN_LOCK,
	STD_MUTEX_LOCK,
	DEFAULT_LOCK
};



namespace CCLock {  
	class ILock
	{
		public:
	 		virtual ~ILock() {} ;
			virtual void lock() = 0;
			virtual void unlock() = 0 ;
	};
	
	// Condition variable usable with any mutex-type ILock (not SPIN_LOCK).
	class ICondition
	{
		public:
			virtual ~ICondition() {}
			// lock must be held by the caller. May wake spuriously: always wait in a predicate loop.
			virtual void wait(ILock& lock) = 0;
			// lock must be held by the caller. Returns false if the deadline has passed, true if woken
			// (by notify or spuriously): always wait in a predicate loop.
			virtual bool waitUntil(ILock& lock, std::chrono::steady_clock::time_point deadline) = 0;
			virtual void notifyOne() = 0;
			virtual void notifyAll() = 0;
	};

	// RAII: lock() in the constructor, unlock() in the destructor.
	class LockGuard
	{
		public:
			explicit LockGuard(ILock& lock) : mLock(lock) { mLock.lock(); }
			~LockGuard() { mLock.unlock(); }
			LockGuard(const LockGuard&) = delete;
			LockGuard& operator=(const LockGuard&) = delete;
		private:
			ILock& mLock;
	};

	class LockFactory
	{
		public:
    		static ILock* createLock(eLockType lockType);
    		static ICondition* createCondition();
	};
}


#endif
