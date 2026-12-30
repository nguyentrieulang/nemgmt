#ifndef MANUAL_TEST_GPIO_RESPONDER_COMMAND_H_CCPLATFORM
#define MANUAL_TEST_GPIO_RESPONDER_COMMAND_H_CCPLATFORM
#include "DeviceResponderBase.h"
#include "../message/DeviceMsgIds.h"
#include "../message/ManualTestGpioRequest.h"

namespace CCCommand {
	// Server side of MANUAL_TEST_GPIO (0x1106), step 2: packs the request into the hardware VALUE, prints the
	// hardware message and replies STATUS (DeviceResponderBase). Nothing is sent to the hardware yet (step 3a).
	class ManualTestGpioResponderCommand final : public DeviceResponderBase {
		public:
			static constexpr uint16_t kRequestId   = MSG_MANUAL_TEST_GPIO_ID;
			static constexpr bool     kReadCommand = false;
			static constexpr size_t   kValueLen    = 1;   // flag(1)
			ManualTestGpioResponderCommand();   // DeviceResponderBase(kRequestId, kReadCommand)
			// Hardware VALUE: the flag byte.
			// Pure. Returns kValueLen, or 0 if !req.isValid(), out == nullptr or cap < kValueLen (nothing written).
			static size_t encodeBody(const CCMessage::ManualTestGpioRequest& req, uint8_t* out, size_t cap);
		protected:
			int encodeValue(const CCMessage::DeviceRequest& req, uint8_t* out, size_t cap) const override;
			std::string describeRequest(const CCMessage::DeviceRequest& req) const override;
	};
}
#endif
