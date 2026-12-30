#ifndef SPINX_LOCK_H_CCPLATFORM
#define SPINX_LOCK_H_CCPLATFORM
#include <pthread.h>
#include "ILock.h"

namespace CCLock {
	class SpinLock : public ILock {
		private:
			pthread_spinlock_t mSpinLock ;
		public:
			SpinLock() ;
			void lock() ;
			void unlock () ;
			~SpinLock() ;


	};
}
#endif
