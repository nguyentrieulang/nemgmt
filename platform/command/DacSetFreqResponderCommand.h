#ifndef DAC_SET_FREQ_RESPONDER_COMMAND_H_CCPLATFORM
#define DAC_SET_FREQ_RESPONDER_COMMAND_H_CCPLATFORM
#include "DeviceResponderBase.h"
#include "../message/DeviceMsgIds.h"
#include "../message/DacSetFreqRequest.h"

namespace CCCommand {
	// Server side of DAC_SET_FREQ (0x110E), step 2: packs the request into the hardware VALUE, prints the
	// hardware message and replies STATUS (DeviceResponderBase). Nothing is sent to the hardware yet (step 3a).
	class DacSetFreqResponderCommand final : public DeviceResponderBase {
		public:
			static constexpr uint16_t kRequestId   = MSG_DAC_SET_FREQ_ID;
			static constexpr bool     kReadCommand = false;
			static constexpr size_t   kValueLen    = 4;   // freqMHz(4)
			DacSetFreqResponderCommand();   // DeviceResponderBase(kRequestId, kReadCommand)
			// Hardware VALUE: freqMHz big-endian.
			// Pure. Returns kValueLen, or 0 if !req.isValid(), out == nullptr or cap < kValueLen (nothing written).
			static size_t encodeBody(const CCMessage::DacSetFreqRequest& req, uint8_t* out, size_t cap);
		protected:
			int encodeValue(const CCMessage::DeviceRequest& req, uint8_t* out, size_t cap) const override;
			std::string describeRequest(const CCMessage::DeviceRequest& req) const override;
	};
}
#endif
