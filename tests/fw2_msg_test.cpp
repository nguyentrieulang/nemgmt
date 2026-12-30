// Firmware update messages, version 2: bytes on the wire and size checks.
#include <cstdint>
#include <cstring>
#include <string>
#include <vector>

#include "message/FwMessages.h"
#include "test_helpers.h"

using namespace CCMessage;

namespace {
	using Bytes = std::vector<uint8_t>;

	const uint64_t kTid = 0x0102030405060708ULL;
	const uint64_t kMax64 = 0xFFFFFFFFFFFFFFFFULL;
	const uint32_t kMax32 = 0xFFFFFFFFu;

	// id, Len, TID, SEQ, then the VALUE. len is what the header claims.
	Bytes packet(uint16_t id, uint16_t len, const Bytes& value, uint64_t tid = kTid) {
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

	// Length matches the VALUE.
	Bytes packetOf(uint16_t id, const Bytes& value) {
		return packet(id, static_cast<uint16_t>(value.size()), value);
	}

	// The buffer has exactly the packet size, so that a read past it is seen by ASan.
	int decode(FwMessage& m, Bytes b) { return m.decode(b.data(), static_cast<uint16_t>(b.size())); }

	// Encode and stamp as the router does. Empty on failure.
	Bytes wire(const FwMessage& m) {
		Bytes b(4096, 0xAA);
		const int n = m.encode(b.data(), static_cast<uint16_t>(b.size()));
		if (n < 0) return Bytes();
		stampWireLengthAndSeq(b.data(), n);
		b.resize(static_cast<size_t>(n));
		return b;
	}

	// Encodes to exactly the expected bytes, and decodes them into out.
	void roundTrip(bool& _failed, FwMessage& in, FwMessage& out, uint16_t id, MsgKind kind, const Bytes& value) {
		CHECK(in.getMsgID() == id);
		CHECK(msgKindOf(in.getMsgID()) == kind);
		in.setTID(kTid);
		const Bytes expected = packetOf(id, value);
		CHECK(wire(in) == expected);
		CHECK(decode(out, expected) == static_cast<int>(expected.size()));
		CHECK(out.getMsgID() == id);
		CHECK(out.getTID() == kTid);
		CHECK(out.getMsgLen() == value.size());
		CHECK(wire(out) == expected);
	}

	// A packet that must be refused, on an object that holds a decoded message before.
	template <class Msg, class IsDefault>
	void refused(bool& _failed, const Bytes& valid, const Bytes& bad, IsDefault isDefault) {
		Msg m;
		const uint16_t id = m.getMsgID();
		REQUIRE(decode(m, valid) == static_cast<int>(valid.size()));
		CHECK(!isDefault(m));
		CHECK(decode(m, bad) == -1);
		CHECK(isDefault(m));
		CHECK(m.getTID() == 0u);
		CHECK(m.getMsgLen() == 0);
		CHECK(m.getSeq() == 0);
		CHECK(m.getMsgID() == id);
	}

	// Refusals common to every message. value is a valid VALUE of the class.
	template <class Msg, class IsDefault>
	void refusedHeaders(bool& _failed, const Bytes& value, uint16_t otherId, IsDefault isDefault) {
		const uint16_t id = Msg().getMsgID();
		const uint16_t n = static_cast<uint16_t>(value.size());
		const Bytes valid = packetOf(id, value);
		refused<Msg>(_failed, valid, packetOf(id, Bytes()), isDefault);                       // empty VALUE
		refused<Msg>(_failed, valid, Bytes(valid.begin(), valid.begin() + 13), isDefault);    // 13 bytes
		refused<Msg>(_failed, valid, Bytes(), isDefault);
		refused<Msg>(_failed, valid, Bytes(valid.begin(), valid.end() - 1), isDefault);       // cut off
		Bytes longer = valid;
		longer.push_back(0);
		refused<Msg>(_failed, valid, longer, isDefault);                                      // trailing byte
		refused<Msg>(_failed, valid, packet(id, static_cast<uint16_t>(n + 1), value), isDefault);
		refused<Msg>(_failed, valid, packet(id, static_cast<uint16_t>(n - 1), value), isDefault);
		refused<Msg>(_failed, valid, packet(id, 0xFFFF, value), isDefault);
		refused<Msg>(_failed, valid, packetOf(otherId, value), isDefault);                    // other class
	}

	// Fixed size VALUE: one byte short and one byte long, with a truthful Length, as well.
	template <class Msg, class IsDefault>
	void refusedFixed(bool& _failed, const Bytes& value, uint16_t otherId, IsDefault isDefault) {
		refusedHeaders<Msg>(_failed, value, otherId, isDefault);
		const uint16_t id = Msg().getMsgID();
		const Bytes valid = packetOf(id, value);
		refused<Msg>(_failed, valid, packetOf(id, Bytes(value.begin(), value.end() - 1)), isDefault);
		Bytes longer = value;
		longer.push_back(0);
		refused<Msg>(_failed, valid, packetOf(id, longer), isDefault);
	}

	Bytes dataValue(uint16_t declared, size_t dataSize) {
		Bytes v = { 0, 0, 0, 0, 0, 0, 0, 9, 0, 0, 0, 3,
		            static_cast<uint8_t>(declared >> 8), static_cast<uint8_t>(declared) };
		v.insert(v.end(), dataSize, 0x5C);
		return v;
	}
}

TEST(fw2_msg_roundtrip) {
	const Bytes session = { 0x11, 0x22, 0x33, 0x44, 0x55, 0x66, 0x77, 0x88 };
	const uint64_t kSession = 0x1122334455667788ULL;
	{
		FwUpdateRequest in, out;
		in.set(0x01020003u, 0x00A0B0C0u, 0xDEADBEEFu);
		roundTrip(_failed, in, out, 0x1201, MsgKind::Request,
		          { 1, 2, 0, 3, 0, 0xA0, 0xB0, 0xC0, 0xDE, 0xAD, 0xBE, 0xEF });
		CHECK(out.version() == 0x01020003u);
		CHECK(out.length() == 0x00A0B0C0u);
		CHECK(out.crc() == 0xDEADBEEFu);
		in.set(kMax32, kMax32, kMax32);
		roundTrip(_failed, in, out, 0x1201, MsgKind::Request, Bytes(12, 0xFF));
		CHECK(out.version() == kMax32 && out.length() == kMax32 && out.crc() == kMax32);
	}
	{
		FwUpdateReply in, out;
		in.set(FwResult::Ok, kSession);
		roundTrip(_failed, in, out, 0x2201, MsgKind::Reply,
		          { 0, 0x11, 0x22, 0x33, 0x44, 0x55, 0x66, 0x77, 0x88 });
		CHECK(out.status() == FwResult::Ok && out.session() == kSession);
		in.set(FwResult::VersionInvalid);
		roundTrip(_failed, in, out, 0x2201, MsgKind::Reply, { 12, 0, 0, 0, 0, 0, 0, 0, 0 });
		CHECK(out.status() == FwResult::VersionInvalid && out.session() == 0u);
		in.set(static_cast<FwResult>(200), kMax64);
		roundTrip(_failed, in, out, 0x2201, MsgKind::Reply, { 200, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF });
		CHECK(static_cast<int>(out.status()) == 200 && out.session() == kMax64);
		CHECK(std::string(fwResultName(out.status())) == "unknown");
		CHECK(std::string(fwResultName(FwResult::VersionInvalid)) == "version invalid");
	}
	{
		FwDataRequest in, out;
		const uint8_t bytes[] = { 0xCA, 0xFE, 0x01 };
		in.set(kSession, 0x01020304u, bytes, sizeof(bytes));
		roundTrip(_failed, in, out, 0x1202, MsgKind::Request,
		          { 0x11, 0x22, 0x33, 0x44, 0x55, 0x66, 0x77, 0x88, 1, 2, 3, 4, 0, 3, 0xCA, 0xFE, 0x01 });
		CHECK(out.session() == kSession);
		CHECK(out.block() == 0x01020304u);
		CHECK(out.declaredLength() == 3);
		CHECK(out.data() == Bytes(bytes, bytes + 3));

		// Block 0 ends the image.
		in.set(kSession, 0, nullptr, 0);
		roundTrip(_failed, in, out, 0x1202, MsgKind::Request,
		          { 0x11, 0x22, 0x33, 0x44, 0x55, 0x66, 0x77, 0x88, 0, 0, 0, 0, 0, 0 });
		CHECK(out.block() == 0u && out.declaredLength() == 0 && out.data().empty());

		// The largest block, and the largest numbers.
		const Bytes big(2020, 0x5A);
		in.set(kMax64, kMax32, big.data(), big.size());
		Bytes value(12, 0xFF);
		value.push_back(0x07);
		value.push_back(0xE4);
		value.insert(value.end(), big.begin(), big.end());
		roundTrip(_failed, in, out, 0x1202, MsgKind::Request, value);
		CHECK(out.session() == kMax64 && out.block() == kMax32);
		CHECK(out.declaredLength() == 2020 && out.data() == big);
	}
	{
		FwDataReply in, out;
		in.set(FwResult::Ok, 3);
		in.setTID(0x0000000100000002ULL);
		// LLD 4.3, byte for byte.
		const Bytes example = { 0x22, 0x02, 0x00, 0x05, 0, 0, 0, 1, 0, 0, 0, 2, 0, 0, 0, 0, 0, 0, 3 };
		CHECK(wire(in) == example);
		in.set(FwResult::WrongBlock, kMax32);
		roundTrip(_failed, in, out, 0x2202, MsgKind::Reply, { 2, 0xFF, 0xFF, 0xFF, 0xFF });
		CHECK(out.status() == FwResult::WrongBlock && out.block() == kMax32);
	}
	{
		FwUpdateApply in, out;
		in.setSession(kSession);
		roundTrip(_failed, in, out, 0x1204, MsgKind::Request, session);
		CHECK(out.session() == kSession);
	}
	{
		FwUpdateStatus in, out;
		in.setSession(kMax64);
		roundTrip(_failed, in, out, 0x1205, MsgKind::Request, Bytes(8, 0xFF));
		CHECK(out.session() == kMax64);
	}
	{
		FwUpdateAbort in, out;
		in.setSession(kSession);
		roundTrip(_failed, in, out, 0x1206, MsgKind::Request, session);
		CHECK(out.session() == kSession);
	}
	{
		FwUpdateApplyReply in, out;
		in.setStatus(FwResult::UnfinishImage);
		roundTrip(_failed, in, out, 0x2204, MsgKind::Reply, { 8 });
		CHECK(out.status() == FwResult::UnfinishImage);
	}
	{
		FwUpdateStatusReply in, out;
		in.setStatus(FwResult::Receiving);
		roundTrip(_failed, in, out, 0x2205, MsgKind::Reply, { 11 });
		CHECK(out.status() == FwResult::Receiving);
	}
	{
		FwUpdateAbortReply in, out;
		in.setStatus(static_cast<FwResult>(200));
		roundTrip(_failed, in, out, 0x2206, MsgKind::Reply, { 200 });
		CHECK(static_cast<int>(out.status()) == 200);
	}
	{
		FwUpdateApplyNotify in, out;
		in.set(FwResult::ApplyFail, 0x02030405u);
		roundTrip(_failed, in, out, 0x3204, MsgKind::Notify, { 7, 2, 3, 4, 5 });
		CHECK(out.status() == FwResult::ApplyFail && out.version() == 0x02030405u);
	}
}

TEST(fw2_msg_rejects_bad_sizes) {
	const Bytes eight = { 0, 0, 0, 0, 0, 0, 0, 9 };
	refusedFixed<FwUpdateRequest>(_failed, { 1, 0, 0, 1, 0, 0, 0, 2, 0, 0, 0, 3 }, 0x1202,
		[](const FwUpdateRequest& m) { return m.version() == 0 && m.length() == 0 && m.crc() == 0; });
	refusedFixed<FwUpdateReply>(_failed, { 0, 0, 0, 0, 0, 0, 0, 0, 9 }, 0x2202,
		[](const FwUpdateReply& m) { return m.status() == FwResult::Busy && m.session() == 0; });
	refusedFixed<FwDataReply>(_failed, { 0, 0, 0, 0, 3 }, 0x3204,
		[](const FwDataReply& m) { return m.status() == FwResult::Busy && m.block() == 0; });
	refusedFixed<FwUpdateApplyNotify>(_failed, { 0, 1, 0, 0, 0 }, 0x2202,
		[](const FwUpdateApplyNotify& m) { return m.status() == FwResult::Busy && m.version() == 0; });

	auto noSession = [](const FwSessionRequest& m) { return m.session() == 0; };
	refusedFixed<FwUpdateApply>(_failed, eight, 0x1205, noSession);
	refusedFixed<FwUpdateStatus>(_failed, eight, 0x1206, noSession);
	refusedFixed<FwUpdateAbort>(_failed, eight, 0x1204, noSession);

	auto busy = [](const FwResultReply& m) { return m.status() == FwResult::Busy; };
	refusedFixed<FwUpdateApplyReply>(_failed, { 0 }, 0x2205, busy);
	refusedFixed<FwUpdateStatusReply>(_failed, { 0 }, 0x2206, busy);
	refusedFixed<FwUpdateAbortReply>(_failed, { 0 }, 0x2204, busy);

	// FwDataRequest: the VALUE has a variable size between 14 and 14 + 2020.
	auto noData = [](const FwDataRequest& m) {
		return m.session() == 0 && m.block() == 0 && m.declaredLength() == 0 && m.data().empty();
	};
	refusedHeaders<FwDataRequest>(_failed, dataValue(4, 4), 0x1201, noData);
	const Bytes valid = packetOf(MSG_FW_DATA_ID, dataValue(4, 4));
	Bytes shortValue = dataValue(0, 0);
	shortValue.pop_back();
	refused<FwDataRequest>(_failed, valid, packetOf(MSG_FW_DATA_ID, shortValue), noData);
	refused<FwDataRequest>(_failed, valid, packetOf(MSG_FW_DATA_ID, dataValue(2021, 2021)), noData);

	// dataLength is kept as sent and does not make decode fail.
	const struct { uint16_t declared; size_t real; } lengths[] = {
		{ 3, 4 }, { 5, 4 }, { 65535, 4 }, { 65535, 0 }, { 0, 4 }, { 0, 2020 },
	};
	for (const auto& l : lengths) {
		FwDataRequest m;
		const Bytes b = packetOf(MSG_FW_DATA_ID, dataValue(l.declared, l.real));
		CHECK(decode(m, b) == static_cast<int>(b.size()));
		CHECK(m.declaredLength() == l.declared);
		CHECK(m.data().size() == l.real);
		CHECK(m.session() == 9u && m.block() == 3u);
	}

	// A buffer one byte short: -1 and nothing written.
	FwDataReply reply;
	reply.set(FwResult::Ok, 1);
	Bytes out(19, 0xAA);
	CHECK(reply.encode(out.data(), 18) == -1);
	CHECK(out == Bytes(19, 0xAA));
	CHECK(reply.encode(out.data(), 19) == 19);
	CHECK(reply.encode(nullptr, 19) == -1);
	CHECK(reply.decode(nullptr, 19) == -1);

	// More data than a block may hold is never encoded, whatever the buffer.
	const Bytes huge(70000, 1);
	for (size_t len : { size_t(2021), size_t(65536), huge.size() }) {
		FwDataRequest m;
		m.set(1, 1, huge.data(), len);
		Bytes big(0xFFFF, 0xAA);
		CHECK(m.encode(big.data(), 0xFFFF) == -1);
		CHECK(big == Bytes(0xFFFF, 0xAA));
	}
}
