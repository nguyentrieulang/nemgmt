#include "Adl4355SetResponderCommand.h"
#include <stdio.h>
#include "../message/DeviceMsgCodec.h"

namespace CCCommand {
	using namespace CCMessage;

	Adl4355SetResponderCommand::Adl4355SetResponderCommand() : DeviceResponderBase(kRequestId, kReadCommand) {}

	size_t Adl4355SetResponderCommand::encodeBody(const Adl4355SetRequest& req, uint8_t* out, size_t cap) {
		if (!req.isValid() || out == nullptr || cap < kValueLen) return 0;
		out[0] = req.channel();
		out[1] = static_cast<uint8_t>(req.gainDb());   // two's complement; the device clamps
		out[2] = req.fastAttack();
		return kValueLen;
	}

	// Adapter for DeviceResponderBase: one cast, to this command's own request class only.
	int Adl4355SetResponderCommand::encodeValue(const DeviceRequest& req, uint8_t* out, size_t cap) const {
		const auto* r = dynamic_cast<const Adl4355SetRequest*>(&req);
		if (r == nullptr) return -1;
		const size_t n = encodeBody(*r, out, cap);
		return n == 0 ? -1 : static_cast<int>(n);
	}

	// Decoded fields for the server print (fixed format, bounded buffer).
	std::string Adl4355SetResponderCommand::describeRequest(const DeviceRequest& req) const {
		const auto* p = dynamic_cast<const Adl4355SetRequest*>(&req);
		if (p == nullptr) return std::string();
		const Adl4355SetRequest& r = *p;
		char buf[96];
		snprintf(buf, sizeof buf, "channel=%u gainDb=%d fastAttack=%u",
		         (unsigned)r.channel(), (int)r.gainDb(), (unsigned)r.fastAttack());
		return std::string(buf);
	}
}
