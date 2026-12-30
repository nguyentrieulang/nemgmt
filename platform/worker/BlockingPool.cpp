#include "BlockingPool.h"
#include <exception>
#include <utility>
#include "../log/ILog.h"

using namespace CCThread ;
using namespace CCLock ;

namespace CCWorker {
	namespace {
		// Set for the whole life of a pool thread; false on any other thread.
		thread_local bool tOnPoolThread = false;
	}

	void* poolThreadMain(void* usrData) {
		IThread* thread = static_cast<IThread*>(usrData);
		BlockingPool* pool = static_cast<BlockingPool*>(thread->getUsrData());
		if (pool != nullptr) {
			tOnPoolThread = true;
			pool->run();
			tOnPoolThread = false;
		}
		return nullptr;
	}

	BlockingPool::BlockingPool(size_t threads, size_t queueLimit)
		: mQueueLimit(queueLimit),
		  mLock(LockFactory::createLock(STD_MUTEX_LOCK)),
		  mCond(LockFactory::createCondition()),
		  mJoinLock(LockFactory::createLock(STD_MUTEX_LOCK)) {
		for (size_t i = 0; i < threads; ++i)
			mThreads.emplace_back(ThreadFactory::createThread(STD_THREAD, poolThreadMain, this, nullptr, 0));
	}

	BlockingPool::~BlockingPool() {
		stop();
	}

	bool BlockingPool::onPoolThread() {
		return tOnPoolThread;
	}

	void BlockingPool::start() {
		LockGuard j(*mJoinLock);                 // a concurrent stop() joins only after the threads exist
		{
			LockGuard g(*mLock);
			if (mRunning || mStopped || mThreads.empty()) return;
			mRunning = true;
		}
		for (auto& t : mThreads) t->start();
	}

	bool BlockingPool::submit(std::function<void()> job) {
		if (!job) return false;
		LockGuard g(*mLock);
		if (!mRunning || (mQueueLimit != 0 && mQueue.size() >= mQueueLimit)) return false;   // 0 = unlimited
		mQueue.push_back(std::move(job));
		mCond->notifyOne();
		return true;
	}

	void BlockingPool::stop() {
		if (tOnPoolThread) {
			LogPrint(ERROR_LOG, "BlockingPool::stop() called on a pool thread: not allowed, ignored");
			return;
		}
		std::deque<std::function<void()>> dropped;
		{
			LockGuard g(*mLock);
			mRunning = false;
			mStopped = true;
			dropped.swap(mQueue);
			mCond->notifyAll();
		}
		dropped.clear();                         // destroy dropped jobs outside the lock
		LockGuard j(*mJoinLock);
		for (auto& t : mThreads) t->join();      // join() is a no-op once joined / never started
	}

	size_t BlockingPool::queued() const {
		LockGuard g(*mLock);
		return mQueue.size();
	}

	void BlockingPool::run() {
		for (;;) {
			std::function<void()> job;
			{
				LockGuard g(*mLock);
				while (mQueue.empty() && mRunning) mCond->wait(*mLock);
				if (!mRunning) return;           // queued jobs are dropped by stop()
				job = std::move(mQueue.front());
				mQueue.pop_front();
			}
			try {
				job();                           // no lock held
			} catch (const std::exception& e) {
				LogPrint(ERROR_LOG, "BlockingPool: job threw: %s", e.what());
			} catch (...) {
				LogPrint(ERROR_LOG, "BlockingPool: job threw an unknown exception");
			}
			job = nullptr;                       // destroy captured state outside the lock
		}
	}
}
