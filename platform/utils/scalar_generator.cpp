#include <stdio.h>
#include <stdlib.h>
#include <cstdlib>
#include <time.h>

#include "scalar_generator.h"
#include "../lock/ILock.h"
uint16_t g_unique_16 = 0 ;
uint16_t g_unique_32 = 0 ;
uint16_t g_unique_64 = 0 ;

static CCLock::ILock* g_lock = NULL ;

uint32_t uint32_unique_generator (void) {
	uint32_t value ;
	if ( g_lock == NULL ) {
		g_lock = CCLock::LockFactory::createLock(SPIN_LOCK) ;
	}
	g_lock->lock() ;
	value = g_unique_32 ++ ;
	g_lock->unlock() ;
	return value ;
};
uint64_t uint64_unique_generator (void) {
	uint64_t value ;
	if ( g_lock == NULL ) {
		g_lock = CCLock::LockFactory::createLock(SPIN_LOCK) ;
	}
	g_lock->lock() ;
	value = g_unique_64 ++ ;
	g_lock->unlock() ;
	return value ;
}

uint16_t uint16_unique_generator (void) {
	uint16_t value ;
	if ( g_lock == NULL ) {
		g_lock = CCLock::LockFactory::createLock(SPIN_LOCK) ;
	}
	g_lock->lock() ;
	value = g_unique_16 ++ ;
	g_lock->unlock() ;
	return value ;

}

uint32_t uint32_generator (void) {
	srand(time(0));
	return rand() ;

}


