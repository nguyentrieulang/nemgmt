#ifndef ITHREAD_H
#define ITHREAD_H
#include <atomic>

enum eThreadStatus
{
	THREAD_INIT,
    	THREAD_RUNNING,
	THREAD_STOP,
	THREAD_READY_DELETE
};

enum eThreadType
{
	NORMAL_PTHREAD,
	AFFINITY_THREAD,
	STD_THREAD,
	THREAD_DEFAULT
};

typedef void* (*thread_process_fp) (void*) ;
namespace CCThread {
	
	class IThread {
		public:
			virtual ~IThread(){} ;
			virtual void start() = 0 ;
			virtual void stop() = 0 ;
			// Wait for the thread to finish; a second call is a no-op.
			virtual void join() = 0 ;
			eThreadStatus getStatus () { return mStatus.load() ;} ;
			void	setStatus( eThreadStatus status ) {
				mStatus.store(status) ;} ;
			virtual void destroy() = 0 ;
			void* 	getUsrData () { return mData;};
			virtual void setCPU(int cpuList[], int len) {} ;

			void	setUsrData (void* data ) {
				mData = data ;
			}
		private:
			std::atomic<eThreadStatus> mStatus{THREAD_INIT} ;
			void* mData = nullptr ;


	};
	class ThreadFactory
	{
		public:
    		static IThread* createThread(eThreadType threadType, thread_process_fp processfp, void* userData, int* cpuSet, int len ) ;
	};

}
#endif
