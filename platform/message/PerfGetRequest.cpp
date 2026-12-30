#include "PerfGetRequest.h"

#include "DeviceMsgCodec.h"

namespace CCMessage {
	PerfGetRequest::PerfGetRequest() {
		setMsgID(MSG_PERF_GET_ID);
	}

	int PerfGetRequest::decode(uint8_t buf[], uint16_t len) {
		setTID(0);
		setMsgLen(0);
		setSeq(0);
		setMsgID(MSG_PERF_GET_ID);
		if (len != kMsgHeaderSize || wireValueLength(buf) != 0 || getU16(buf) != MSG_PERF_GET_ID) return -1;
		IIPBaseMessage::decode(buf, len);
		return len;
	}

	int PerfGetRequest::encode(uint8_t buf[], uint16_t len) const {
		return IIPBaseMessage::encode(buf, len);
	}
}
