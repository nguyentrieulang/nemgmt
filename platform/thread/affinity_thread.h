#ifndef NIX_THREAD_H
#define NIX_THREAD_H
#include <pthread.h>
#include "IThread.h"

#define NIX_THREAD_DELAY 500000
namespace CCThread {
	class AffinityThread: public IThread {
		private:
			pthread_t mThread;
			thread_process_fp mProcessfp ;
 			pthread_attr_t mAttr;
			cpu_set_t mCpuset;
			bool mStarted = false;
			bool mJoined = false;
			
			
		public:
			AffinityThread (thread_process_fp process_fp, void* data  ); 
			void start()  ;
			void stop()  ;
			void join()  ;
			void setCPU(int cpuList[], int len);
			void destroy()  ;
			~AffinityThread() ;

			
	};
}

#endif 
