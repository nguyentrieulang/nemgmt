#include "ManualTestGpioResponderCommand.h"
#include <stdio.h>
#include "../message/DeviceMsgCodec.h"

namespace CCCommand {
	using namespace CCMessage;

	ManualTestGpioResponderCommand::ManualTestGpioResponderCommand() : DeviceResponderBase(kRequestId, kReadCommand) {}

	size_t ManualTestGpioResponderCommand::encodeBody(const ManualTestGpioRequest& req, uint8_t* out, size_t cap) {
		if (!req.isValid() || out == nullptr || cap < kValueLen) return 0;
		out[0] = req.flag();
		return kValueLen;
	}

	// Adapter for DeviceResponderBase: one cast, to this command's own request class only.
	int ManualTestGpioResponderCommand::encodeValue(const DeviceRequest& req, uint8_t* out, size_t cap) const {
		const auto* r = dynamic_cast<const ManualTestGpioRequest*>(&req);
		if (r == nullptr) return -1;
		const size_t n = encodeBody(*r, out, cap);
		return n == 0 ? -1 : static_cast<int>(n);
	}

	// Decoded fields for the server print (fixed format, bounded buffer).
	std::string ManualTestGpioResponderCommand::describeRequest(const DeviceRequest& req) const {
		const auto* p = dynamic_cast<const ManualTestGpioRequest*>(&req);
		if (p == nullptr) return std::string();
		const ManualTestGpioRequest& r = *p;
		char buf[96];
		snprintf(buf, sizeof buf, "flag=%u",
		         (unsigned)r.flag());
		return std::string(buf);
	}
}
