#include "GetDeviceInfoReply.h"

#include <string.h>

#include "../json/json.hpp"
#include "DeviceMsgCodec.h"
#include "FwVersion.h"

namespace {
	// An empty VALUE is not a JSON object; the shortest one is "{}".
	constexpr uint16_t kMinValueSize = 2;
}

namespace CCMessage {
	GetDeviceInfoReply::GetDeviceInfoReply() {
		setMsgID(MSG_GET_DEVICE_INFO_REPLY_ID);
	}

	void GetDeviceInfoReply::setFwVersion(uint32_t version) {
		mBody = version == 0 ? std::string("{}") : "{\"fwVersion\":\"" + formatFwVersion(version) + "\"}";
	}

	uint32_t GetDeviceInfoReply::fwVersion() const {
		uint32_t version = 0;
		parseBody(version);
		return version;
	}

	const std::string& GetDeviceInfoReply::body() const {
		return mBody;
	}

	bool GetDeviceInfoReply::parseBody(uint32_t& fwVersion) const {
		fwVersion = 0;
		if (mBody.find('\0') != std::string::npos) return false;
		// No exceptions: the text comes from the network.
		const nlohmann::json j = nlohmann::json::parse(mBody, nullptr, false);
		if (j.is_discarded() || !j.is_object()) return false;
		const auto it = j.find("fwVersion");
		if (it != j.end() && it->is_string()) parseFwVersion(it->get_ref<const std::string&>(), fwVersion);
		return true;
	}

	int GetDeviceInfoReply::decode(uint8_t buf[], uint16_t len) {
		mBody = "{}";
		setTID(0);
		setMsgLen(0);
		setSeq(0);
		setMsgID(MSG_GET_DEVICE_INFO_REPLY_ID);
		// Check the raw bytes first: they come from the network. The JSON is not parsed here.
		if (buf == nullptr || len < kMsgHeaderSize + kMinValueSize || len > kMaxSize) return -1;
		if (len != static_cast<uint32_t>(kMsgHeaderSize) + wireValueLength(buf)
			|| getU16(buf) != MSG_GET_DEVICE_INFO_REPLY_ID) return -1;
		mBody.assign(reinterpret_cast<const char*>(buf + kMsgHeaderSize), len - kMsgHeaderSize);
		IIPBaseMessage::decode(buf, len);
		return len;
	}

	int GetDeviceInfoReply::encode(uint8_t buf[], uint16_t len) const {
		const size_t total = kMsgHeaderSize + mBody.size();
		if (buf == nullptr || len < total || IIPBaseMessage::encode(buf, len) < 0) return -1;
		memcpy(buf + kMsgHeaderSize, mBody.data(), mBody.size());
		return static_cast<int>(total);
	}
}
