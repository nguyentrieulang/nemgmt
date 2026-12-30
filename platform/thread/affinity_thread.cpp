#include <unistd.h>
#include <stdio.h>
#include "affinity_thread.h"

namespace CCThread {
	AffinityThread::AffinityThread (thread_process_fp process_fp, void* userData ) {
		this->mProcessfp = process_fp;
		pthread_attr_init(&(mAttr));
		setUsrData(userData) ;
		setStatus(THREAD_INIT ) ;	
		CPU_ZERO(&mCpuset);
	} 
	void AffinityThread::start () {
		int rtn = 0 ;
		cpu_set_t cpuset;
		setStatus(THREAD_RUNNING ) ;	
 		if ( pthread_create(&mThread, &mAttr, mProcessfp, this) == 0 )
			mStarted = true ;
	        rtn = pthread_setaffinity_np(mThread, sizeof(cpu_set_t), &mCpuset);
        	if ( rtn == 0 ) {
             		rtn = pthread_getaffinity_np(mThread, sizeof(cpu_set_t), &cpuset);
           		if (rtn == 0){
               			printf("Set thread affinity for :\n");
           			for (int j = 0; j < CPU_SETSIZE; j++)
               				if (CPU_ISSET(j, &cpuset))
                   				printf("    CPU %d\n", j);
			}	
        	}	
	}
	void AffinityThread::stop () {
 		setStatus(THREAD_STOP ) ;	
	}
	void AffinityThread::join () {
		if ( mStarted && !mJoined && !pthread_equal(mThread, pthread_self()) ) {
			pthread_join ( mThread, NULL ) ;
			mJoined = true ;
		}
	}
	void AffinityThread::destroy () {
 		setStatus(THREAD_STOP ) ;	
	}

	AffinityThread::~AffinityThread() {
		if ( getStatus() == THREAD_RUNNING ) {
			stop () ;
			usleep(NIX_THREAD_DELAY);
		}
		if ( mStarted && !mJoined ) 
			pthread_detach ( mThread ) ;
	}
	void AffinityThread::setCPU(int cpuList[], int len){
		int j;
        	CPU_ZERO(&mCpuset);
           	for (j = 0; j < len; j++)
               		CPU_SET(cpuList[j], &mCpuset);
	}


}
