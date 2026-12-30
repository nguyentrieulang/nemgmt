#ifndef MUTEX_LOCK_H_CCPLATFORM
#define MUTEX_LOCK_H_CCPLATFORM
#include <pthread.h>
#include "ILock.h"

namespace CCLock {
	class MutexLock : public ILock {
		private:
			pthread_mutex_t mMutex;
		public:
			MutexLock() ;
			void lock() ;
			void unlock () ;
			~MutexLock() ;


	};
}
#endif
