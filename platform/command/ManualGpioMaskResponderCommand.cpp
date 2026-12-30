#include "ManualGpioMaskResponderCommand.h"
#include <stdio.h>
#include "../message/DeviceMsgCodec.h"

namespace CCCommand {
	using namespace CCMessage;

	ManualGpioMaskResponderCommand::ManualGpioMaskResponderCommand() : DeviceResponderBase(kRequestId, kReadCommand) {}

	size_t ManualGpioMaskResponderCommand::encodeBody(const ManualGpioMaskRequest& req, uint8_t* out, size_t cap) {
		if (!req.isValid() || out == nullptr || cap < kValueLen) return 0;
		putU32(out, req.mask18());
		putU32(out + 4, req.mask1C());
		putU32(out + 8, req.mask20());
		return kValueLen;
	}

	// Adapter for DeviceResponderBase: one cast, to this command's own request class only.
	int ManualGpioMaskResponderCommand::encodeValue(const DeviceRequest& req, uint8_t* out, size_t cap) const {
		const auto* r = dynamic_cast<const ManualGpioMaskRequest*>(&req);
		if (r == nullptr) return -1;
		const size_t n = encodeBody(*r, out, cap);
		return n == 0 ? -1 : static_cast<int>(n);
	}

	// Decoded fields for the server print (fixed format, bounded buffer).
	std::string ManualGpioMaskResponderCommand::describeRequest(const DeviceRequest& req) const {
		const auto* p = dynamic_cast<const ManualGpioMaskRequest*>(&req);
		if (p == nullptr) return std::string();
		const ManualGpioMaskRequest& r = *p;
		char buf[96];
		snprintf(buf, sizeof buf, "mask18=0x%08X mask1C=0x%08X mask20=0x%08X",
		         (unsigned)r.mask18(), (unsigned)r.mask1C(), (unsigned)r.mask20());
		return std::string(buf);
	}
}
