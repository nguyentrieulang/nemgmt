#include "DacSetFreqResponderCommand.h"
#include <stdio.h>
#include "../message/DeviceMsgCodec.h"

namespace CCCommand {
	using namespace CCMessage;

	DacSetFreqResponderCommand::DacSetFreqResponderCommand() : DeviceResponderBase(kRequestId, kReadCommand) {}

	size_t DacSetFreqResponderCommand::encodeBody(const DacSetFreqRequest& req, uint8_t* out, size_t cap) {
		if (!req.isValid() || out == nullptr || cap < kValueLen) return 0;
		putU32(out, req.freqMHz());
		return kValueLen;
	}

	// Adapter for DeviceResponderBase: one cast, to this command's own request class only.
	int DacSetFreqResponderCommand::encodeValue(const DeviceRequest& req, uint8_t* out, size_t cap) const {
		const auto* r = dynamic_cast<const DacSetFreqRequest*>(&req);
		if (r == nullptr) return -1;
		const size_t n = encodeBody(*r, out, cap);
		return n == 0 ? -1 : static_cast<int>(n);
	}

	// Decoded fields for the server print (fixed format, bounded buffer).
	std::string DacSetFreqResponderCommand::describeRequest(const DeviceRequest& req) const {
		const auto* p = dynamic_cast<const DacSetFreqRequest*>(&req);
		if (p == nullptr) return std::string();
		const DacSetFreqRequest& r = *p;
		char buf[96];
		snprintf(buf, sizeof buf, "freqMHz=%u",
		         (unsigned)r.freqMHz());
		return std::string(buf);
	}
}
