#ifndef MANUAL_GPIO_MASK_RESPONDER_COMMAND_H_CCPLATFORM
#define MANUAL_GPIO_MASK_RESPONDER_COMMAND_H_CCPLATFORM
#include "DeviceResponderBase.h"
#include "../message/DeviceMsgIds.h"
#include "../message/ManualGpioMaskRequest.h"

namespace CCCommand {
	// Server side of MANUAL_GPIO_MASK (0x1107), step 2: packs the request into the hardware VALUE, prints the
	// hardware message and replies STATUS (DeviceResponderBase). Nothing is sent to the hardware yet (step 3a).
	class ManualGpioMaskResponderCommand final : public DeviceResponderBase {
		public:
			static constexpr uint16_t kRequestId   = MSG_MANUAL_GPIO_MASK_ID;
			static constexpr bool     kReadCommand = false;
			static constexpr size_t   kValueLen    = 12;   // mask18(4) + mask1C(4) + mask20(4)
			ManualGpioMaskResponderCommand();   // DeviceResponderBase(kRequestId, kReadCommand)
			// Hardware VALUE: three 32-bit masks, big-endian.
			// Pure. Returns kValueLen, or 0 if !req.isValid(), out == nullptr or cap < kValueLen (nothing written).
			static size_t encodeBody(const CCMessage::ManualGpioMaskRequest& req, uint8_t* out, size_t cap);
		protected:
			int encodeValue(const CCMessage::DeviceRequest& req, uint8_t* out, size_t cap) const override;
			std::string describeRequest(const CCMessage::DeviceRequest& req) const override;
	};
}
#endif
