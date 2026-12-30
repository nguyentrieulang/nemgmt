#include "testlib.h"
#include "test_helpers.h"
#include "stdout_capture.h"

#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>

#include <atomic>
#include <chrono>
#include <cstdint>
#include <cstring>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include "command/HeartbeatCommand.h"
#include "message/HeartbeatMsg.h"
#include "messaging/MessageRouter.h"
#include "messaging/PeerFeature.h"
#include "messaging/PeerMessages.h"
#include "peermgmt/LocalPeerMgmt.h"
#include "peermgmt/PeerMgmt.h"
#include "peermgmt/RemotePeerMgmt.h"
#include "transport/IEndpoint.h"
#include "transport/PeerAddress.h"

// PeerMgmt over the router: heartbeat 0x1001/0x2001 with peer_id. UDP ports 39071..39073.

namespace {
using CCMessaging::MessageRouter;
using CCPeer::PeerMgmt;
using CCPeer::RemotePeerMgmt;
using CCPeer::LocalPeerMgmt;

constexpr uint32_t kOwnId = 77;

// The module (short period: no ini limit), the responder, a router and workers.
struct Session {
	explicit Session(uint32_t periodMs = 60000) {
		MessageRouter::Reset();
		PeerMgmt::Reset();
		MessageRouter::Init();
		CCPeer::PeerMgmtConfig cfg;
		cfg.periodMs = periodMs;
		cfg.checkMs = 20;
		PeerMgmt::Init(cfg);
		LocalPeerMgmt::load({kOwnId, 0});
		CCMessaging::registerPeerResponders();
		CCWorker::WorkerManagement::Init(2);
	}
	~Session() {
		MessageRouter::Stop();
		PeerMgmt::Stop();
		CCWorker::WorkerManagement::Shutdown();
		MessageRouter::Reset();
		PeerMgmt::Reset();
	}
	Session(const Session&) = delete;
	Session& operator=(const Session&) = delete;
};

std::vector<uint8_t> packet(uint16_t msgId, uint64_t tid, const std::vector<uint8_t>& value) {
	std::vector<uint8_t> out(CCMessage::kMsgHeaderSize + value.size(), 0);
	CCMessage::IIPBaseMessage hdr;
	hdr.setMsgID(msgId);
	hdr.setTID(tid);
	hdr.encode(out.data(), static_cast<uint16_t>(out.size()));
	CCMessage::stampWireLengthAndSeq(out.data(), static_cast<int>(out.size()));
	if (!value.empty()) std::memcpy(out.data() + CCMessage::kMsgHeaderSize, value.data(), value.size());
	return out;
}

std::vector<uint8_t> idValue(uint32_t id) {
	return { static_cast<uint8_t>(id >> 24), static_cast<uint8_t>(id >> 16),
	         static_cast<uint8_t>(id >> 8), static_cast<uint8_t>(id) };
}

uint32_t idOf(const uint8_t* buf) {
	return (static_cast<uint32_t>(buf[14]) << 24) | (static_cast<uint32_t>(buf[15]) << 16)
	     | (static_cast<uint32_t>(buf[16]) << 8) | buf[17];
}

// The other end of the wire. It counts what the router sends; as a peer (answerAs != 0) it
// answers each heartbeat request unless drop is set.
class PeerEnd : public CCMessaging::IChannel {
public:
	explicit PeerEnd(CCPeer::PeerType type = CCPeer::PeerType::Udp) : mType(type) {}
	CCPeer::PeerType peerType() const override { return mType; }
	int sendBytes(const uint8_t* buf, int len, uint64_t addr) override {
		sent++;
		{
			std::lock_guard<std::mutex> g(mtx);
			last.assign(buf, buf + len);
		}
		if (fail.load()) return -1;
		const uint16_t id = static_cast<uint16_t>((buf[0] << 8) | buf[1]);
		if (answerAs.load() == 0 || drop.load() || id != MSG_HEARTBEAT_ID) return len;
		uint64_t tid = 0;
		for (int i = 4; i < 12; ++i) tid = (tid << 8) | buf[i];
		auto rsp = packet(replyId.load(), tid, idValue(answerAs.load()));
		MessageRouter::onReceive(channel, rsp.data(), static_cast<int>(rsp.size()), addr);
		return len;
	}
	std::vector<uint8_t> lastSent() {
		std::lock_guard<std::mutex> g(mtx);
		return last;
	}
	uint32_t channel = 0;
	std::atomic<int> sent{0};
	std::atomic<uint32_t> answerAs{0};
	std::atomic<uint16_t> replyId{MSG_HEARTBEAT_REPLY_ID};
	std::atomic<bool> drop{false};
	std::atomic<bool> fail{false};
private:
	const CCPeer::PeerType mType;
	std::mutex mtx;
	std::vector<uint8_t> last;
};

std::shared_ptr<PeerEnd> addEnd(CCPeer::PeerType type = CCPeer::PeerType::Udp) {
	auto end = std::make_shared<PeerEnd>(type);
	end->channel = MessageRouter::addChannel(end);
	return end;
}

void deliver(const PeerEnd& end, const std::vector<uint8_t>& p, uint64_t from) {
	MessageRouter::onReceive(end.channel, p.data(), static_cast<int>(p.size()), from);
}

struct RawSock {
	explicit RawSock(uint16_t port = 0) {
		fd = ::socket(AF_INET, SOCK_DGRAM, 0);
		timeval tv{2, 0};
		::setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));
		sockaddr_in a{};
		a.sin_family = AF_INET;
		a.sin_port = htons(port);
		::inet_pton(AF_INET, "127.0.0.1", &a.sin_addr);
		ok = ::bind(fd, reinterpret_cast<sockaddr*>(&a), sizeof(a)) == 0;
	}
	~RawSock() { if (fd >= 0) ::close(fd); }
	void sendTo(uint16_t port, const std::vector<uint8_t>& p) {
		sockaddr_in a{};
		a.sin_family = AF_INET;
		a.sin_port = htons(port);
		::inet_pton(AF_INET, "127.0.0.1", &a.sin_addr);
		::sendto(fd, p.data(), p.size(), 0, reinterpret_cast<sockaddr*>(&a), sizeof(a));
	}
	int recv(uint8_t* buf, int cap) { return static_cast<int>(::recv(fd, buf, cap, 0)); }
	int fd = -1;
	bool ok = false;
};

int countLines(const std::string& text, const char* needle) {
	int n = 0;
	for (size_t at = text.find(needle); at != std::string::npos; at = text.find(needle, at + 1)) ++n;
	return n;
}

uint64_t tidOf(const uint8_t* buf) {
	uint64_t tid = 0;
	for (int i = 4; i < 12; ++i) tid = (tid << 8) | buf[i];
	return tid;
}

// A heartbeat command towards a fake channel, and the peer object it records.
CCCommand::CommandRef startTo(const PeerEnd& end, uint16_t port, uint64_t intervalMs, uint64_t timeoutMs) {
	return CCCommand::startHeartbeat(MessageRouter::udpPeer(end.channel, "127.0.0.1", port),
	                                 {intervalMs, timeoutMs});
}
}  // namespace

TEST(heartbeat_reply_carries_own_id) {
	Session s;
	auto end = addEnd();
	deliver(*end, packet(MSG_HEARTBEAT_ID, 0x1234, idValue(111)), CCTransport::udpAddress("127.0.0.1", 5000));
	REQUIRE(end->sent.load() == 1);
	const auto rsp = end->lastSent();
	REQUIRE(rsp.size() == 18);
	CHECK(rsp[0] == 0x20 && rsp[1] == 0x01);
	CHECK(tidOf(rsp.data()) == 0x1234);
	CHECK(idOf(rsp.data()) == kOwnId);
	REQUIRE(RemotePeerMgmt::find(111).has_value());
}

TEST(heartbeat_bad_value_dropped) {
	Session s;
	auto end = addEnd();
	const uint64_t from = CCTransport::udpAddress("127.0.0.1", 5000);
	const uint64_t before = MessageRouter::stats().droppedBadMessage;
	deliver(*end, packet(MSG_HEARTBEAT_ID, 1, {}), from);
	deliver(*end, packet(MSG_HEARTBEAT_ID, 2, {0, 0, 1}), from);
	deliver(*end, packet(MSG_HEARTBEAT_ID, 3, {0, 0, 0, 1, 2}), from);
	deliver(*end, packet(MSG_HEARTBEAT_ID, 4, idValue(0)), from);
	CHECK(MessageRouter::stats().droppedBadMessage == before + 4);
	CHECK(end->sent.load() == 0);
	CHECK(RemotePeerMgmt::listOnline().empty());
	// UDP source port 0 cannot be answered: the sender is not listed.
	deliver(*end, packet(MSG_HEARTBEAT_ID, 5, idValue(9)), CCTransport::udpAddress("127.0.0.1", 0));
	CHECK(end->sent.load() == 0);
	CHECK(RemotePeerMgmt::listOnline().empty());
}

TEST(heartbeat_both_sides_list_each_other) {
	Session s;
	const uint16_t modulePort = testPort(39071);
	const uint32_t ch = MessageRouter::openUdp("127.0.0.1", modulePort);
	REQUIRE(ch != 0);
	RawSock first(testPort(39072));
	RawSock second(testPort(39073));
	REQUIRE(first.ok && second.ok);
	uint8_t buf[64];
	first.sendTo(modulePort, packet(MSG_HEARTBEAT_ID, 42, idValue(111)));
	REQUIRE(first.recv(buf, sizeof(buf)) == 18);
	CHECK(buf[0] == 0x20 && buf[1] == 0x01);
	CHECK(idOf(buf) == kOwnId);

	const CCPeer::PeerPtr target = MessageRouter::udpPeer(ch, "127.0.0.1", testPort(39073));
	const auto ref = CCCommand::startHeartbeat(target, {60000, 2000});
	REQUIRE(ref.valid());
	REQUIRE(second.recv(buf, sizeof(buf)) == 18);
	CHECK(idOf(buf) == kOwnId);
	second.sendTo(modulePort, packet(MSG_HEARTBEAT_REPLY_ID, tidOf(buf), idValue(222)));
	REQUIRE(waitUntil([] { return RemotePeerMgmt::find(222).has_value(); }));
	const auto a = RemotePeerMgmt::find(111);
	const auto b = RemotePeerMgmt::find(222);
	REQUIRE(a && b);
	const CCPeer::PeerPtr firstSender = MessageRouter::udpPeer(ch, "127.0.0.1", testPort(39072));
	CHECK(a->peer->sameAddress(*firstSender));
	CHECK(b->peer->sameAddress(*target));
}

TEST(heartbeat_flood_random_ids_is_bounded) {
	Session s;
	auto end = addEnd();
	StdoutCapture cap;
	for (uint32_t i = 1; i <= 1000; ++i)
		deliver(*end, packet(MSG_HEARTBEAT_ID, i, idValue(i * 7919u)),
			CCTransport::udpAddress("127.0.0.1", static_cast<uint16_t>(1000 + i)));
	const std::string out = cap.stop();
	CHECK(RemotePeerMgmt::listOnline().size() == 256);
	CHECK(end->sent.load() == 1000);
	CHECK(countLines(out, "list is full") <= 2);
	CHECK(countLines(out, " joined,") <= 2);
}

TEST(heartbeat_flood_one_address_log_bounded) {
	Session s;
	auto end = addEnd();
	const uint64_t from = CCTransport::udpAddress("127.0.0.1", 5000);
	StdoutCapture cap;
	for (uint32_t i = 1; i <= 1000; ++i) deliver(*end, packet(MSG_HEARTBEAT_ID, i, idValue(i)), from);
	const std::string out = cap.stop();
	const auto list = RemotePeerMgmt::listOnline();
	REQUIRE(list.size() == 1);
	CHECK(list[0].peer->peerId() == 1000);
	CHECK(end->sent.load() == 1000);
	CHECK(countLines(out, " joined,") <= 2);
	CHECK(countLines(out, " replaced peer ") <= 2);
}

TEST(heartbeat_fifo_without_address_ignored) {
	Session s;
	auto end = addEnd(CCPeer::PeerType::Fifo);
	deliver(*end, packet(MSG_HEARTBEAT_ID, 1, idValue(5)), 0);
	CHECK(end->sent.load() == 0);
	CHECK(RemotePeerMgmt::listOnline().empty());
	const uint64_t addr = CCTransport::fifoAddress(testFifoPath("peer_hb"));
	REQUIRE(addr != 0);
	deliver(*end, packet(MSG_HEARTBEAT_ID, 2, idValue(5)), addr);
	CHECK(end->sent.load() == 1);
	const auto row = RemotePeerMgmt::find(5);
	REQUIRE(row.has_value());
	CHECK(row->peer->type() == CCPeer::PeerType::Fifo);
}

TEST(heartbeat_period_shorter_than_timeout_keeps_beating) {
	Session s;
	auto end = addEnd();   // silent
	REQUIRE(startTo(*end, 5000, 50, 500).valid());
	CHECK(waitUntil([&] { return end->sent.load() >= 5; }, 2000));
}

TEST(heartbeat_lost_peer_expires_and_returns) {
	Session s(100);        // expires after 300 ms without a reply
	auto end = addEnd();
	end->answerAs = 222;
	REQUIRE(startTo(*end, 5000, 50, 500).valid());
	REQUIRE(waitUntil([] { return RemotePeerMgmt::find(222).has_value(); }));
	end->drop = true;
	REQUIRE(waitUntil([] { return !RemotePeerMgmt::find(222).has_value(); }));
	end->drop = false;
	CHECK(waitUntil([] { return RemotePeerMgmt::find(222).has_value(); }));
}

TEST(stop_heartbeat_stops_sending) {
	Session s;
	auto end = addEnd();
	const auto ref = startTo(*end, 5000, 20, 30);
	REQUIRE(ref.valid());
	REQUIRE(waitUntil([&] { return end->sent.load() >= 2; }));
	CHECK(CCCommand::stopHeartbeat(ref));
	std::this_thread::sleep_for(std::chrono::milliseconds(100));
	const int after = end->sent.load();
	std::this_thread::sleep_for(std::chrono::milliseconds(100));
	CHECK(end->sent.load() == after);
	CHECK(!CCCommand::stopHeartbeat(CCCommand::CommandRef{}));
}

TEST(heartbeat_send_failure_keeps_beating) {
	Session s;
	auto end = addEnd();
	end->fail = true;
	REQUIRE(startTo(*end, 5000, 20, 30).valid());
	CHECK(waitUntil([&] { return end->sent.load() >= 4; }));
	CHECK(RemotePeerMgmt::listOnline().empty());
}

TEST(heartbeat_shutdown_is_clean) {
	Session s;
	auto end = addEnd();
	end->answerAs = 222;
	for (int i = 0; i < 20; ++i)
		REQUIRE(startTo(*end, static_cast<uint16_t>(5000 + i), 10, 100).valid());
	CHECK(waitUntil([&] { return end->sent.load() >= 40; }));
	// Session stops everything while the commands are beating.
}

TEST(heartbeat_wrong_reply_id_ignored) {
	Session s;
	auto end = addEnd();
	end->answerAs = 222;
	end->replyId = 0x2005;
	REQUIRE(startTo(*end, 5000, 20, 500).valid());
	CHECK(waitUntil([&] { return end->sent.load() >= 4; }));
	CHECK(RemotePeerMgmt::listOnline().empty());
}

TEST(heartbeat_start_and_open_refusals) {
	// Module not loaded: no command, whatever the destination.
	const CCPeer::PeerPtr somewhere = MessageRouter::udpPeer(1, "127.0.0.1", 5000);
	REQUIRE(somewhere != nullptr);
	CHECK(!CCCommand::startHeartbeat(somewhere).valid());
	{
		Session s;
		CHECK(!CCCommand::startHeartbeat(CCPeer::PeerPtr()).valid());
		// A peer that cannot be sent to (port 0).
		const CCPeer::PeerPtr noPort = MessageRouter::udpPeer(1, "127.0.0.1", 0);
		REQUIRE(noPort != nullptr);
		CHECK(!CCCommand::startHeartbeat(noPort).valid());
	}

	struct OtherKindEndpoint : CCTransport::IEndpoint {
		bool open(CCTransport::RxCallback) override { return true; }
		int sendTo(const uint8_t*, int len, uint64_t) override { return len; }
		void close() override {}
		const char* kind() const override { return "tcp"; }
	};
	MessageRouter::Reset();
	CHECK(MessageRouter::openEndpoint(std::make_unique<OtherKindEndpoint>()) == 0);
	MessageRouter::Reset();

	const CCMessage::HeartbeatMsg hb(MSG_HEARTBEAT_ID, 5);
	uint8_t buf[18] = {0};
	CHECK(hb.encode(buf, 17) == -1);
	CHECK(buf[0] == 0 && buf[1] == 0);   // nothing written
	CHECK(hb.encode(buf, 18) == 18);
}
