#include "DeviceRequest.h"

namespace CCMessage {
	DeviceRequest::DeviceRequest(uint16_t msgId, uint16_t valueLen)
		: mExpectedId(msgId), mValueLen(valueLen) {
		setMsgID(msgId);
	}

	int DeviceRequest::decode(uint8_t buf[], uint16_t len) {
		if (len < kMsgHeaderSize) return -1;
		if (IIPBaseMessage::decode(buf, len) < 0) return -1;
		if (getMsgID() != mExpectedId) return -1;
		if (getMsgLen() != mValueLen || len != static_cast<uint32_t>(kMsgHeaderSize) + mValueLen) return -1;
		readValue(buf + kMsgHeaderSize);
		return kMsgHeaderSize + mValueLen;
	}

	int DeviceRequest::encode(uint8_t buf[], uint16_t len) const {
		const int total = kMsgHeaderSize + mValueLen;
		if (len < total) return -1;
		if (IIPBaseMessage::encode(buf, len) < 0) return -1;
		writeValue(buf + kMsgHeaderSize);
		return total;
	}
}
