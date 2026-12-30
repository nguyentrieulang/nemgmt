#ifndef RX_THREAD_H_CCPLATFORM
#define RX_THREAD_H_CCPLATFORM
#include <atomic>
#include <functional>
#include <memory>
#include "../lock/ILock.h"
#include "../thread/IThread.h"

namespace CCTransport {
	// A receive thread shared by the endpoints: it waits in poll() on the data fd and on the
	// read end of a self-pipe. stop() writes one byte to the pipe to wake it; no periodic timeout.
	class RxThread {
		public:
			RxThread();
			~RxThread();                 // stop()
			RxThread(const RxThread&) = delete;
			RxThread& operator=(const RxThread&) = delete;

			// onReadable is called on the thread when dataFd is readable; it reads and dispatches.
			// It should return early once stopping() is true. False if pipe() or the thread fails,
			// or if start() was called before.
			bool start(int dataFd, std::function<void()> onReadable);
			// Idempotent. Wakes poll, joins and closes the pipe. On the thread itself (from
			// onReadable) it only sets the stop flag and logs an ERROR: the loop ends when
			// onReadable returns, and a later stop() from another thread joins.
			void stop();
			bool onThisThread() const;
			bool stopping() const { return mStop.load(); }

		private:
			static void* threadMain(void* usrData);
			void run();

			std::unique_ptr<CCLock::ILock> mLock;       // serializes start()/stop() (never taken by the thread)
			std::unique_ptr<CCThread::IThread> mThread;
			std::function<void()> mOnReadable;
			int mDataFd = -1;
			int mWakeRd = -1;
			int mWakeWr = -1;
			bool mStarted = false;
			std::atomic<bool> mStop{false};
	};
}
#endif
