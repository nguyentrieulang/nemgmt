#ifndef ICOMMAND_H_CCPLATFORM
#define ICOMMAND_H_CCPLATFORM
#include <stdint.h>
#include <memory>
#include "CommandTypes.h"
#include "../message/IMessage.h"
#include "../worker/JobResult.h"

namespace CCWorker {
	class Context;
}

namespace CCCommand {
	// A command is created by WorkerManagement::create<T>() and owned by one worker.
	// Every callback and the destructor run on that worker's thread only.
	// Callbacks return CMD_CONTINUE (keep the command) or CMD_STOP (destroy it right after the call).
	// A callback that throws is treated as CMD_STOP.
	// Messages are only borrowed: do not keep pointers to them after the callback returns.
	class ICommand {
		public:
			virtual ~ICommand() = default;
			// initial: the message given to create(), or null.
			virtual int onStart       (CCWorker::Context& ctx, const CCMessage::IMessage* initial) = 0;
			virtual int onMessage     (CCWorker::Context& ctx, const CCMessage::IMessage& msg) = 0;
			// timerId: from ctx.startTimer(). Cancel is exact: after cancelTimer returns, onTimeout
			// for that id does not run. A timer belonging to another command cannot be cancelled.
			virtual int onTimeout     (CCWorker::Context& ctx, uint64_t timerId) = 0;
			// tid: from ctx.sendRequest(). Exactly one of onMessage (the reply) or this runs.
			// Default stops the command.
			virtual int onReplyTimeout(CCWorker::Context& ctx, uint64_t tid) { (void)ctx; (void)tid; return CMD_STOP; }
			// jobId: from ctx.runBlocking(). Exactly one of onJobResult / onJobTimeout runs.
			// result: what fn returned (may be null), or a JobError if fn threw. The command owns it.
			// Both default to stopping the command.
			virtual int onJobResult (CCWorker::Context& ctx, uint64_t jobId, std::unique_ptr<CCWorker::JobResult> result) {
				(void)ctx; (void)jobId; (void)result; return CMD_STOP;
			}
			virtual int onJobTimeout(CCWorker::Context& ctx, uint64_t jobId) { (void)ctx; (void)jobId; return CMD_STOP; }
			// Called once on the worker thread during WorkerManagement::Shutdown(), before the command
			// is destroyed; no other callback follows. It may send (sendRequest, sendNotify) and reply;
			// sendRequest sends without waiting: no reply and no onReplyTimeout will come. startTimer / runBlocking
			// return 0 and create() returns an invalid ref here. An exception is logged and ignored.
			// Default does nothing.
			virtual void onShutdown(CCWorker::Context& ctx) { (void)ctx; }
	};
}

#endif
