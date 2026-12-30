#ifndef GET_DEVICE_INFO_RESPONDER_COMMAND_H_CCPLATFORM
#define GET_DEVICE_INFO_RESPONDER_COMMAND_H_CCPLATFORM
#include <stdint.h>
#include "ICommand.h"

namespace CCCommand {
	// Server side of getdeviceinfo: answers any sender with what LocalPeerMgmt says and ends.
	// No reply while LocalPeerMgmt is not loaded (the router cannot remove the handler).
	// Register with MessageRouter::registerCommand<GetDeviceInfoResponderCommand>(MSG_GET_DEVICE_INFO_ID).
	class GetDeviceInfoResponderCommand : public ICommand {
		public:
			int onStart  (CCWorker::Context& ctx, const CCMessage::IMessage* initial) override;   // CMD_STOP
			int onMessage(CCWorker::Context& ctx, const CCMessage::IMessage& msg) override;
			int onTimeout(CCWorker::Context& ctx, uint64_t timerId) override;
	};
}

#endif
