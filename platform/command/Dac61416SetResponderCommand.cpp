#include "Dac61416SetResponderCommand.h"
#include <stdio.h>
#include "../message/DeviceMsgCodec.h"

namespace CCCommand {
	using namespace CCMessage;

	Dac61416SetResponderCommand::Dac61416SetResponderCommand() : DeviceResponderBase(kRequestId, kReadCommand) {}

	size_t Dac61416SetResponderCommand::encodeBody(const Dac61416SetRequest& req, uint8_t* out, size_t cap) {
		if (!req.isValid() || out == nullptr || cap < kValueLen) return 0;
		out[0] = req.device();
		out[1] = req.channel();
		out[2] = req.range();
		putU16(out + 3, req.code());
		return kValueLen;
	}

	// Adapter for DeviceResponderBase: one cast, to this command's own request class only.
	int Dac61416SetResponderCommand::encodeValue(const DeviceRequest& req, uint8_t* out, size_t cap) const {
		const auto* r = dynamic_cast<const Dac61416SetRequest*>(&req);
		if (r == nullptr) return -1;
		const size_t n = encodeBody(*r, out, cap);
		return n == 0 ? -1 : static_cast<int>(n);
	}

	// Decoded fields for the server print (fixed format, bounded buffer).
	std::string Dac61416SetResponderCommand::describeRequest(const DeviceRequest& req) const {
		const auto* p = dynamic_cast<const Dac61416SetRequest*>(&req);
		if (p == nullptr) return std::string();
		const Dac61416SetRequest& r = *p;
		char buf[96];
		snprintf(buf, sizeof buf, "device=%u channel=%u range=%u code=%u",
		         (unsigned)r.device(), (unsigned)r.channel(), (unsigned)r.range(), (unsigned)r.code());
		return std::string(buf);
	}
}
