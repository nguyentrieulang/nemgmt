// getdeviceinfo messages (bytes on the wire) and the firmware version text.
#include <cstdint>
#include <string>
#include <vector>

#include "message/FwVersion.h"
#include "message/GetDeviceInfoReply.h"
#include "message/GetDeviceInfoRequest.h"
#include "message/PeerMsgIds.h"
#include "test_helpers.h"

using CCMessage::GetDeviceInfoReply;
using CCMessage::GetDeviceInfoRequest;

namespace {
	using Bytes = std::vector<uint8_t>;

	// id, Len, TID, SEQ, then the VALUE. len is what the header claims.
	Bytes packet(uint16_t id, uint16_t len, const std::string& value, uint64_t tid = 7) {
		Bytes b;
		auto put = [&b](uint64_t v, int n) {
			for (int i = n - 1; i >= 0; --i) b.push_back(static_cast<uint8_t>(v >> (8 * i)));
		};
		put(id, 2);
		put(len, 2);
		put(tid, 8);
		put(0, 2);
		b.insert(b.end(), value.begin(), value.end());
		return b;
	}

	Bytes replyPacket(const std::string& value) {
		return packet(MSG_GET_DEVICE_INFO_REPLY_ID, static_cast<uint16_t>(value.size()), value);
	}

	template <class Msg>
	int decode(Msg& m, Bytes b) { return m.decode(b.data(), static_cast<uint16_t>(b.size())); }

	// The same packet with a non-zero SEQ.
	Bytes withSeq(Bytes b) {
		b[13] = 5;
		return b;
	}

	template <class Msg>
	bool headerCleared(const Msg& m) { return m.getTID() == 0u && m.getMsgLen() == 0u && m.getSeq() == 0u; }

	std::string versionJson(const std::string& version) {
		return "{\"fwVersion\":\"" + version + "\"}";
	}
}

TEST(device_info_reply_rejects_bad_json) {
	// The receive side takes any VALUE of the right length and copies it as it is.
	const std::string deepArray = std::string(1017, '[') + std::string(1017, ']');
	const std::string bad[] = {
		"{\"fwVersion\":\"1.2",
		"[]",
		"12",   // "1" alone is shorter than the shortest reply, see below
		std::string("{}\0junk", 7),
		versionJson("\xff\xfe"),
		deepArray,
	};
	for (const std::string& value : bad) {
		GetDeviceInfoReply r;
		CHECK(decode(r, replyPacket(value)) == static_cast<int>(14 + value.size()));
		CHECK(r.body() == value);
		uint32_t version = 123;
		CHECK(!r.parseBody(version));
		CHECK(version == 0u);
		CHECK(r.fwVersion() == 0u);
	}

	// An object, but the version is not known.
	const std::string unknown[] = {
		"{}",
		"{\"a\":" + std::string(1014, '[') + std::string(1014, ']') + "}",
		"{\"fwVersion\":123}",
		versionJson("1.2"),
		versionJson("1.2.3 "),
		versionJson("256.0.0"),
		versionJson("0.0.0"),
	};
	for (const std::string& value : unknown) {
		GetDeviceInfoReply r;
		CHECK(decode(r, replyPacket(value)) == static_cast<int>(14 + value.size()));
		uint32_t version = 123;
		CHECK(r.parseBody(version));
		CHECK(version == 0u);
	}

	// A good reply, through encode and decode. Unknown keys are ignored.
	GetDeviceInfoReply out;
	CHECK(out.body() == "{}");
	out.setFwVersion(CCMessage::fwVersion(1, 2, 3));
	CHECK(out.body() == versionJson("1.2.3"));
	out.setTID(0x0102030405060708ull);
	uint8_t buf[64] = {0};
	CHECK(out.encode(buf, 34) == -1);
	CHECK(Bytes(buf, buf + sizeof(buf)) == Bytes(sizeof(buf), 0));   // nothing written
	CHECK(out.encode(buf, sizeof(buf)) == 35);
	CCMessage::stampWireLengthAndSeq(buf, 35);   // the router does this on send
	GetDeviceInfoReply in;
	CHECK(decode(in, Bytes(buf, buf + 35)) == 35);
	CHECK(in.getMsgID() == MSG_GET_DEVICE_INFO_REPLY_ID);
	CHECK(in.getTID() == 0x0102030405060708ull);
	CHECK(in.fwVersion() == CCMessage::fwVersion(1, 2, 3));
	CHECK(decode(in, replyPacket("{\"x\":1,\"fwVersion\":\"4.5.6\"}")) == 14 + 27);
	CHECK(in.fwVersion() == CCMessage::fwVersion(4, 5, 6));
	out.setFwVersion(0);
	CHECK(out.body() == "{}");

	// Wrong packets. A failed decode keeps nothing of the earlier one.
	CHECK(decode(in, withSeq(replyPacket("{}"))) == 16);
	CHECK(!headerCleared(in));
	CHECK(in.getSeq() == 5u);
	CHECK(in.getMsgLen() == 2u);
	CHECK(decode(in, replyPacket("")) == -1);
	CHECK(headerCleared(in));
	CHECK(in.body() == "{}");
	CHECK(decode(in, replyPacket("1")) == -1);
	CHECK(decode(in, Bytes(13, 0)) == -1);
	CHECK(decode(in, packet(MSG_GET_DEVICE_INFO_REPLY_ID, 3, "{}")) == -1);
	CHECK(decode(in, packet(MSG_GET_DEVICE_INFO_REPLY_ID, 2, "{} ")) == -1);
	CHECK(decode(in, packet(MSG_GET_DEVICE_INFO_ID, 2, "{}")) == -1);
	CHECK(decode(in, replyPacket(std::string(2034, ' '))) == 2048);
	CHECK(decode(in, replyPacket(std::string(2035, ' '))) == -1);

	GetDeviceInfoRequest req;
	CHECK(req.getMsgID() == MSG_GET_DEVICE_INFO_ID);
	req.setTID(9);
	uint8_t head[14] = {0};
	CHECK(req.encode(head, sizeof(head)) == 14);
	GetDeviceInfoRequest got;
	CHECK(decode(got, Bytes(head, head + 14)) == 14);
	CHECK(got.getTID() == 9u);
	CHECK(decode(got, withSeq(Bytes(head, head + 14))) == 14);
	CHECK(got.getSeq() == 5u);
	CHECK(decode(got, packet(MSG_GET_DEVICE_INFO_ID, 1, "x")) == -1);   // has a VALUE
	CHECK(headerCleared(got));
	CHECK(decode(got, packet(MSG_GET_DEVICE_INFO_ID, 0, "x")) == -1);
	CHECK(decode(got, packet(MSG_GET_DEVICE_INFO_ID, 1, "")) == -1);
	CHECK(decode(got, packet(MSG_GET_DEVICE_INFO_REPLY_ID, 0, "")) == -1);
	CHECK(decode(got, Bytes(13, 0)) == -1);
}

TEST(fw2_version_text) {
	using CCMessage::formatFwVersion;
	using CCMessage::fwVersion;
	using CCMessage::parseFwVersion;

	const uint32_t max = fwVersion(255, 255, 65535);
	uint32_t v = 0;
	CHECK(parseFwVersion("255.255.65535", v));
	CHECK(v == max);
	CHECK(formatFwVersion(max) == "255.255.65535");
	CHECK(parseFwVersion("1.2.3", v));
	CHECK(v == fwVersion(1, 2, 3));
	CHECK(formatFwVersion(v) == "1.2.3");
	CHECK(parseFwVersion("0.0.0", v));
	CHECK(v == 0u);
	CHECK(parseFwVersion("01.2.3", v));                      // a leading zero is accepted
	CHECK(v == fwVersion(1, 2, 3));

	const char* bad[] = {
		"", "1", "1.2", "1.2.", ".1.2", "1..2", "1.2.3.4", "1.2.3.", "a.b.c", "1.2.x", "-1.2.3",
		"+1.2.3", "0x1.2.3", " 1.2.3", "1.2.3 ", "1. 2.3", "256.0.0", "0.256.0", "0.0.65536",
		"4294967296.0.0", "0.0.99999999999999999999",
	};
	for (const char* text : bad) {
		uint32_t out = 42;
		CHECK(!parseFwVersion(text, out));
		CHECK(out == 42u);
	}
}
