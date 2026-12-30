#include <stdio.h>
#include <stdlib.h>
#include "mutex_lock.h"
namespace CCLock {
	MutexLock::MutexLock() {
 		pthread_mutex_init(&mMutex, NULL);
	}
	void MutexLock::lock() {
		pthread_mutex_lock(&mMutex );
	}
	void MutexLock::unlock() {
		pthread_mutex_unlock(&mMutex );
	}
	MutexLock::~MutexLock() {
		 pthread_mutex_destroy( &mMutex );
	}

}

