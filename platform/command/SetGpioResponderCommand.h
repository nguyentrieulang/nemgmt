#ifndef SET_GPIO_RESPONDER_COMMAND_H_CCPLATFORM
#define SET_GPIO_RESPONDER_COMMAND_H_CCPLATFORM
#include "DeviceResponderBase.h"
#include "../message/DeviceMsgIds.h"
#include "../message/SetGpioRequest.h"

namespace CCCommand {
	// Server side of SET_GPIO (0x1101), step 2: packs the request into the hardware VALUE, prints the
	// hardware message and replies STATUS (DeviceResponderBase). Nothing is sent to the hardware yet (step 3a).
	class SetGpioResponderCommand final : public DeviceResponderBase {
		public:
			static constexpr uint16_t kRequestId   = MSG_SET_GPIO_ID;
			static constexpr bool     kReadCommand = false;
			static constexpr size_t   kValueLen    = 5;   // index(1) + timing word(4)
			SetGpioResponderCommand();   // DeviceResponderBase(kRequestId, kReadCommand)
			// Hardware VALUE: index, then word = pOn << 31 | tOn << 16 | pOff << 15 | tOff, big-endian.
			// Pure. Returns kValueLen, or 0 if !req.isValid(), out == nullptr or cap < kValueLen (nothing written).
			static size_t encodeBody(const CCMessage::SetGpioRequest& req, uint8_t* out, size_t cap);
		protected:
			int encodeValue(const CCMessage::DeviceRequest& req, uint8_t* out, size_t cap) const override;
			std::string describeRequest(const CCMessage::DeviceRequest& req) const override;
	};
}
#endif
