#include "SetGpioResponderCommand.h"
#include <stdio.h>
#include "../message/DeviceMsgCodec.h"

namespace CCCommand {
	using namespace CCMessage;

	SetGpioResponderCommand::SetGpioResponderCommand() : DeviceResponderBase(kRequestId, kReadCommand) {}

	size_t SetGpioResponderCommand::encodeBody(const SetGpioRequest& req, uint8_t* out, size_t cap) {
		if (!req.isValid() || out == nullptr || cap < kValueLen) return 0;
		const GpioTiming& t = req.timing();
		// The one real bit packing: p_on 31, t_on 30..16, p_off 15, t_off 14..0.
		// isValid() was checked above, so no field spills into a neighbour.
		const uint32_t word = (static_cast<uint32_t>(t.pOn) << 31) | (static_cast<uint32_t>(t.tOn) << 16)
		                    | (static_cast<uint32_t>(t.pOff) << 15) | t.tOff;
		out[0] = req.index();
		putU32(out + 1, word);
		return kValueLen;
	}

	// Adapter for DeviceResponderBase: one cast, to this command's own request class only.
	int SetGpioResponderCommand::encodeValue(const DeviceRequest& req, uint8_t* out, size_t cap) const {
		const auto* r = dynamic_cast<const SetGpioRequest*>(&req);
		if (r == nullptr) return -1;
		const size_t n = encodeBody(*r, out, cap);
		return n == 0 ? -1 : static_cast<int>(n);
	}

	// Decoded fields for the server print (fixed format, bounded buffer).
	std::string SetGpioResponderCommand::describeRequest(const DeviceRequest& req) const {
		const auto* p = dynamic_cast<const SetGpioRequest*>(&req);
		if (p == nullptr) return std::string();
		const SetGpioRequest& r = *p;
		char buf[96];
		snprintf(buf, sizeof buf, "index=%u pOn=%u tOn=0x%04X pOff=%u tOff=0x%04X",
		         (unsigned)r.index(), (unsigned)r.timing().pOn, (unsigned)r.timing().tOn, (unsigned)r.timing().pOff, (unsigned)r.timing().tOff);
		return std::string(buf);
	}
}
