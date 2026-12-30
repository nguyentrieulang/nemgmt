#ifndef READ_FLASH_ID_RESPONDER_COMMAND_H_CCPLATFORM
#define READ_FLASH_ID_RESPONDER_COMMAND_H_CCPLATFORM
#include "DeviceResponderBase.h"
#include "../message/DeviceMsgIds.h"

namespace CCCommand {
	// Server side of READ_S25FL064L_ID (0x110B), step 2: no VALUE, the hardware message is TAG + CR LF.
	// Own class so step 3a can attach READ_S25FL064L_ID specific hardware handling here.
	class ReadFlashIdResponderCommand final : public DeviceResponderBase {
		public:
			static constexpr uint16_t kRequestId   = MSG_READ_FLASH_ID;
			static constexpr bool     kReadCommand = true;
			ReadFlashIdResponderCommand();   // DeviceResponderBase(kRequestId, kReadCommand)
		protected:
			// No VALUE: writes nothing, returns 0 (the request is a DeviceEmptyRequest; no cast needed).
			int encodeValue(const CCMessage::DeviceRequest&, uint8_t*, size_t) const override { return 0; }
	};
}
#endif
