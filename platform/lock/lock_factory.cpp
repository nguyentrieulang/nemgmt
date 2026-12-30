#include "ILock.h"
#include "mutex_lock.h"
#include "spin_lock.h"
#include "std_mutex_lock.h"
#include "std_condition.h"
namespace CCLock {
	ILock* LockFactory::createLock(eLockType lockType ) {
		switch( lockType ) {
			case MUTEX_LOCK:
				return (ILock*)(new MutexLock) ;
			case SPIN_LOCK:
				return (ILock*)(new SpinLock) ; 
			case STD_MUTEX_LOCK:
				return (ILock*)(new StdMutexLock) ;
			default: 
				return (ILock*)(new MutexLock) ;
		}
	}
	ICondition* LockFactory::createCondition() {
		return new StdCondition ;
	}
}
