#include <stdio.h>
#include <stdlib.h>
#include "spin_lock.h"
namespace CCLock {
	SpinLock::SpinLock() {
 		pthread_spin_init(&mSpinLock, PTHREAD_PROCESS_PRIVATE);
	}
	void SpinLock::lock() {
		pthread_spin_lock(&mSpinLock );
	}
	void SpinLock::unlock() {
		pthread_spin_unlock(&mSpinLock );
	}
	SpinLock::~SpinLock() {
		 pthread_spin_destroy( &mSpinLock );
	}

}

