#ifndef LOG_RATE_LIMIT_H_CCPLATFORM
#define LOG_RATE_LIMIT_H_CCPLATFORM
#include <stdint.h>
#include <chrono>

namespace CCLog {
	// At most one line per interval for one call site. Not thread-safe: the caller serialises
	// (its own lock, or a single thread).
	class LogRateLimit {
		public:
			static constexpr std::chrono::milliseconds kDefaultInterval{5000};

			explicit LogRateLimit(std::chrono::milliseconds interval = kDefaultInterval)
				: mInterval(interval) {}

			// true: log now; dropped = lines suppressed since the previous true.
			bool allow(std::chrono::steady_clock::time_point now, uint64_t& dropped) {
				if (mLogged && now - mLast < mInterval) {
					++mDropped;
					return false;
				}
				dropped = mDropped;
				mDropped = 0;
				mLogged = true;
				mLast = now;
				return true;
			}

		private:
			const std::chrono::milliseconds mInterval;
			std::chrono::steady_clock::time_point mLast;
			uint64_t mDropped = 0;
			bool mLogged = false;
	};
}
#endif
