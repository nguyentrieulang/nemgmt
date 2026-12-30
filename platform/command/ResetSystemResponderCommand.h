#ifndef RESET_SYSTEM_RESPONDER_COMMAND_H_CCPLATFORM
#define RESET_SYSTEM_RESPONDER_COMMAND_H_CCPLATFORM
#include "DeviceResponderBase.h"
#include "../message/DeviceMsgIds.h"

namespace CCCommand {
	// Server side of RESET_SYSTEM (0x1109), step 2: no VALUE, the hardware message is TAG + CR LF.
	// Own class so step 3a can attach RESET_SYSTEM specific hardware handling here.
	class ResetSystemResponderCommand final : public DeviceResponderBase {
		public:
			static constexpr uint16_t kRequestId   = MSG_RESET_SYSTEM_ID;
			static constexpr bool     kReadCommand = false;
			ResetSystemResponderCommand();   // DeviceResponderBase(kRequestId, kReadCommand)
		protected:
			// No VALUE: writes nothing, returns 0 (the request is a DeviceEmptyRequest; no cast needed).
			int encodeValue(const CCMessage::DeviceRequest&, uint8_t*, size_t) const override { return 0; }
	};
}
#endif
