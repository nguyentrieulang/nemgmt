#ifndef GPIO_RELOAD_RESPONDER_COMMAND_H_CCPLATFORM
#define GPIO_RELOAD_RESPONDER_COMMAND_H_CCPLATFORM
#include "DeviceResponderBase.h"
#include "../message/DeviceMsgIds.h"

namespace CCCommand {
	// Server side of GPIO_RELOAD (0x1105), step 2: no VALUE, the hardware message is TAG + CR LF.
	// Own class so step 3a can attach GPIO_RELOAD specific hardware handling here.
	class GpioReloadResponderCommand final : public DeviceResponderBase {
		public:
			static constexpr uint16_t kRequestId   = MSG_GPIO_RELOAD_ID;
			static constexpr bool     kReadCommand = false;
			GpioReloadResponderCommand();   // DeviceResponderBase(kRequestId, kReadCommand)
		protected:
			// No VALUE: writes nothing, returns 0 (the request is a DeviceEmptyRequest; no cast needed).
			int encodeValue(const CCMessage::DeviceRequest&, uint8_t*, size_t) const override { return 0; }
	};
}
#endif
