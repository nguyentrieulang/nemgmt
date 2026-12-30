#ifndef SAMPLE_RESPONDER_COMMAND_H_CCPLATFORM
#define SAMPLE_RESPONDER_COMMAND_H_CCPLATFORM
#include "ICommand.h"

namespace CCCommand {
	// Built for one request. Prints it, replies to its sender (ctx.reply) and stops.
	// Demo command: prints to stdout on the worker thread; not for production.
	class SampleResponderCommand : public ICommand {
		public:
			int onStart   (CCWorker::Context& ctx, const CCMessage::IMessage* initial) override;
			int onMessage (CCWorker::Context& ctx, const CCMessage::IMessage& msg) override;
			int onTimeout (CCWorker::Context& ctx, uint64_t timerId) override;
	};
}
#endif
