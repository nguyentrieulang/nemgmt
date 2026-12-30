#ifndef CLEAR_GPIO_RESPONDER_COMMAND_H_CCPLATFORM
#define CLEAR_GPIO_RESPONDER_COMMAND_H_CCPLATFORM
#include "DeviceResponderBase.h"
#include "../message/DeviceMsgIds.h"

namespace CCCommand {
	// Server side of CLEAR_GPIO (0x1104), step 2: no VALUE, the hardware message is TAG + CR LF.
	// Own class so step 3a can attach CLEAR_GPIO specific hardware handling here.
	class ClearGpioResponderCommand final : public DeviceResponderBase {
		public:
			static constexpr uint16_t kRequestId   = MSG_CLEAR_GPIO_ID;
			static constexpr bool     kReadCommand = false;
			ClearGpioResponderCommand();   // DeviceResponderBase(kRequestId, kReadCommand)
		protected:
			// No VALUE: writes nothing, returns 0 (the request is a DeviceEmptyRequest; no cast needed).
			int encodeValue(const CCMessage::DeviceRequest&, uint8_t*, size_t) const override { return 0; }
	};
}
#endif
