#ifndef READ_RDAC_RESPONDER_COMMAND_H_CCPLATFORM
#define READ_RDAC_RESPONDER_COMMAND_H_CCPLATFORM
#include "DeviceResponderBase.h"
#include "../message/DeviceMsgIds.h"

namespace CCCommand {
	// Server side of READ_AD5270_RDAC (0x110C), step 2: no VALUE, the hardware message is TAG + CR LF.
	// Own class so step 3a can attach READ_AD5270_RDAC specific hardware handling here.
	class ReadRdacResponderCommand final : public DeviceResponderBase {
		public:
			static constexpr uint16_t kRequestId   = MSG_READ_RDAC_ID;
			static constexpr bool     kReadCommand = true;
			ReadRdacResponderCommand();   // DeviceResponderBase(kRequestId, kReadCommand)
		protected:
			// No VALUE: writes nothing, returns 0 (the request is a DeviceEmptyRequest; no cast needed).
			int encodeValue(const CCMessage::DeviceRequest&, uint8_t*, size_t) const override { return 0; }
	};
}
#endif
