#include "FifoEndpoint.h"
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <signal.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <unordered_map>
#include "../log/ILog.h"

using namespace CCLock;

namespace CCTransport {
	namespace {
		constexpr size_t kHeaderLen   = 4;   // frameLen + pathLen
		constexpr size_t kMaxFrameLen = 2 + FifoEndpoint::kMaxPathLen + kMaxPayload;   // value of frameLen
		static_assert(2 + kMaxFrameLen <= PIPE_BUF, "a FIFO frame must be written atomically");

		// Paths learnt from received frames are capped: a sender chooses the path it claims, and
		// entries are never removed. Paths registered by fifoAddress() (our own code) are not.
		constexpr size_t kMaxLearntPaths = 4096;

		// Process-wide path <-> id table. Ids start at 1 and are never reused.
		struct Registry {
			std::unique_ptr<ILock> lock;
			std::unordered_map<std::string, uint64_t> byPath;
			std::unordered_map<uint64_t, std::string> byId;
			uint64_t next = 1;
			size_t learnt = 0;              // entries added by lookupOrLearn()
			bool capWarned = false;
			Registry() : lock(LockFactory::createLock(STD_MUTEX_LOCK)) {}
		};

		Registry& registry() {
			// Never destroyed: receive threads may still look up paths during process exit.
			static Registry* r = new Registry();
			return *r;
		}

		// write() with SIGPIPE blocked on this thread, so a reader that went away between
		// open() and write() gives EPIPE instead of killing the process.
		ssize_t writeNoSigpipe(int fd, const void* buf, size_t len) {
			sigset_t pipeSet;
			sigset_t oldSet;
			sigset_t pending;
			sigemptyset(&pipeSet);
			sigaddset(&pipeSet, SIGPIPE);
			sigemptyset(&pending);
			sigpending(&pending);
			bool wasPending = sigismember(&pending, SIGPIPE) == 1;
			pthread_sigmask(SIG_BLOCK, &pipeSet, &oldSet);
			ssize_t n;
			do {
				n = write(fd, buf, len);
			} while (n < 0 && errno == EINTR);
			int savedErrno = errno;
			if (n < 0 && savedErrno == EPIPE && !wasPending) {
				struct timespec zero;
				zero.tv_sec = 0;
				zero.tv_nsec = 0;
				while (sigtimedwait(&pipeSet, nullptr, &zero) < 0 && errno == EINTR) {}
			}
			pthread_sigmask(SIG_SETMASK, &oldSet, nullptr);
			errno = savedErrno;
			return n;
		}

		size_t readU16(const uint8_t* p) {
			return (static_cast<size_t>(p[0]) << 8) | p[1];
		}

		void writeU16(uint8_t* p, size_t v) {
			p[0] = static_cast<uint8_t>((v >> 8) & 0xFF);
			p[1] = static_cast<uint8_t>(v & 0xFF);
		}

		// The id of a sender path from a received frame; 0 (no reply possible) once
		// kMaxLearntPaths new paths have been learnt.
		uint64_t lookupOrLearn(const std::string& path) {
			Registry& r = registry();
			LockGuard g(*r.lock);
			auto it = r.byPath.find(path);
			if (it != r.byPath.end()) return it->second;
			if (r.learnt >= kMaxLearntPaths) {
				if (!r.capWarned) {
					r.capWarned = true;
					LogPrint(WARN_LOG, "FifoEndpoint: %zu sender paths learnt, frames from new paths get no reply address",
					         kMaxLearntPaths);
				}
				return 0;
			}
			++r.learnt;
			uint64_t id = r.next++;
			r.byPath.emplace(path, id);
			r.byId.emplace(id, path);
			return id;
		}

		// An existing path we may read from: a FIFO (not a symlink) owned by us, no group or
		// other permissions, so no other user can read our traffic or inject frames.
		bool checkOwnFifo(const struct stat& st, const std::string& path) {
			if (!S_ISFIFO(st.st_mode)) {
				LogPrint(ERROR_LOG, "FifoEndpoint: %s exists and is not a FIFO", path.c_str());
				return false;
			}
			if (st.st_uid != geteuid() || (st.st_mode & 077) != 0) {
				LogPrint(ERROR_LOG, "FifoEndpoint: %s is not owned by this user with mode 0600 (uid %u, mode %o)",
				         path.c_str(), (unsigned)st.st_uid, (unsigned)(st.st_mode & 0777));
				return false;
			}
			return true;
		}
	}

	uint64_t fifoAddress(const std::string& path) {
		if (path.empty()) return 0;
		Registry& r = registry();
		LockGuard g(*r.lock);
		auto it = r.byPath.find(path);
		if (it != r.byPath.end()) return it->second;
		uint64_t id = r.next++;
		r.byPath.emplace(path, id);
		r.byId.emplace(id, path);
		return id;
	}

	std::string fifoPath(uint64_t addr) {
		Registry& r = registry();
		LockGuard g(*r.lock);
		auto it = r.byId.find(addr);
		return it == r.byId.end() ? std::string() : it->second;
	}

	std::unique_ptr<IEndpoint> createFifoEndpoint(const std::string& path) {
		return std::unique_ptr<IEndpoint>(new FifoEndpoint(path));
	}

	FifoEndpoint::FifoEndpoint(const std::string& path)
		: mPath(path), mLock(LockFactory::createLock(STD_MUTEX_LOCK)) {}

	FifoEndpoint::~FifoEndpoint() {
		close();
	}

	bool FifoEndpoint::open(RxCallback onReceive) {
		LockGuard g(*mLock);
		if (mState != State::Fresh || !onReceive) return false;
		mState = State::Closed;   // a failed open is final as well

		if (mPath.empty() || mPath.size() > kMaxPathLen) {
			LogPrint(ERROR_LOG, "FifoEndpoint: path length %zu is not in 1..%zu", mPath.size(), kMaxPathLen);
			return false;
		}
		bool created = false;
		if (mkfifo(mPath.c_str(), 0600) == 0) {
			created = true;
		} else if (errno == EEXIST) {
			struct stat st;
			if (lstat(mPath.c_str(), &st) != 0) {
				LogPrint(ERROR_LOG, "FifoEndpoint: lstat(%s) failed: %s", mPath.c_str(), strerror(errno));
				return false;
			}
			if (!checkOwnFifo(st, mPath)) return false;
			// A FIFO left by a crash has no reader: opening it for writing fails with ENXIO.
			// If that open succeeds, another endpoint (here or in another process) reads it.
			int probe = ::open(mPath.c_str(), O_WRONLY | O_NONBLOCK | O_NOFOLLOW | O_CLOEXEC);
			if (probe >= 0) {
				::close(probe);
				LogPrint(ERROR_LOG, "FifoEndpoint: %s is already open for reading by another endpoint", mPath.c_str());
				return false;
			}
			if (errno != ENXIO) {
				LogPrint(ERROR_LOG, "FifoEndpoint: open(%s) to probe for a reader failed: %s", mPath.c_str(), strerror(errno));
				return false;
			}
		} else {
			LogPrint(ERROR_LOG, "FifoEndpoint: mkfifo(%s) failed: %s", mPath.c_str(), strerror(errno));
			return false;
		}

		int rd = ::open(mPath.c_str(), O_RDONLY | O_NONBLOCK | O_NOFOLLOW | O_CLOEXEC);
		if (rd < 0) {
			LogPrint(ERROR_LOG, "FifoEndpoint: open(%s) for reading failed: %s", mPath.c_str(), strerror(errno));
			if (created) unlink(mPath.c_str());
			return false;
		}
		struct stat rst;
		if (fstat(rd, &rst) != 0 || !checkOwnFifo(rst, mPath)) {   // the path may have changed since lstat
			::close(rd);
			if (created) unlink(mPath.c_str());
			return false;
		}
		int wr = ::open(mPath.c_str(), O_WRONLY | O_NONBLOCK | O_NOFOLLOW | O_CLOEXEC);
		if (wr < 0) {
			LogPrint(ERROR_LOG, "FifoEndpoint: open(%s) for writing failed: %s", mPath.c_str(), strerror(errno));
			::close(rd);
			if (created) unlink(mPath.c_str());
			return false;
		}
		mRdFd = rd;
		mDummyWrFd = wr;
		mCreated = created;
		mCallback = std::move(onReceive);
		fifoAddress(mPath);   // register our own path so replies to us resolve
		if (!mRx.start(rd, [this] { onReadable(); })) {
			::close(rd);
			::close(wr);
			if (created) unlink(mPath.c_str());
			mRdFd = -1;
			mDummyWrFd = -1;
			mCreated = false;
			return false;
		}
		mState = State::Open;
		return true;
	}

	void FifoEndpoint::onReadable() {
		uint8_t tmp[4096];
		for (;;) {
			if (mRx.stopping()) return;
			ssize_t n = read(mRdFd, tmp, sizeof(tmp));
			if (n < 0) {
				if (errno == EINTR) continue;
				if (errno != EAGAIN && errno != EWOULDBLOCK)
					LogPrint(ERROR_LOG, "FifoEndpoint: read(%s) failed: %s", mPath.c_str(), strerror(errno));
				return;
			}
			if (n == 0) return;   // no writer; cannot happen while the dummy writer is open
			mPending.insert(mPending.end(), tmp, tmp + n);
			dispatchFrames();
		}
	}

	void FifoEndpoint::dispatchFrames() {
		size_t off = 0;
		while (mPending.size() - off >= 2) {
			if (mRx.stopping()) {
				mPending.clear();
				return;
			}
			const uint8_t* p = mPending.data() + off;
			size_t frameLen = readU16(p);
			if (frameLen < 2 || frameLen > kMaxFrameLen) {
				uint64_t dropped = 0;
				if (mBadFrameLimit.allow(std::chrono::steady_clock::now(), dropped))
					LogPrint(WARN_LOG, "FifoEndpoint: corrupt frame (frameLen %zu) on %s, dropping %zu buffered bytes (%llu dropped since the last one)",
					         frameLen, mPath.c_str(), mPending.size() - off, static_cast<unsigned long long>(dropped));
				mPending.clear();
				return;
			}
			if (mPending.size() - off < 2 + frameLen) break;
			size_t pathLen = readU16(p + 2);
			if (pathLen > frameLen - 2 || pathLen > kMaxPathLen || frameLen - 2 - pathLen > kMaxPayload) {
				uint64_t dropped = 0;
				if (mBadPathLimit.allow(std::chrono::steady_clock::now(), dropped))
					LogPrint(WARN_LOG, "FifoEndpoint: corrupt frame (pathLen %zu, frameLen %zu) on %s, dropping %zu buffered bytes (%llu dropped since the last one)",
					         pathLen, frameLen, mPath.c_str(), mPending.size() - off, static_cast<unsigned long long>(dropped));
				mPending.clear();
				return;
			}
			const uint8_t* pathBytes = p + kHeaderLen;
			// The sender path is self-declared and not authenticated; see FifoEndpoint.h.
			uint64_t from = pathLen == 0 ? 0
			              : lookupOrLearn(std::string(reinterpret_cast<const char*>(pathBytes), pathLen));
			mCallback(pathBytes + pathLen, static_cast<int>(frameLen - 2 - pathLen), from);
			off += 2 + frameLen;
		}
		mPending.erase(mPending.begin(), mPending.begin() + static_cast<std::ptrdiff_t>(off));
	}

	int FifoEndpoint::sendTo(const uint8_t* buf, int len, uint64_t addr) {
		if (len < 0 || len > kMaxPayload || (buf == nullptr && len > 0)) return -1;
		std::string to = fifoPath(addr);
		if (to.empty()) return -1;

		uint8_t frame[kHeaderLen + kMaxPathLen + kMaxPayload];
		size_t pathLen = mPath.size();
		size_t total = kHeaderLen + pathLen + static_cast<size_t>(len);
		writeU16(frame, 2 + pathLen + static_cast<size_t>(len));
		writeU16(frame + 2, pathLen);
		memcpy(frame + kHeaderLen, mPath.data(), pathLen);
		if (len > 0) memcpy(frame + kHeaderLen + pathLen, buf, static_cast<size_t>(len));

		// Decide under mLock, log after releasing it: writing the log may block.
		enum class Fail { None, NotFifo, Open, Fstat, Write };
		Fail fail = Fail::None;
		int err = 0;
		ssize_t n = 0;
		bool logIt = false;
		uint64_t dropped = 0;
		{
			LockGuard g(*mLock);
			if (mState != State::Open) return -1;
			// Check before open(): opening a device or a regular file for writing can have effects.
			struct stat lst;
			if (lstat(to.c_str(), &lst) != 0 || !S_ISFIFO(lst.st_mode)) {
				fail = Fail::NotFifo;
				logIt = mNotFifoLimit.allow(std::chrono::steady_clock::now(), dropped);
			} else {
				int fd = ::open(to.c_str(), O_WRONLY | O_NONBLOCK | O_NOFOLLOW | O_CLOEXEC);
				if (fd < 0) {
					// ENXIO: nobody has the FIFO open for reading.
					err = errno;
					fail = Fail::Open;
					logIt = mOpenFailLimit.allow(std::chrono::steady_clock::now(), dropped);
				} else {
					struct stat st;
					if (fstat(fd, &st) != 0 || !S_ISFIFO(st.st_mode)) {
						fail = Fail::Fstat;
						logIt = mFstatLimit.allow(std::chrono::steady_clock::now(), dropped);
					} else {
						n = writeNoSigpipe(fd, frame, total);
						if (n != static_cast<ssize_t>(total)) {
							err = errno;
							fail = Fail::Write;
							logIt = mWriteFailLimit.allow(std::chrono::steady_clock::now(), dropped);
						}
					}
					::close(fd);
				}
			}
		}
		if (fail == Fail::None) return len;
		if (logIt) {
			const unsigned long long lost = static_cast<unsigned long long>(dropped);
			switch (fail) {
				case Fail::NotFifo:
				case Fail::Fstat:
					LogPrint(ERROR_LOG, "FifoEndpoint: %s is not a FIFO (%llu dropped since the last one)", to.c_str(), lost);
					break;
				case Fail::Open:
					LogPrint(ERROR_LOG, "FifoEndpoint: open(%s) for sending failed: %s (%llu dropped since the last one)",
					         to.c_str(), strerror(err), lost);
					break;
				case Fail::Write:
					LogPrint(ERROR_LOG, "FifoEndpoint: write to %s failed: %s (%llu dropped since the last one)",
					         to.c_str(), n < 0 ? strerror(err) : "short write", lost);
					break;
				case Fail::None:
					break;
			}
		}
		return -1;
	}

	void FifoEndpoint::close() {
		mRx.stop();   // never with mLock held: the callback may take it through sendTo()
		LockGuard g(*mLock);
		if (mRdFd >= 0) ::close(mRdFd);
		if (mDummyWrFd >= 0) ::close(mDummyWrFd);
		mRdFd = -1;
		mDummyWrFd = -1;
		if (mCreated) {
			unlink(mPath.c_str());
			mCreated = false;
		}
		mState = State::Closed;
	}
}
