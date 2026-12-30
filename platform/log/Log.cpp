#include <errno.h>
#include <stdarg.h>
#include <atomic>
#include <utility>
#include "ILog.h"
#include "SpdLog.h"
#include "StdoutLog.h"

namespace CCLog {
	// Keeps every published backend reachable for ever: a late LogPrint (another thread, a static
	// destructor) may still be using one. Raw links, no allocation; touched from main only.
	struct LogRegistry {
		static ILog* sRetired;
		static void keep(ILog* log) noexcept {
			log->mNextRetired = sRetired;
			sRetired = log;
		}
	};
	ILog* LogRegistry::sRetired = nullptr;

	namespace {
		// All constant-initialised, so LogPrint works before main and from static destructors.
		std::atomic<bool>  gEnabled{true};
		std::atomic<int>   gMinRank{0};          // 0 = everything
		std::atomic<ILog*> gBackend{nullptr};    // nullptr = StdoutLog
		bool               gOpen = false;        // main thread only

		int normalise(int level) noexcept {
			return (level >= FATAL_LOG && level <= DEBUG_LOG) ? level : ERROR_LOG;
		}

		int severityRank(int level) noexcept {
			switch (normalise(level)) {
				case FATAL_LOG: return 4;
				case WARN_LOG:  return 2;
				case INFO_LOG:  return 1;
				case DEBUG_LOG: return 0;
				default:        return 3;   // ERROR_LOG
			}
		}

		void publish(std::unique_ptr<ILog> backend, int level) noexcept {
			gMinRank.store(severityRank(level), std::memory_order_relaxed);
			ILog* raw = backend.release();
			LogRegistry::keep(raw);
			gBackend.store(raw, std::memory_order_release);
			gEnabled.store(true, std::memory_order_relaxed);
			gOpen = true;
		}

		// Reports why LogInit failed: straight to stdout, not filtered, silent if the log is off.
		void reportInitError(int line, const char* reason) noexcept {
			if (!gEnabled.load(std::memory_order_relaxed)) return;
			char msg[kMaxLogMessage];
			int n = snprintf(msg, sizeof(msg), "LogInit: %s", reason);
			if (n < 0) return;
			size_t len = static_cast<size_t>(n) < sizeof(msg) ? static_cast<size_t>(n) : sizeof(msg) - 1;
			for (size_t i = 0; i < len; ++i) {
				const unsigned char c = static_cast<unsigned char>(msg[i]);
				if (c < 0x20 || c == 0x7F) msg[i] = '?';
			}
			StdoutLog out;
			out.write(WARN_LOG, __FILE__, line, msg, len);
			out.flush();
		}
	}

	bool StdoutLog::write(int, const char* file, int line, const char* msg, size_t len) noexcept {
		if (mClosed.load(std::memory_order_relaxed)) return false;
		char out[kMaxLogMessage + 512];
		int n = snprintf(out, sizeof(out), "%s [ %d ] %.*s\n", file, line, static_cast<int>(len), msg);
		if (n < 0) return false;
		size_t size = static_cast<size_t>(n);
		if (size >= sizeof(out)) {
			size = sizeof(out) - 1;
			out[size - 1] = '\n';
		}
		fwrite(out, 1, size, stdout);
		return true;
	}

	void StdoutLog::flush() noexcept {
		fflush(stdout);
	}

	void StdoutLog::close() noexcept {
		mClosed.store(true, std::memory_order_relaxed);
	}

	bool LogInit(const LogConfig& cfg) {
		if (gOpen) return false;
		if (!cfg.enabled || (!cfg.toStdout && !cfg.toFile)) {
			gEnabled.store(false, std::memory_order_relaxed);
			gOpen = true;
			return true;
		}
		if (cfg.toFile && cfg.filePath.empty()) {
			reportInitError(__LINE__, "toFile is set but filePath is empty");
			return false;
		}
		std::string error;
		std::unique_ptr<SpdLog> backend = SpdLog::create(cfg, error);
		if (!backend) {
			reportInitError(__LINE__, error.c_str());
			return false;
		}
		publish(std::move(backend), cfg.level);
		return true;
	}

	bool LogInit(std::unique_ptr<ILog> custom) {
		if (gOpen || !custom) return false;
		publish(std::move(custom), INFO_LOG);
		return true;
	}

	void LogClose() noexcept {
		if (!gOpen) return;
		ILog* old = gBackend.exchange(nullptr, std::memory_order_acq_rel);
		if (old != nullptr) old->close();
		// A disabled log stays disabled until the next LogInit.
		if (gEnabled.load(std::memory_order_relaxed)) gMinRank.store(0, std::memory_order_relaxed);
		gOpen = false;
	}

	void setLogLevel(int level) noexcept {
		gMinRank.store(severityRank(level), std::memory_order_relaxed);
	}

	void logWrite(int level, const char* file, int line, const char* fmt, ...) noexcept {
		if (!gEnabled.load(std::memory_order_relaxed)) return;
		level = normalise(level);
		if (severityRank(level) < gMinRank.load(std::memory_order_relaxed)) return;
		const int savedErrno = errno;
		try {
			char msg[kMaxLogMessage];
			va_list ap;
			va_start(ap, fmt);
			int n = vsnprintf(msg, sizeof(msg), fmt, ap);
			va_end(ap);
			if (n < 0) n = snprintf(msg, sizeof(msg), "%s", fmt);
			size_t len = n < 0 ? 0 : static_cast<size_t>(n);
			if (len >= sizeof(msg)) {
				len = sizeof(msg) - 1;
				msg[len - 3] = msg[len - 2] = msg[len - 1] = '.';
			}
			msg[len] = '\0';
			// Control characters (newlines included) would let a peer forge log lines.
			for (size_t i = 0; i < len; ++i) {
				const unsigned char c = static_cast<unsigned char>(msg[i]);
				if (c < 0x20 || c == 0x7F) msg[i] = '?';
			}
			ILog* backend = gBackend.load(std::memory_order_acquire);
			if (backend == nullptr || !backend->write(level, file, line, msg, len)) {
				StdoutLog out;
				out.write(level, file, line, msg, len);
				if (backend != nullptr) out.flush();   // standing in for a failed or closed backend
			}
		} catch (...) {
		}
		errno = savedErrno;
	}
}
