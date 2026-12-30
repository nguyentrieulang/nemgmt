#include "FwMessages.h"

#include <string.h>

#include "DeviceMsgCodec.h"

namespace CCMessage {

	int FwMessage::decode(uint8_t buf[], uint16_t len) {
		setTID(0); setMsgLen(0); setSeq(0); setMsgID(mId);
		clearValue();
		if (buf == nullptr || len < kMsgHeaderSize) return -1;
		const uint16_t length = wireValueLength(buf);
		if (len != static_cast<uint32_t>(kMsgHeaderSize) + length || getU16(buf) != mId) return -1;
		if (!decodeValue(buf + kMsgHeaderSize, length)) { clearValue(); return -1; }
		IIPBaseMessage::decode(buf, len);
		return len;
	}

	int FwMessage::encode(uint8_t buf[], uint16_t len) const {
		if (valueSize() > kFwDataFixedSize + kFwMaxBlockData) return -1;
		const size_t total = kMsgHeaderSize + valueSize();
		if (buf == nullptr || len < total || IIPBaseMessage::encode(buf, len) < 0) return -1;
		encodeValue(buf + kMsgHeaderSize);
		return static_cast<int>(total);
	}

	bool FwSessionRequest::decodeValue(const uint8_t* v, size_t n) {
		if (n != 8) return false;
		mSession = getU64(v);
		return true;
	}

	void FwSessionRequest::encodeValue(uint8_t* v) const {
		putU64(v, mSession);
	}

	bool FwResultReply::decodeValue(const uint8_t* v, size_t n) {
		if (n != 1) return false;
		mStatus = static_cast<FwResult>(v[0]);
		return true;
	}

	void FwResultReply::encodeValue(uint8_t* v) const {
		v[0] = static_cast<uint8_t>(mStatus);
	}

	bool FwUpdateRequest::decodeValue(const uint8_t* v, size_t n) {
		if (n != 12) return false;
		mVersion = getU32(v);
		mLength = getU32(v + 4);
		mCrc = getU32(v + 8);
		return true;
	}

	void FwUpdateRequest::encodeValue(uint8_t* v) const {
		putU32(v, mVersion);
		putU32(v + 4, mLength);
		putU32(v + 8, mCrc);
	}

	bool FwUpdateReply::decodeValue(const uint8_t* v, size_t n) {
		if (n != 9) return false;
		mStatus = static_cast<FwResult>(v[0]);
		mSession = getU64(v + 1);
		return true;
	}

	void FwUpdateReply::encodeValue(uint8_t* v) const {
		v[0] = static_cast<uint8_t>(mStatus);
		putU64(v + 1, mSession);
	}

	void FwDataRequest::set(uint64_t session, uint32_t block, const uint8_t* data, size_t len) {
		if (data == nullptr) len = 0;
		mSession = session;
		mBlock = block;
		mDeclaredLength = static_cast<uint16_t>(len);
		mData.assign(data, data + len);
	}

	void FwDataRequest::clearValue() {
		mSession = 0;
		mBlock = 0;
		mDeclaredLength = 0;
		mData.clear();
	}

	bool FwDataRequest::decodeValue(const uint8_t* v, size_t n) {
		if (n < kFwDataFixedSize || n > kFwDataFixedSize + kFwMaxBlockData) return false;
		mSession = getU64(v);
		mBlock = getU32(v + 8);
		mDeclaredLength = getU16(v + 12);
		mData.assign(v + kFwDataFixedSize, v + n);
		return true;
	}

	void FwDataRequest::encodeValue(uint8_t* v) const {
		putU64(v, mSession);
		putU32(v + 8, mBlock);
		putU16(v + 12, mDeclaredLength);
		if (!mData.empty()) memcpy(v + kFwDataFixedSize, mData.data(), mData.size());
	}

	bool FwDataReply::decodeValue(const uint8_t* v, size_t n) {
		if (n != 5) return false;
		mStatus = static_cast<FwResult>(v[0]);
		mBlock = getU32(v + 1);
		return true;
	}

	void FwDataReply::encodeValue(uint8_t* v) const {
		v[0] = static_cast<uint8_t>(mStatus);
		putU32(v + 1, mBlock);
	}

	bool FwUpdateApplyNotify::decodeValue(const uint8_t* v, size_t n) {
		if (n != 5) return false;
		mStatus = static_cast<FwResult>(v[0]);
		mVersion = getU32(v + 1);
		return true;
	}

	void FwUpdateApplyNotify::encodeValue(uint8_t* v) const {
		v[0] = static_cast<uint8_t>(mStatus);
		putU32(v + 1, mVersion);
	}

}
