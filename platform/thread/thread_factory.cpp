#include "IThread.h"
#include "nix_thread.h"
#include "std_thread.h"
namespace CCThread {
	IThread* ThreadFactory::createThread(eThreadType threadType, thread_process_fp processfp, void* userData, int* cpuSet, int len ) {
		switch( threadType ) {
			case NORMAL_PTHREAD:
				return (IThread*)(new NixThread(processfp, userData)) ;
			case STD_THREAD:
				// cpuSet/len ignored: the standard library cannot pin threads to CPUs.
				return (IThread*)(new StdThread(processfp, userData)) ;
			default: 
				return NULL ;
		}
	}
}
