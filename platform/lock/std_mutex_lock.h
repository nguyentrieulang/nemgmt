#ifndef STD_MUTEX_LOCK_H
#define STD_MUTEX_LOCK_H
#include <mutex>
#include "ILock.h"

namespace CCLock {
	class StdMutexLock : public ILock {
		public:
			void lock() override;
			void unlock() override;
		private:
			std::mutex mMutex;
	};
}
#endif
