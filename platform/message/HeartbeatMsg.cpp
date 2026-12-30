#include "HeartbeatMsg.h"
#include "DeviceMsgCodec.h"

namespace CCMessage {
	namespace {
		constexpr uint16_t kPeerIdSize = 4;
		constexpr uint16_t kHeartbeatSize = kMsgHeaderSize + kPeerIdSize;
	}

	HeartbeatMsg::HeartbeatMsg(uint16_t id, uint32_t peerId) : mPeerId(peerId) {
		setMsgID(id);
		setMsgLen(kPeerIdSize);
		setTID(0);
	}

	int HeartbeatMsg::decode(uint8_t buf[], uint16_t len) {
		mPeerId = 0;
		// Check the raw bytes first: they come from the network.
		if (buf == nullptr || len != kHeartbeatSize) return -1;
		if (wireValueLength(buf) != kPeerIdSize || getU16(buf) != getMsgID()) return -1;
		const uint32_t id = getU32(buf + kMsgHeaderSize);
		if (id == 0) return -1;
		IIPBaseMessage::decode(buf, len);
		mPeerId = id;
		return len;
	}

	int HeartbeatMsg::encode(uint8_t buf[], uint16_t len) const {
		if (buf == nullptr || len < kHeartbeatSize || mPeerId == 0) return -1;
		IIPBaseMessage::encode(buf, len);
		putU32(buf + kMsgHeaderSize, mPeerId);
		return kHeartbeatSize;
	}
}
