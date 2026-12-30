#include "FileFirmwareStore.h"
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <string.h>
#include <sys/file.h>
#include <sys/stat.h>
#include <sys/statvfs.h>
#include <unistd.h>
#include <limits>
#include <memory>
#include <new>
#include <utility>
#include <vector>
#include "../log/ILog.h"
#include "../message/FwVersion.h"
#include "../utils/crc32.h"

namespace CCFirmware {
	namespace {
		const char* const kStaged     = "staged.img";
		const char* const kCurrent    = "current.img";
		const char* const kVersion    = "running.version";
		const char* const kVersionTmp = "running.version.tmp";
		constexpr size_t kMaxVersionFile = 32;
		constexpr size_t kReadPiece = 64 * 1024;

		// Creates name (which must not exist) with mode 0600 whatever the umask. -1 with errno set.
		int createFile(int dirFd, const char* name, int access) {
			const int fd = ::openat(dirFd, name, access | O_CREAT | O_EXCL | O_NOFOLLOW | O_CLOEXEC, 0600);
			if (fd < 0) return -1;
			if (::fchmod(fd, 0600) != 0) {
				const int error = errno;
				::close(fd);
				::unlinkat(dirFd, name, 0);
				errno = error;
				return -1;
			}
			return fd;
		}

		bool removeFile(int dirFd, const char* name) {
			return ::unlinkat(dirFd, name, 0) == 0 || errno == ENOENT;
		}

		bool isNoSpace(int error) {
			return error == ENOSPC || error == EDQUOT || error == EFBIG;
		}

		bool writeAll(int fd, const uint8_t* data, size_t len, off_t offset) {
			while (len > 0) {
				const ssize_t n = ::pwrite(fd, data, len, offset);
				if (n < 0 && errno == EINTR) continue;
				if (n <= 0) {
					if (n == 0) errno = EIO;
					return false;
				}
				data += n;
				len -= static_cast<size_t>(n);
				offset += n;
			}
			return true;
		}
	}

	FileFirmwareStore::FileFirmwareStore(FileFirmwareStoreConfig cfg) : mCfg(std::move(cfg)) {}

	FileFirmwareStore::~FileFirmwareStore() {
		closeStaged();
		if (mDirFd >= 0) ::close(mDirFd);
	}

	bool FileFirmwareStore::open() {
		if (mDirFd >= 0) return false;
		if (prepareDir() && readRunningVersion()) return true;
		if (mDirFd >= 0) ::close(mDirFd);
		mDirFd = -1;
		return false;
	}

	bool FileFirmwareStore::prepareDir() {
		const std::string& dir = mCfg.dir;
		if (dir.empty() || dir[0] != '/' || dir.find('\0') != std::string::npos) {
			LogPrint(ERROR_LOG, "firmware store: dir must be an absolute path");
			return false;
		}
		std::vector<std::string> parts;
		for (std::string::size_type pos = dir.find_first_not_of('/'); pos != std::string::npos;) {
			std::string::size_type end = dir.find('/', pos);
			if (end == std::string::npos) end = dir.size();
			parts.push_back(dir.substr(pos, end - pos));
			if (parts.back() == "." || parts.back() == "..") {
				LogPrint(ERROR_LOG, "firmware store: %s: . and .. are not allowed", dir.c_str());
				return false;
			}
			pos = dir.find_first_not_of('/', end);
		}
		if (parts.empty()) {
			LogPrint(ERROR_LOG, "firmware store: / cannot be the firmware directory");
			return false;
		}

		// Only the existence of the directory is checked: owner and mode are left to the
		// installation. The last level is created when missing.
		std::string path;
		for (size_t i = 0; i < parts.size(); ++i) path += '/' + parts[i];
		if (::mkdir(path.c_str(), 0700) != 0 && errno != EEXIST) {
			LogPrint(ERROR_LOG, "firmware store: cannot create %s: %s", path.c_str(), strerror(errno));
			return false;
		}
		mDirFd = ::open(path.c_str(), O_RDONLY | O_DIRECTORY | O_CLOEXEC);
		if (mDirFd < 0) {
			LogPrint(ERROR_LOG, "firmware store: cannot open %s: %s", path.c_str(), strerror(errno));
			return false;
		}
		// Before any file is touched: a second process would delete the image the first one is
		// receiving. The lock goes with the descriptor, so it cannot outlive the process.
		if (::flock(mDirFd, LOCK_EX | LOCK_NB) != 0) {
			const int error = errno;
			LogPrint(ERROR_LOG, "firmware store: %s: %s", path.c_str(),
				error == EWOULDBLOCK ? "another process uses this directory" : strerror(error));
			return false;
		}
		// Refuse at start-up a directory that would make every begin() fail.
		if (::faccessat(mDirFd, ".", W_OK | X_OK, AT_EACCESS) != 0) {
			LogPrint(ERROR_LOG, "firmware store: %s is not writable: %s", path.c_str(), strerror(errno));
			return false;
		}
		return true;
	}

	bool FileFirmwareStore::readRunningVersion() {
		// O_NONBLOCK: a FIFO in this place must not hang the start-up.
		const int fd = ::openat(mDirFd, kVersion, O_RDONLY | O_NOFOLLOW | O_NONBLOCK | O_CLOEXEC);
		if (fd < 0) {
			if (errno == ENOENT) {
				mRunning = mCfg.defaultVersion;
				return true;
			}
			LogPrint(ERROR_LOG, "firmware store: cannot open %s: %s", kVersion, strerror(errno));
			return false;
		}
		char text[kMaxVersionFile + 1];          // one more byte to notice a file that is too long
		size_t len = 0;
		bool ok = false;
		struct stat st;
		if (::fstat(fd, &st) == 0 && S_ISREG(st.st_mode)) {
			while (len < sizeof(text)) {
				const ssize_t n = ::read(fd, text + len, sizeof(text) - len);
				if (n < 0 && errno == EINTR) continue;
				if (n <= 0) {
					ok = n == 0;
					break;
				}
				len += static_cast<size_t>(n);
			}
		}
		::close(fd);
		if (len > kMaxVersionFile) ok = false;   // never parse a file that was cut at the buffer size
		if (ok) {
			if (len > 0 && text[len - 1] == '\n') --len;
			ok = CCMessage::parseFwVersion(std::string(text, len), mRunning);
		}
		if (!ok) LogPrint(ERROR_LOG, "firmware store: %s is not a valid version file", kVersion);
		return ok;
	}

	void FileFirmwareStore::closeStaged() {
		if (mFd >= 0) ::close(mFd);
		mFd = -1;
		mVerified = false;
	}

	FwStoreResult FileFirmwareStore::begin(uint32_t length) {
		closeStaged();
		mSize = 0;
		if (mDirFd < 0 || !removeFile(mDirFd, kStaged)) return FwStoreResult::kIoError;
		if (length == 0) return FwStoreResult::kIoError;
		if (length > mCfg.maxImageSize
				|| static_cast<uint64_t>(length) > static_cast<uint64_t>(std::numeric_limits<off_t>::max()))
			return FwStoreResult::kNoSpace;

		struct statvfs vfs;
		if (::fstatvfs(mDirFd, &vfs) != 0) return FwStoreResult::kIoError;
		const uint64_t avail = static_cast<uint64_t>(vfs.f_bavail) * static_cast<uint64_t>(vfs.f_frsize);
		// No addition: size + reserveBytes could wrap.
		if (avail < length || avail - length < mCfg.reserveBytes) return FwStoreResult::kNoSpace;

		const int fd = createFile(mDirFd, kStaged, O_RDWR);
		if (fd < 0) return isNoSpace(errno) ? FwStoreResult::kNoSpace : FwStoreResult::kIoError;
		int error;
		do {
			error = ::posix_fallocate(fd, 0, static_cast<off_t>(length));   // returns the error code
		} while (error == EINTR);
		if (error != 0) {
			::close(fd);
			removeFile(mDirFd, kStaged);
			LogPrint(ERROR_LOG, "firmware store: cannot reserve %u bytes: %s",
				static_cast<unsigned>(length), strerror(error));
			return isNoSpace(error) ? FwStoreResult::kNoSpace : FwStoreResult::kIoError;
		}
		mFd = fd;
		mSize = length;
		return FwStoreResult::kOk;
	}

	FwStoreResult FileFirmwareStore::write(uint32_t offset, const uint8_t* data, size_t len) {
		if (mFd < 0 || data == nullptr || len == 0 || offset > mSize || len > mSize - offset)
			return FwStoreResult::kIoError;
		mVerified = false;
		if (!writeAll(mFd, data, len, static_cast<off_t>(offset)))
			return isNoSpace(errno) ? FwStoreResult::kNoSpace : FwStoreResult::kIoError;
		return FwStoreResult::kOk;
	}

	FwStoreResult FileFirmwareStore::verify(uint32_t length, uint32_t expected,
			const std::atomic<bool>& cancel) {
		mVerified = false;
		if (mFd < 0 || length != mSize) return FwStoreResult::kIoError;
		if (cancel.load()) return FwStoreResult::kCancelled;
		if (::fdatasync(mFd) != 0) return FwStoreResult::kIoError;
		std::unique_ptr<uint8_t[]> buffer(new (std::nothrow) uint8_t[kReadPiece]);
		if (!buffer) return FwStoreResult::kIoError;

		uint32_t crc = 0;
		uint32_t done = 0;
		while (done < length) {
			if (cancel.load()) return FwStoreResult::kCancelled;
			const size_t left = length - done;
			const ssize_t n = ::pread(mFd, buffer.get(), left < kReadPiece ? left : kReadPiece,
				static_cast<off_t>(done));
			if (n < 0 && errno == EINTR) continue;
			if (n <= 0) return FwStoreResult::kIoError;        // error or shorter than announced
			crc = CCUtils::crc32Update(crc, buffer.get(), static_cast<size_t>(n));
			done += static_cast<uint32_t>(n);
		}
		if (crc != expected) return FwStoreResult::kCrcMismatch;
		mVerified = true;
		return FwStoreResult::kOk;
	}

	bool FileFirmwareStore::writeVersionTmp(uint32_t ver) {
		if (!removeFile(mDirFd, kVersionTmp)) return false;
		const int fd = createFile(mDirFd, kVersionTmp, O_WRONLY);
		if (fd < 0) return false;
		char line[kMaxVersionFile];
		const int len = snprintf(line, sizeof(line), "%s\n", CCMessage::formatFwVersion(ver).c_str());
		bool ok = len > 0 && static_cast<size_t>(len) < sizeof(line)
			&& writeAll(fd, reinterpret_cast<const uint8_t*>(line), static_cast<size_t>(len), 0)
			&& ::fsync(fd) == 0;
		if (::close(fd) != 0) ok = false;
		return ok;
	}

	FwStoreResult FileFirmwareStore::apply(uint32_t version) {
		if (mFd < 0 || !mVerified) return FwStoreResult::kIoError;
		LogPrint(WARN_LOG, "firmware store: apply %s: files only, nothing is installed",
			CCMessage::formatFwVersion(version).c_str());

		if (!writeVersionTmp(version)) {
			LogPrint(ERROR_LOG, "firmware store: cannot write %s: %s", kVersionTmp, strerror(errno));
			removeFile(mDirFd, kVersionTmp);
			return FwStoreResult::kIoError;
		}
		closeStaged();
		// The second rename is the commit point.
		if (::renameat(mDirFd, kStaged, mDirFd, kCurrent) != 0
				|| ::renameat(mDirFd, kVersionTmp, mDirFd, kVersion) != 0) {
			LogPrint(ERROR_LOG, "firmware store: apply failed: %s", strerror(errno));
			removeFile(mDirFd, kVersionTmp);
			return FwStoreResult::kIoError;
		}
		if (::fsync(mDirFd) != 0)
			LogPrint(WARN_LOG, "firmware store: cannot sync the directory: %s", strerror(errno));
		return FwStoreResult::kOk;
	}

	FwStoreResult FileFirmwareStore::discard() {
		closeStaged();
		if (mDirFd < 0 || !removeFile(mDirFd, kStaged)) return FwStoreResult::kIoError;
		return FwStoreResult::kOk;
	}

	uint32_t FileFirmwareStore::runningVersion() {
		return mRunning;
	}
}
