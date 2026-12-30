#include "std_thread.h"

namespace CCThread {
	StdThread::StdThread(thread_process_fp fp, void* userData)
		: mThreadId(std::thread::id()), mReady(false), mProcessfp(fp) {
		setUsrData(userData);
		setStatus(THREAD_INIT);
	}

	void StdThread::start() {
		if (mThread.joinable()) return;
		setStatus(THREAD_RUNNING);
		mReady = false;
		mThread = std::thread([this] {
			mThreadId = std::this_thread::get_id();
			// Wait until start() finished assigning mThread, so that join()/the
			// destructor (possibly run from fp itself) never race with the assignment.
			while (!mReady.load()) std::this_thread::yield();
			mProcessfp(this);
		});
		mReady = true;
	}

	void StdThread::stop() {
		setStatus(THREAD_STOP);
	}

	void StdThread::destroy() {
		stop();
	}

	void StdThread::join() {
		if (mThread.joinable() && mThreadId.load() != std::this_thread::get_id())
			mThread.join();
	}

	StdThread::~StdThread() {
		stop();
		if (mThread.joinable()) {
			if (mThreadId.load() == std::this_thread::get_id())
				mThread.detach();
			else
				mThread.join();
		}
	}
}
