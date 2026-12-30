#ifndef STD_CONDITION_H
#define STD_CONDITION_H
#include <condition_variable>
#include "ILock.h"

namespace CCLock {
	class StdCondition : public ICondition {
		public:
			void wait(ILock& lock) override;
			bool waitUntil(ILock& lock, std::chrono::steady_clock::time_point deadline) override;
			void notifyOne() override;
			void notifyAll() override;
		private:
			std::condition_variable_any mCond;
	};
}
#endif
