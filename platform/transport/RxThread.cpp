#include "RxThread.h"
#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <string.h>
#include <unistd.h>
#include "../log/ILog.h"

using namespace CCThread;
using namespace CCLock;

namespace CCTransport {
	namespace {
		// The RxThread whose loop runs on this thread; nullptr on any other thread.
		thread_local const RxThread* tCurrentRx = nullptr;
	}

	RxThread::RxThread() : mLock(LockFactory::createLock(STD_MUTEX_LOCK)) {}

	RxThread::~RxThread() {
		stop();
	}

	void* RxThread::threadMain(void* usrData) {
		IThread* thread = static_cast<IThread*>(usrData);
		RxThread* self = static_cast<RxThread*>(thread->getUsrData());
		if (self != nullptr) {
			tCurrentRx = self;
			self->run();
			tCurrentRx = nullptr;
		}
		return nullptr;
	}

	bool RxThread::onThisThread() const {
		return tCurrentRx == this;
	}

	bool RxThread::start(int dataFd, std::function<void()> onReadable) {
		LockGuard g(*mLock);
		if (mStarted || mStop.load() || dataFd < 0 || !onReadable) return false;
		int fds[2];
		if (pipe(fds) != 0) {
			LogPrint(ERROR_LOG, "RxThread: pipe() failed: %s", strerror(errno));
			return false;
		}
		fcntl(fds[0], F_SETFD, FD_CLOEXEC);
		fcntl(fds[1], F_SETFD, FD_CLOEXEC);
		fcntl(fds[1], F_SETFL, fcntl(fds[1], F_GETFL) | O_NONBLOCK);
		IThread* thread = ThreadFactory::createThread(STD_THREAD, threadMain, this, nullptr, 0);
		if (thread == nullptr) {
			LogPrint(ERROR_LOG, "RxThread: cannot create the receive thread");
			::close(fds[0]);
			::close(fds[1]);
			return false;
		}
		mDataFd = dataFd;
		mWakeRd = fds[0];
		mWakeWr = fds[1];
		mOnReadable = std::move(onReadable);
		mThread.reset(thread);
		mStarted = true;
		mThread->start();
		return true;
	}

	void RxThread::run() {
		while (!mStop.load()) {
			struct pollfd fds[2];
			fds[0].fd = mDataFd;
			fds[0].events = POLLIN;
			fds[0].revents = 0;
			fds[1].fd = mWakeRd;
			fds[1].events = POLLIN;
			fds[1].revents = 0;
			int r = poll(fds, 2, -1);
			if (r < 0) {
				if (errno == EINTR) continue;
				LogPrint(ERROR_LOG, "RxThread: poll() failed: %s", strerror(errno));
				return;
			}
			if (mStop.load() || fds[1].revents != 0) return;
			if (fds[0].revents & POLLNVAL) {
				LogPrint(ERROR_LOG, "RxThread: data fd %d is not open", mDataFd);
				return;
			}
			if (fds[0].revents & (POLLIN | POLLERR | POLLHUP)) mOnReadable();
		}
	}

	void RxThread::stop() {
		mStop.store(true);
		if (onThisThread()) {
			LogPrint(ERROR_LOG, "RxThread: stop() on the receive thread itself: not joined, the loop ends after this callback");
			return;
		}
		LockGuard g(*mLock);
		if (mWakeWr >= 0) {
			ssize_t w;
			do {
				w = write(mWakeWr, "x", 1);
			} while (w < 0 && errno == EINTR);
		}
		if (mThread) {
			mThread->join();
			mThread.reset();
		}
		if (mWakeRd >= 0) ::close(mWakeRd);
		if (mWakeWr >= 0) ::close(mWakeWr);
		mWakeRd = -1;
		mWakeWr = -1;
		mDataFd = -1;
	}
}
