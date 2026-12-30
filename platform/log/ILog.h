#ifndef ILOG_H_CCPLATFORM
#define ILOG_H_CCPLATFORM
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/types.h>
#include <memory>
#include <string>

// Note: the numbers are not ordered by severity (INFO 2 < WARN 3).
#define FATAL_LOG 0
#define ERROR_LOG 1
#define INFO_LOG  2
#define WARN_LOG  3
#define DEBUG_LOG 4

namespace CCLog {
	// Size of the formatted message buffer, terminating NUL included.
	constexpr size_t kMaxLogMessage = 1024;

	struct LogRegistry;

	class ILog {
		public:
			virtual ~ILog() = default;
			// msg is already formatted and sanitised. Returns false if the caller must write the
			// line to stdout itself.
			virtual bool write(int level, const char* file, int line, const char* msg, size_t len) noexcept = 0;
			virtual void flush() noexcept = 0;
			// Later write() calls return false.
			virtual void close() noexcept = 0;
		private:
			friend struct LogRegistry;
			ILog* mNextRetired = nullptr;   // published backends are kept, never destroyed
	};

	struct LogConfig {
		bool        enabled     = true;               // master switch
		int         level       = INFO_LOG;           // this severity and above
		bool        toStdout    = true;
		bool        toFile      = false;
		std::string filePath;                         // required when toFile is true
		size_t      maxFileSize = 10 * 1024 * 1024;   // bytes
		size_t      maxFiles    = 3;                  // old files kept
		mode_t      fileMode    = 0640;
		uint32_t    retryMs     = 10000;              // reopen interval of a broken file
	};

	// LogInit and LogClose are called from main only: LogInit before any platform thread exists,
	// LogClose after all of them are joined. LogInit returns false, changing nothing, if a log is
	// already open or the new one cannot be opened.
	bool LogInit(const LogConfig& cfg);
	bool LogInit(std::unique_ptr<ILog> custom);       // tests, or another library
	void LogClose() noexcept;
	// Changes the filter only: never turns a disabled log back on.
	void setLogLevel(int level) noexcept;

	void logWrite(int level, const char* file, int line, const char* fmt, ...) noexcept
		__attribute__((format(printf, 4, 5)));
}

#define LogPrint(LEVEL, ...) \
	do { ::CCLog::logWrite((LEVEL), __FILE__, __LINE__, __VA_ARGS__); } while (0)

#endif
