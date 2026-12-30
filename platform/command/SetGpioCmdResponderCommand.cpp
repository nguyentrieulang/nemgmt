#include "SetGpioCmdResponderCommand.h"
#include <stdio.h>
#include "../message/DeviceMsgCodec.h"

namespace CCCommand {
	using namespace CCMessage;

	SetGpioCmdResponderCommand::SetGpioCmdResponderCommand() : DeviceResponderBase(kRequestId, kReadCommand) {}

	size_t SetGpioCmdResponderCommand::encodeBody(const SetGpioCmdRequest& req, uint8_t* out, size_t cap) {
		if (!req.isValid() || out == nullptr || cap < kValueLen) return 0;
		out[0] = req.regIndex();
		putU32(out + 1, req.value());
		return kValueLen;
	}

	// Adapter for DeviceResponderBase: one cast, to this command's own request class only.
	int SetGpioCmdResponderCommand::encodeValue(const DeviceRequest& req, uint8_t* out, size_t cap) const {
		const auto* r = dynamic_cast<const SetGpioCmdRequest*>(&req);
		if (r == nullptr) return -1;
		const size_t n = encodeBody(*r, out, cap);
		return n == 0 ? -1 : static_cast<int>(n);
	}

	// Decoded fields for the server print (fixed format, bounded buffer).
	std::string SetGpioCmdResponderCommand::describeRequest(const DeviceRequest& req) const {
		const auto* p = dynamic_cast<const SetGpioCmdRequest*>(&req);
		if (p == nullptr) return std::string();
		const SetGpioCmdRequest& r = *p;
		char buf[96];
		snprintf(buf, sizeof buf, "regIndex=%u value=0x%08X",
		         (unsigned)r.regIndex(), (unsigned)r.value());
		return std::string(buf);
	}
}
