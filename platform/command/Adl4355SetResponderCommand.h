#ifndef ADL4355_SET_RESPONDER_COMMAND_H_CCPLATFORM
#define ADL4355_SET_RESPONDER_COMMAND_H_CCPLATFORM
#include "DeviceResponderBase.h"
#include "../message/DeviceMsgIds.h"
#include "../message/Adl4355SetRequest.h"

namespace CCCommand {
	// Server side of ADL4355_SET (0x1111), step 2: packs the request into the hardware VALUE, prints the
	// hardware message and replies STATUS (DeviceResponderBase). Nothing is sent to the hardware yet (step 3a).
	class Adl4355SetResponderCommand final : public DeviceResponderBase {
		public:
			static constexpr uint16_t kRequestId   = MSG_ADL4355_SET_ID;
			static constexpr bool     kReadCommand = false;
			static constexpr size_t   kValueLen    = 3;   // channel(1) + gainDb(1) + fastAttack(1)
			Adl4355SetResponderCommand();   // DeviceResponderBase(kRequestId, kReadCommand)
			// Hardware VALUE: channel, gainDb (two's complement, not clamped here), fastAttack.
			// Pure. Returns kValueLen, or 0 if !req.isValid(), out == nullptr or cap < kValueLen (nothing written).
			static size_t encodeBody(const CCMessage::Adl4355SetRequest& req, uint8_t* out, size_t cap);
		protected:
			int encodeValue(const CCMessage::DeviceRequest& req, uint8_t* out, size_t cap) const override;
			std::string describeRequest(const CCMessage::DeviceRequest& req) const override;
	};
}
#endif
