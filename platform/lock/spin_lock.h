#ifndef SPINX_LOCK_H_NEMGMT
#define SPINX_LOCK_H_NEMGMT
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
