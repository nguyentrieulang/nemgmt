#ifndef BLOCKING_POOL_H_CCPLATFORM
#define BLOCKING_POOL_H_CCPLATFORM
#include <stddef.h>
#include <deque>
#include <functional>
#include <memory>
#include <vector>
#include "../thread/IThread.h"
#include "../lock/ILock.h"

namespace CCWorker {
	// Fixed set of threads that run blocking jobs, fed by a bounded FIFO queue.
	// A running job is never cancelled: stop() waits for it.
	class BlockingPool {
		public:
			BlockingPool(size_t threads, size_t queueLimit);   // threads == 0 -> disabled: submit() false
			~BlockingPool();                                   // stop()
			BlockingPool(const BlockingPool&) = delete;
			BlockingPool& operator=(const BlockingPool&) = delete;

			// Starts the threads. Idempotent; does nothing after stop() or when disabled.
			void   start();
			// Queues job. false (job destroyed by the caller's frame) if not running or the queue
			// holds queueLimit jobs (queueLimit 0 = unlimited).
			bool   submit(std::function<void()> job);
			// Idempotent. Stops accepting, drops queued jobs, waits for running jobs, joins.
			// Must not run on a pool thread (it would join itself): logs ERROR and returns.
			void   stop();
			// true on a thread of any BlockingPool (thread_local flag), for Shutdown().
			static bool onPoolThread();
			size_t threadCount() const { return mThreads.size(); }
			size_t queued() const;                              // under the lock

		private:
			friend void* poolThreadMain(void* usrData);
			void run();

			const size_t                        mQueueLimit;
			// Guarded by mLock.
			std::unique_ptr<CCLock::ILock>      mLock;
			std::unique_ptr<CCLock::ICondition> mCond;
			std::deque<std::function<void()>>   mQueue;
			bool                                mRunning = false;
			bool                                mStopped = false;
			// Serialises start() and the joins of concurrent stop() calls. Never taken by a pool thread.
			std::unique_ptr<CCLock::ILock>      mJoinLock;
			std::vector<std::unique_ptr<CCThread::IThread>> mThreads;
	};
}

#endif
