#include "PerfGetReply.h"

#include "DeviceMsgCodec.h"

namespace CCMessage {
	PerfGetReply::PerfGetReply() {
		setMsgID(MSG_PERF_GET_REPLY_ID);
	}

	void PerfGetReply::setSample(uint32_t seq, uint32_t ageMs, uint32_t intervalMs) {
		mSeqNo = seq;
		mAgeMs = ageMs;
		mIntervalMs = intervalMs;
	}

	bool PerfGetReply::add(uint16_t id, uint64_t value) {
		if (mEntries.size() >= kPerfReplyMaxEntries) return false;
		for (const PerfEntry& e : mEntries) {
			if (e.id == id) return false;
		}
		mEntries.push_back(PerfEntry{ id, value });
		return true;
	}

	int PerfGetReply::decode(uint8_t buf[], uint16_t len) {
		setSample(0, 0, 0);
		mEntries.clear();
		setTID(0);
		setMsgLen(0);
		setSeq(0);
		setMsgID(MSG_PERF_GET_REPLY_ID);
		// Check the raw bytes first: they come from the network.
		if (len < kMsgHeaderSize + kFixedSize) return -1;
		const uint16_t length = wireValueLength(buf);
		if (len != static_cast<uint32_t>(kMsgHeaderSize) + length || getU16(buf) != MSG_PERF_GET_REPLY_ID) return -1;
		const uint8_t* v = buf + kMsgHeaderSize;
		const uint8_t count = v[12];
		if (count > kPerfReplyMaxEntries || length != kFixedSize + kEntrySize * count) return -1;
		for (uint8_t i = 0; i < count; ++i) {
			const uint8_t* p = v + kFixedSize + kEntrySize * i;
			if (!add(getU16(p), getU64(p + 2))) {
				mEntries.clear();
				return -1;
			}
		}
		setSample(getU32(v), getU32(v + 4), getU32(v + 8));
		IIPBaseMessage::decode(buf, len);
		return len;
	}

	int PerfGetReply::encode(uint8_t buf[], uint16_t len) const {
		const int total = kMsgHeaderSize + kFixedSize + kEntrySize * static_cast<int>(mEntries.size());
		if (len < total || IIPBaseMessage::encode(buf, len) < 0) return -1;
		uint8_t* v = buf + kMsgHeaderSize;
		putU32(v, mSeqNo);
		putU32(v + 4, mAgeMs);
		putU32(v + 8, mIntervalMs);
		v[12] = static_cast<uint8_t>(mEntries.size());
		uint8_t* p = v + kFixedSize;
		for (const PerfEntry& e : mEntries) {
			putU16(p, e.id);
			putU64(p + 2, e.value);
			p += kEntrySize;
		}
		return total;
	}
}
