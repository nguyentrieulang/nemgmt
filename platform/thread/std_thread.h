#ifndef STD_THREAD_H
#define STD_THREAD_H
#include <atomic>
#include <thread>
#include "IThread.h"

namespace CCThread {
	class StdThread: public IThread {
		private:
			std::thread mThread;
			std::atomic<std::thread::id> mThreadId;
			std::atomic<bool> mReady;
			thread_process_fp mProcessfp ;
		public:
			StdThread(thread_process_fp fp, void* userData);
			void start() override;
			void stop() override;
			void destroy() override;
			void join() override;
			~StdThread() override;
	};
}
#endif
