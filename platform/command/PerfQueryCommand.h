#ifndef PERF_QUERY_COMMAND_H_CCPLATFORM
#define PERF_QUERY_COMMAND_H_CCPLATFORM
#include <stdint.h>
#include "ICommand.h"

namespace CCCommand {
	// Server side of PERF_GET: answers with the newest round of PerformanceMgmt and ends.
	// No reply if the module is not initialised.
	class PerfQueryCommand : public ICommand {
		public:
			int onStart  (CCWorker::Context& ctx, const CCMessage::IMessage* initial) override;   // CMD_STOP
			int onMessage(CCWorker::Context& ctx, const CCMessage::IMessage& msg) override;
			int onTimeout(CCWorker::Context& ctx, uint64_t timerId) override;
	};
}
#endif
