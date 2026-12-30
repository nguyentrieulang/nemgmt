#ifndef SET_GPIO_CMD_RESPONDER_COMMAND_H_CCPLATFORM
#define SET_GPIO_CMD_RESPONDER_COMMAND_H_CCPLATFORM
#include "DeviceResponderBase.h"
#include "../message/DeviceMsgIds.h"
#include "../message/SetGpioCmdRequest.h"

namespace CCCommand {
	// Server side of SET_GPIO_CMD (0x110A), step 2: packs the request into the hardware VALUE, prints the
	// hardware message and replies STATUS (DeviceResponderBase). Nothing is sent to the hardware yet (step 3a).
	class SetGpioCmdResponderCommand final : public DeviceResponderBase {
		public:
			static constexpr uint16_t kRequestId   = MSG_SET_GPIO_CMD_ID;
			static constexpr bool     kReadCommand = false;
			static constexpr size_t   kValueLen    = 5;   // regIndex(1) + value(4)
			SetGpioCmdResponderCommand();   // DeviceResponderBase(kRequestId, kReadCommand)
			// Hardware VALUE: regIndex, then value big-endian.
			// Pure. Returns kValueLen, or 0 if !req.isValid(), out == nullptr or cap < kValueLen (nothing written).
			static size_t encodeBody(const CCMessage::SetGpioCmdRequest& req, uint8_t* out, size_t cap);
		protected:
			int encodeValue(const CCMessage::DeviceRequest& req, uint8_t* out, size_t cap) const override;
			std::string describeRequest(const CCMessage::DeviceRequest& req) const override;
	};
}
#endif
