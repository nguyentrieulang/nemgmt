#include "SampleCommand.h"
#include "../log/ILog.h"
#include "../worker/Context.h"
namespace CCCommand {
	SampleCommand::SampleCommand () {
		LogPrint(DEBUG_LOG,"%s","Create Sample command");
	}
	SampleCommand::~SampleCommand () {
		LogPrint(DEBUG_LOG,"%s","~SampleCommand") ;
	}
	int SampleCommand::onStart (CCWorker::Context& ctx, const CCMessage::IMessage*) {
		LogPrint(DEBUG_LOG,"%s","onStart") ;
		mTimer = ctx.startTimer(5000) ;
		return CMD_CONTINUE ;
	}
	int SampleCommand::onMessage (CCWorker::Context& ctx, const CCMessage::IMessage&) {
		LogPrint(DEBUG_LOG,"%s","onMessage") ;
		ctx.cancelTimer(mTimer) ;   // stopping: the pending timer is no longer needed
		return CMD_STOP ;
	}
	int SampleCommand::onTimeout (CCWorker::Context&, uint64_t timerId) {
		LogPrint(DEBUG_LOG,"%s, timerId: %llu","onTimeout", (unsigned long long)timerId) ;
		return CMD_STOP ;
	}
}
