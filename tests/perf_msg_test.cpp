// PERF_GET messages (bytes on the wire) and the [performance] section of the app ini files.
#include <sys/stat.h>

#include <cstdint>
#include <cstdio>
#include <fstream>
#include <string>
#include <vector>

#include "message/PerfGetReply.h"
#include "message/PerfGetRequest.h"
#include "message/PerfMsgIds.h"
#include "test_helpers.h"

using CCMessage::PerfGetReply;
using CCMessage::PerfGetRequest;

namespace {
	using Bytes = std::vector<uint8_t>;

	void put(Bytes& b, uint64_t v, int n) {
		for (int i = n - 1; i >= 0; --i) b.push_back(static_cast<uint8_t>(v >> (8 * i)));
	}

	// id, Len, TID, SEQ. len is what the header claims.
	Bytes header(uint16_t id, uint16_t len, uint64_t tid = 7) {
		Bytes b;
		put(b, id, 2);
		put(b, len, 2);
		put(b, tid, 8);
		put(b, 0, 2);
		return b;
	}

	// A reply with `count` entries (ids 100.., unless given) and a matching Len.
	Bytes replyPacket(uint8_t count, std::vector<uint16_t> ids = {}) {
		if (ids.empty()) for (int i = 0; i < count; ++i) ids.push_back(static_cast<uint16_t>(100 + i));
		Bytes b = header(MSG_PERF_GET_REPLY_ID, static_cast<uint16_t>(13 + 10 * ids.size()));
		put(b, 9, 4);
		put(b, 10, 4);
		put(b, 11, 4);
		b.push_back(count);
		for (uint16_t id : ids) {
			put(b, id, 2);
			put(b, 1000u + id, 8);
		}
		return b;
	}

	int decodeReply(PerfGetReply& r, Bytes b) { return r.decode(b.data(), static_cast<uint16_t>(b.size())); }
	int decodeRequest(Bytes b) {
		PerfGetRequest r;
		return r.decode(b.data(), static_cast<uint16_t>(b.size()));
	}

	// What goes on the wire: encode() plus the Length the router stamps.
	template <class M>
	Bytes wire(const M& m) {
		Bytes b(2048, 0xEE);
		const int n = m.encode(b.data(), static_cast<uint16_t>(b.size()));
		if (n < 14) return Bytes();
		CCMessage::stampWireLengthAndSeq(b.data(), n);
		b.resize(static_cast<size_t>(n));
		return b;
	}
}

TEST(perf_msg_roundtrip) {
	static_assert(MSG_PERF_GET_ID == 0x1301 && MSG_PERF_GET_REPLY_ID == 0x2301, "ids");
	static_assert(CCMessage::kPerfReplyMaxEntries == 64, "limit");

	PerfGetRequest req;
	req.setTID(0x0102030405060708ull);
	const Bytes reqBytes = wire(req);
	CHECK(reqBytes == header(0x1301, 0, 0x0102030405060708ull));
	PerfGetRequest reqBack;
	Bytes copy = reqBytes;
	CHECK(reqBack.decode(copy.data(), 14) == 14);
	CHECK(reqBack.getTID() == 0x0102030405060708ull);

	// No counter: a normal reply.
	PerfGetReply empty;
	empty.setTID(3);
	empty.setSample(0, 0, 30000);
	const Bytes e = wire(empty);
	REQUIRE(e.size() == 14 + 13);
	Bytes expected = header(0x2301, 13, 3);
	put(expected, 0, 4);
	put(expected, 0, 4);
	put(expected, 30000, 4);
	expected.push_back(0);
	CHECK(e == expected);
	PerfGetReply eBack;
	CHECK(decodeReply(eBack, e) == 27);
	CHECK(eBack.sampleSeq() == 0 && eBack.intervalMs() == 30000 && eBack.entries().empty());

	// Three counters, byte by byte; 999 is an id nobody knows: not an error.
	PerfGetReply three;
	three.setTID(4);
	three.setSample(0x01020304, 0x05060708, 0x090A0B0C);
	CHECK(three.add(1, 1325));
	CHECK(three.add(2, 0x1122334455667788ull));
	CHECK(three.add(999, UINT64_MAX));
	const Bytes t = wire(three);
	expected = header(0x2301, 43, 4);
	put(expected, 0x01020304, 4);
	put(expected, 0x05060708, 4);
	put(expected, 0x090A0B0C, 4);
	expected.push_back(3);
	put(expected, 1, 2);
	put(expected, 1325, 8);
	put(expected, 2, 2);
	put(expected, 0x1122334455667788ull, 8);
	put(expected, 999, 2);
	put(expected, UINT64_MAX, 8);
	CHECK(t == expected);
	PerfGetReply tBack;
	REQUIRE(decodeReply(tBack, t) == static_cast<int>(t.size()));
	CHECK(tBack.getTID() == 4);
	CHECK(tBack.sampleSeq() == 0x01020304 && tBack.ageMs() == 0x05060708 && tBack.intervalMs() == 0x090A0B0C);
	REQUIRE(tBack.entries().size() == 3);
	CHECK(tBack.entries()[0].id == 1 && tBack.entries()[0].value == 1325);
	CHECK(tBack.entries()[1].id == 2 && tBack.entries()[1].value == 0x1122334455667788ull);
	CHECK(tBack.entries()[2].id == 999 && tBack.entries()[2].value == UINT64_MAX);

	// The limit: 64 counters, 653 bytes of VALUE. A 65th is refused by add().
	PerfGetReply full;
	full.setSample(1, 2, 3);
	for (int i = 0; i < 64; ++i) CHECK(full.add(static_cast<uint16_t>(i), static_cast<uint64_t>(i) * 3));
	CHECK(!full.add(64, 1));
	const Bytes f = wire(full);
	REQUIRE(f.size() == 14 + 653);
	PerfGetReply fBack;
	REQUIRE(decodeReply(fBack, f) == 14 + 653);
	REQUIRE(fBack.entries().size() == 64);
	CHECK(fBack.entries()[63].id == 63 && fBack.entries()[63].value == 189);
	// A buffer one byte short.
	Bytes small(f.size() - 1);
	CHECK(full.encode(small.data(), static_cast<uint16_t>(small.size())) < 0);

	// Decoding into a used object replaces its content.
	CHECK(decodeReply(fBack, e) == 27);
	CHECK(fBack.entries().empty() && fBack.sampleSeq() == 0);
}

TEST(perf_msg_rejects_bad_length) {
	// Request: VALUE must be empty, and Len must say what was received.
	CHECK(decodeRequest(header(0x1301, 0)) == 14);
	Bytes b = header(0x1301, 1);
	b.push_back(0);
	CHECK(decodeRequest(b) == -1);
	b = header(0x1301, 0);
	b.push_back(0);
	CHECK(decodeRequest(b) == -1);
	CHECK(decodeRequest(header(0x1301, 1)) == -1);
	b = header(0x1301, 0);
	b.pop_back();
	CHECK(decodeRequest(b) == -1);
	CHECK(decodeRequest(header(0x2301, 0)) == -1);

	PerfGetReply r;
	CHECK(decodeReply(r, replyPacket(2)) == 14 + 33);
	CHECK(decodeReply(r, replyPacket(64)) == 14 + 653);

	auto rejected = [&r](const Bytes& pkt, const char* what) {
		const int rc = decodeReply(r, pkt);
		if (rc != -1 || !r.entries().empty())
			std::fprintf(stderr, "accepted or half filled: %s (rc %d, %zu entries)\n", what, rc, r.entries().size());
		return rc == -1 && r.entries().empty();
	};
	CHECK(rejected(header(0x2301, 0), "header only"));
	b = replyPacket(0);
	b.pop_back();
	CHECK(rejected(b, "12 bytes of VALUE"));
	b[3] = 12;
	CHECK(rejected(b, "12 bytes of VALUE, Len 12"));
	b = replyPacket(2);
	b.push_back(0);
	CHECK(rejected(b, "one byte more than Len"));
	b[3]++;
	CHECK(rejected(b, "one byte more, Len agrees"));
	b = replyPacket(2);
	b.pop_back();
	CHECK(rejected(b, "one byte short of Len"));
	b[3]--;
	CHECK(rejected(b, "one byte short, Len agrees"));
	CHECK(rejected(replyPacket(65), "count 65"));
	b = replyPacket(2);
	b[14 + 12] = 3;
	CHECK(rejected(b, "count above the entries"));
	b[14 + 12] = 1;
	CHECK(rejected(b, "count below the entries"));
	b[14 + 12] = 255;
	CHECK(rejected(b, "count 255"));
	CHECK(rejected(replyPacket(3, {5, 6, 5}), "same id twice"));
	b = replyPacket(1);
	b[0] = 0x13;
	CHECK(rejected(b, "request id"));
}
