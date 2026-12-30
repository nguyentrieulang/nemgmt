// The only translation unit of ccplatform that includes spdlog. Callers only put the line in a
// bounded queue; one spdlog thread (async_logger + thread_pool) drives the single threaded sinks.
// A full queue drops the new line and counts it: LogPrint never waits for stdout or the disk.
#define SPDLOG_PREVENT_CHILD_FD
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <signal.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>
#include <chrono>
#include <stdexcept>
#include <utility>

#include <spdlog/async_logger.h>
#include <spdlog/details/log_msg.h>
#include <spdlog/details/thread_pool.h>
#include <spdlog/sinks/rotating_file_sink.h>
#include <spdlog/sinks/sink.h>
#include <spdlog/sinks/stdout_sinks.h>

#include "../lock/ILock.h"
#include "SpdLog.h"
#include "StdoutLog.h"

namespace CCLog {
	namespace {
		constexpr const char* kPattern = "[%Y-%m-%d %H:%M:%S.%e] [%l] [%t] [%s:%#] %v";

		spdlog::level::level_enum toSpd(int level) noexcept {
			switch (level) {
				case FATAL_LOG: return spdlog::level::critical;
				case WARN_LOG:  return spdlog::level::warn;
				case INFO_LOG:  return spdlog::level::info;
				case DEBUG_LOG: return spdlog::level::debug;
				default:        return spdlog::level::err;
			}
		}

		[[noreturn]] void reject(const std::string& path, const char* reason) {
			throw std::runtime_error("unsafe log path '" + path + "': " + reason);
		}

		// A directory somebody else can write into lets him swap the log file or a parent of it.
		void checkDir(const std::string& dir, bool isLogDir) {
			struct stat st;
			if (::lstat(dir.c_str(), &st) != 0) reject(dir, strerror(errno));
			if (!S_ISDIR(st.st_mode)) reject(dir, "not a real directory");
			if (st.st_uid != 0 && st.st_uid != ::geteuid()) reject(dir, "owned by another user");
			if (isLogDir) {
				if ((st.st_mode & 022) != 0) reject(dir, "log directory writable by group or others");
			} else if ((st.st_mode & 002) != 0 && (st.st_mode & S_ISVTX) == 0) {
				// Group write is accepted above the log directory (/var/log is root:syslog 0775).
				reject(dir, "parent directory writable by others");
			}
		}

		// Checks the whole directory chain, then creates the file (never a directory) with the
		// requested mode. Runs before every open of the file, rotation included.
		void checkLogPath(const std::string& path, mode_t mode) {
			const std::string::size_type slash = path.rfind('/');
			std::string dir = slash == std::string::npos ? "." : (slash == 0 ? "/" : path.substr(0, slash));
			if (dir[0] != '/') {
				char cwd[PATH_MAX];
				if (::getcwd(cwd, sizeof(cwd)) == nullptr) reject(dir, strerror(errno));
				dir = std::string(cwd) + "/" + dir;
			}

			std::string prefix = "/";
			std::string::size_type pos = dir.find_first_not_of('/');
			checkDir(prefix, pos == std::string::npos);
			while (pos != std::string::npos) {
				std::string::size_type end = dir.find('/', pos);
				if (end == std::string::npos) end = dir.size();
				if (prefix.size() > 1) prefix += '/';
				prefix.append(dir, pos, end - pos);
				pos = dir.find_first_not_of('/', end);
				checkDir(prefix, pos == std::string::npos);
			}

			struct stat st;
			if (::lstat(path.c_str(), &st) != 0) {
				if (errno != ENOENT) reject(path, strerror(errno));
			} else {
				if (!S_ISREG(st.st_mode)) reject(path, "not a regular file");
				if (st.st_uid != ::geteuid()) reject(path, "owned by another user");
			}

			const int fd = ::open(path.c_str(),
				O_WRONLY | O_CREAT | O_APPEND | O_NOFOLLOW | O_NONBLOCK | O_CLOEXEC, mode);
			if (fd < 0) reject(path, strerror(errno));
			const char* failure = nullptr;
			if (::fstat(fd, &st) != 0) failure = strerror(errno);
			else if (!S_ISREG(st.st_mode) || st.st_uid != ::geteuid()) failure = "not a regular file of this user";
			else if (::fchmod(fd, mode) != 0) failure = strerror(errno);
			::close(fd);
			if (failure != nullptr) reject(path, failure);
		}

		std::unique_ptr<spdlog::sinks::rotating_file_sink_st> makeFileSink(const LogConfig& cfg) {
			spdlog::file_event_handlers handlers;
			const mode_t mode = cfg.fileMode;
			handlers.before_open = [mode](const spdlog::filename_t& name) { checkLogPath(name, mode); };
			std::unique_ptr<spdlog::sinks::rotating_file_sink_st> sink(new spdlog::sinks::rotating_file_sink_st(
				cfg.filePath, cfg.maxFileSize, cfg.maxFiles, false, handlers));
			sink->set_pattern(kPattern);
			return sink;
		}

		// Line written by the backend itself about the state of the file.
		spdlog::details::log_msg noticeRecord(int line, const char* text, size_t len) {
			return spdlog::details::log_msg(spdlog::source_loc{__FILE__, line, nullptr}, "",
				spdlog::level::warn, spdlog::string_view_t(text, len));
		}

		constexpr size_t kQueueLines = 8192;   // lines waiting for the log thread
		constexpr std::chrono::seconds kDropReportEvery(1);

		// Everything that touches stdout or the file. After create() it runs on the log thread only,
		// so it needs no lock.
		class BackendSink final : public spdlog::sinks::sink {
			public:
				explicit BackendSink(const LogConfig& config) : mCfg(config) {
					if (mCfg.toStdout) {
						mOut.reset(new spdlog::sinks::stdout_sink_st());
						mOut->set_pattern(kPattern);
					}
					if (mCfg.toFile) mFile = makeFileSink(mCfg);
				}

				// Set once, before the first line is queued.
				void setPool(spdlog::details::thread_pool* pool) noexcept { mPool = pool; }

				void log(const spdlog::details::log_msg& record) override {
					try {
						reportDropped(false);
						emit(record);
					} catch (...) {
					}
				}

				void flush() override {
					if (mOut) {
						try { mOut->flush(); } catch (...) {}
					}
					if (mFile) {
						try { mFile->flush(); } catch (...) {}
					}
				}

				void set_pattern(const std::string&) override {}
				void set_formatter(std::unique_ptr<spdlog::formatter>) override {}

				// Last call on the log thread, the queue is empty by then.
				void finish() noexcept {
					try {
						reportDropped(true);
						flush();
						mFile.reset();
					} catch (...) {
					}
				}

			private:
				// Lines refused by a full queue, at most one notice per kDropReportEvery.
				void reportDropped(bool force) {
					if (mPool == nullptr) return;
					const size_t lost = mPool->discard_counter();
					if (lost == 0) return;
					const auto now = std::chrono::steady_clock::now();
					if (!force && now < mNextDropReport) return;
					mPool->reset_discard_counter();   // a line dropped between the two calls is not counted
					mNextDropReport = now + kDropReportEvery;
					char text[96];
					const int n = snprintf(text, sizeof(text), "log queue full, %llu line(s) dropped",
						static_cast<unsigned long long>(lost));
					if (n > 0) emit(noticeRecord(__LINE__, text, strlen(text)));
				}

				void emit(const spdlog::details::log_msg& record) {
					bool printed = false;
					if (mOut) {
						try {
							mOut->log(record);
							printed = true;
						} catch (...) {
						}
					}
					const bool filed = mCfg.toFile && toFile(record);
					if (!printed && !filed) {   // nobody took the line: plain stdout
						StdoutLog fallback;
						fallback.write(ERROR_LOG, record.source.filename, record.source.line,
							record.payload.data(), record.payload.size());
						fallback.flush();
					}
				}

				bool toFile(const spdlog::details::log_msg& record) {
					const std::chrono::milliseconds retry(mCfg.retryMs);
					if (!mFile) {
						const auto now = std::chrono::steady_clock::now();
						if (now < mRetryAt) {
							++mRedirected;
							return false;
						}
						try {
							mFile = makeFileSink(mCfg);
						} catch (...) {
							mRetryAt = now + retry;
							++mRedirected;
							return false;
						}
					}
					try {
						mFile->log(record);
						mFile->flush();
					} catch (...) {   // any exception, bad_alloc included: the sink state is unknown
						mFile.reset();
						mRetryAt = std::chrono::steady_clock::now() + retry;
						if (!mBroken) {
							mBroken = true;
							static const char kUnusable[] = "log file unusable, using stdout";
							StdoutLog fallback;
							fallback.write(WARN_LOG, __FILE__, __LINE__, kUnusable, sizeof(kUnusable) - 1);
							fallback.flush();
						}
						++mRedirected;
						return false;
					}
					if (mBroken) {   // only after write and flush succeeded
						mBroken = false;
						try {
							char text[128];
							const int n = snprintf(text, sizeof(text), "log file usable again, %llu line(s) redirected",
								static_cast<unsigned long long>(mRedirected));
							if (n > 0) {
								const auto notice = noticeRecord(__LINE__, text, strlen(text));
								if (mOut) mOut->log(notice);
								mFile->log(notice);
								mFile->flush();
							}
						} catch (...) {
						}
						mRedirected = 0;
					}
					return true;
				}

				const LogConfig mCfg;
				spdlog::details::thread_pool* mPool = nullptr;
				std::unique_ptr<spdlog::sinks::stdout_sink_st> mOut;            // only when toStdout
				std::unique_ptr<spdlog::sinks::rotating_file_sink_st> mFile;    // only when toFile, null if broken
				bool mBroken = false;
				std::chrono::steady_clock::time_point mRetryAt;
				std::chrono::steady_clock::time_point mNextDropReport;
				uint64_t mRedirected = 0;
		};

		// Signals stay with the threads of the application.
		void blockSignals() noexcept {
			sigset_t all;
			sigfillset(&all);
			pthread_sigmask(SIG_BLOCK, &all, nullptr);
		}
	}

	struct SpdLog::Impl {
		Impl() : lock(CCLock::LockFactory::createLock(STD_MUTEX_LOCK)) {}

		std::unique_ptr<CCLock::ILock> lock;   // guards the three members below, never held while writing
		std::shared_ptr<spdlog::details::thread_pool> pool;
		std::shared_ptr<spdlog::async_logger> logger;
		bool closed = false;
	};

	SpdLog::SpdLog(std::unique_ptr<Impl> impl) : mImpl(std::move(impl)) {}

	SpdLog::~SpdLog() = default;

	std::unique_ptr<SpdLog> SpdLog::create(const LogConfig& cfg, std::string& error) noexcept {
		try {
			// Declared before impl: on failure the pool (and its thread) must go before the sink.
			std::shared_ptr<BackendSink> sink = std::make_shared<BackendSink>(cfg);
			std::unique_ptr<Impl> impl(new Impl());
			BackendSink* raw = sink.get();   // kept alive by the logger until the log thread is joined
			impl->pool = std::make_shared<spdlog::details::thread_pool>(kQueueLines, 1,
				[] { blockSignals(); }, [raw] { raw->finish(); });
			raw->setPool(impl->pool.get());
			impl->logger = std::make_shared<spdlog::async_logger>("", sink, impl->pool,
				spdlog::async_overflow_policy::discard_new);
			return std::unique_ptr<SpdLog>(new SpdLog(std::move(impl)));
		} catch (const std::exception& e) {
			try { error = e.what(); } catch (...) {}   // the assignment may throw bad_alloc
		} catch (...) {
			try { error = "unknown error"; } catch (...) {}
		}
		return nullptr;
	}

	// true means the line is in the queue (or was counted as dropped): the caller must not print it.
	bool SpdLog::write(int level, const char* file, int line, const char* msg, size_t len) noexcept {
		try {
			Impl& m = *mImpl;
			CCLock::LockGuard guard(*m.lock);
			if (m.closed) return false;
			const spdlog::details::log_msg record(spdlog::source_loc{file, line, nullptr}, "",
				toSpd(level), spdlog::string_view_t(msg, len));
			// Straight to the pool: an exception (bad_alloc) reaches the caller's stdout fallback.
			m.pool->post_log(std::shared_ptr<spdlog::async_logger>(m.logger), record,
				spdlog::async_overflow_policy::discard_new);
			return true;
		} catch (...) {
			return false;
		}
	}

	// Asks the log thread to flush; does not wait for it.
	void SpdLog::flush() noexcept {
		try {
			Impl& m = *mImpl;
			CCLock::LockGuard guard(*m.lock);
			if (m.closed) return;
			m.pool->post_flush(std::shared_ptr<spdlog::async_logger>(m.logger),
				spdlog::async_overflow_policy::discard_new);
		} catch (...) {
		}
	}

	// Waits until the log thread has written every queued line and has stopped.
	void SpdLog::close() noexcept {
		try {
			std::shared_ptr<spdlog::details::thread_pool> pool;
			std::shared_ptr<spdlog::async_logger> logger;
			{
				CCLock::LockGuard guard(*mImpl->lock);
				if (mImpl->closed) return;
				mImpl->closed = true;
				pool.swap(mImpl->pool);
				logger.swap(mImpl->logger);
			}
			pool.reset();     // joins the log thread, which ends with BackendSink::finish()
			logger.reset();
		} catch (...) {
		}
	}
}
