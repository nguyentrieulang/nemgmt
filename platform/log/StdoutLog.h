#ifndef STDOUT_LOG_H_CCPLATFORM
#define STDOUT_LOG_H_CCPLATFORM
#include <atomic>
#include "ILog.h"

namespace CCLog {
	// One fwrite per line, format "<file> [ <line> ] <msg>\n". Holds no resource, so it can be
	// built on the stack whenever a line has to go to stdout.
	class StdoutLog : public ILog {
		public:
			// Does not flush: call flush() when standing in for a failed backend.
			bool write(int level, const char* file, int line, const char* msg, size_t len) noexcept override;
			void flush() noexcept override;
			void close() noexcept override;
		private:
			std::atomic<bool> mClosed{false};
	};
}
#endif
