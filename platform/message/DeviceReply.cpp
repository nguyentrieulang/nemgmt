#include "DeviceReply.h"

namespace CCMessage {
	DeviceReply::DeviceReply(uint16_t msgId, uint16_t dataLen)
		: mExpectedId(msgId), mDataLen(dataLen) {
		setMsgID(msgId);
	}

	int DeviceReply::decode(uint8_t buf[], uint16_t len) {
		clearData();
		mStatus = kFail;	// any failed decode below leaves ok() false and no data
		if (len < kMsgHeaderSize + 1) return -1;
		if (IIPBaseMessage::decode(buf, len) < 0) return -1;
		if (getMsgID() != mExpectedId) return -1;
		const uint16_t length = getMsgLen();
		if (length < 1 || len != static_cast<uint32_t>(kMsgHeaderSize) + length) return -1;
		const uint8_t st = buf[kMsgHeaderSize];
		if (!isKnownStatus(st)) return -1;
		if (st != kOk) {
			if (length != 1) return -1;
			mStatus = st;
			return len;
		}
		const uint16_t avail = static_cast<uint16_t>(length - 1);
		if (mDataLen != kVariableData && avail != mDataLen) return -1;
		if (!readData(buf + kMsgHeaderSize + 1, avail)) {
			clearData();
			return -1;
		}
		mStatus = st;
		return len;
	}

	int DeviceReply::encode(uint8_t buf[], uint16_t len) const {
		const int total = kMsgHeaderSize + 1 + (ok() ? dataSize() : 0);
		if (len < total) return -1;
		if (IIPBaseMessage::encode(buf, len) < 0) return -1;
		buf[kMsgHeaderSize] = mStatus;
		if (ok()) writeData(buf + kMsgHeaderSize + 1);
		return total;
	}
}
