#ifndef DAC61416_SET_RESPONDER_COMMAND_H_CCPLATFORM
#define DAC61416_SET_RESPONDER_COMMAND_H_CCPLATFORM
#include "DeviceResponderBase.h"
#include "../message/DeviceMsgIds.h"
#include "../message/Dac61416SetRequest.h"

namespace CCCommand {
	// Server side of DAC61416_SET (0x110F), step 2: packs the request into the hardware VALUE, prints the
	// hardware message and replies STATUS (DeviceResponderBase). Nothing is sent to the hardware yet (step 3a).
	class Dac61416SetResponderCommand final : public DeviceResponderBase {
		public:
			static constexpr uint16_t kRequestId   = MSG_DAC61416_SET_ID;
			static constexpr bool     kReadCommand = false;
			static constexpr size_t   kValueLen    = 5;   // device(1) + channel(1) + range(1) + code(2)
			Dac61416SetResponderCommand();   // DeviceResponderBase(kRequestId, kReadCommand)
			// Hardware VALUE: device, channel, range, code big-endian.
			// Pure. Returns kValueLen, or 0 if !req.isValid(), out == nullptr or cap < kValueLen (nothing written).
			static size_t encodeBody(const CCMessage::Dac61416SetRequest& req, uint8_t* out, size_t cap);
		protected:
			int encodeValue(const CCMessage::DeviceRequest& req, uint8_t* out, size_t cap) const override;
			std::string describeRequest(const CCMessage::DeviceRequest& req) const override;
	};
}
#endif
