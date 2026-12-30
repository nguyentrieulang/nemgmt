#include <unistd.h>
#include "nix_thread.h"
#include "../log/ILog.h"

namespace CCThread {
	NixThread::NixThread (thread_process_fp process_fp, void* userData ) {
		this->mProcessfp = process_fp;
		pthread_attr_init(&(mAttr));
		setUsrData(userData) ;
		setStatus(THREAD_INIT ) ;	
		;
	} 
	void NixThread::start () {
		setStatus(THREAD_RUNNING ) ;	
	//	sleep(1) ;
//		LogPrint(INFO_LOG,"THREAD_RUNNING(%d)", THREAD_RUNNING) ;
 		if ( pthread_create(&mThread, &mAttr, mProcessfp, this) == 0 )
			mStarted = true ;
	}
	void NixThread::stop () {
 		setStatus(THREAD_STOP ) ;	
	}
	void NixThread::join () {
		if ( mStarted && !mJoined && !pthread_equal(mThread, pthread_self()) ) {
			pthread_join ( mThread, NULL ) ;
			mJoined = true ;
		}
	}
	void NixThread::destroy () {
 		setStatus(THREAD_STOP ) ;	
	}

	NixThread::~NixThread() {
		if ( getStatus() == THREAD_RUNNING ) {
			stop () ;
			usleep(NIX_THREAD_DELAY);
		}
		if ( mStarted && !mJoined ) 
			pthread_detach ( mThread ) ;
	}

}
