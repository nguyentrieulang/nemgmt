#include "GetDeviceInfoRequest.h"

#include "DeviceMsgCodec.h"

namespace CCMessage {
	GetDeviceInfoRequest::GetDeviceInfoRequest() {
		setMsgID(MSG_GET_DEVICE_INFO_ID);
	}

	int GetDeviceInfoRequest::decode(uint8_t buf[], uint16_t len) {
		setTID(0);
		setMsgLen(0);
		setSeq(0);
		setMsgID(MSG_GET_DEVICE_INFO_ID);
		// Check the length first: the bytes come from the network.
		if (buf == nullptr || len != kMsgHeaderSize || wireValueLength(buf) != 0 || getU16(buf) != MSG_GET_DEVICE_INFO_ID) return -1;
		IIPBaseMessage::decode(buf, len);
		return len;
	}
}
