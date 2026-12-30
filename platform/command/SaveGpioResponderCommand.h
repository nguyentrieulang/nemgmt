#ifndef SAVE_GPIO_RESPONDER_COMMAND_H_CCPLATFORM
#define SAVE_GPIO_RESPONDER_COMMAND_H_CCPLATFORM
#include "DeviceResponderBase.h"
#include "../message/DeviceMsgIds.h"

namespace CCCommand {
	// Server side of SAVE_GPIO (0x1102), step 2: no VALUE, the hardware message is TAG + CR LF.
	// Own class so step 3a can attach SAVE_GPIO specific hardware handling here.
	class SaveGpioResponderCommand final : public DeviceResponderBase {
		public:
			static constexpr uint16_t kRequestId   = MSG_SAVE_GPIO_ID;
			static constexpr bool     kReadCommand = false;
			SaveGpioResponderCommand();   // DeviceResponderBase(kRequestId, kReadCommand)
		protected:
			// No VALUE: writes nothing, returns 0 (the request is a DeviceEmptyRequest; no cast needed).
			int encodeValue(const CCMessage::DeviceRequest&, uint8_t*, size_t) const override { return 0; }
	};
}
#endif
