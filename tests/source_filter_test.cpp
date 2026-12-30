#include "testlib.h"
#include "test_helpers.h"

#include <atomic>
#include <cstdint>
#include <memory>
#include <thread>
#include <utility>
#include <vector>
#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>

#include "messaging/MessageRouter.h"
#include "transport/PeerAddress.h"

using CCMessaging::MessageRouter;
using CCMessaging::SourceFilter;
using CCMessaging::SourceFilterMode;

namespace {
constexpr uint16_t kRequestId = 0x1002;

struct RouterSession {
	RouterSession() {
		MessageRouter::Reset();
		MessageRouter::Init();
	}
	~RouterSession() { MessageRouter::Reset(); }
	RouterSession(const RouterSession&) = delete;
	RouterSession& operator=(const RouterSession&) = delete;
};

std::vector<uint8_t> requestPacket() {
	TestIpMsg msg(kRequestId);
	std::vector<uint8_t> buf(CCMessage::kMsgHeaderSize);
	msg.encode(buf.data(), static_cast<uint16_t>(buf.size()));
	CCMessage::stampWireLengthAndSeq(buf.data(), static_cast<int>(buf.size()));
	return buf;
}

// Declare before the RouterSession: handlers and endpoints use it until Reset().
struct Wire {
	std::atomic<int> hits{0};
	CCTransport::RxCallback deliver;
	std::vector<uint64_t> duringOpen;   // source addresses delivered inside open()

	void listen() {
		MessageRouter::registerMessage(kRequestId, [] { return std::make_unique<TestIpMsg>(); });
		MessageRouter::registerHandler(kRequestId,
			[this](std::unique_ptr<CCMessage::IMessage>, CCPeer::PeerPtr) { hits++; });
	}
	void packet(uint64_t from) {
		const std::vector<uint8_t> p = requestPacket();
		deliver(p.data(), static_cast<int>(p.size()), from);
	}
	// On its own thread, as a receive thread: the router callback marks the thread it runs on.
	void inject(const char* ip, uint16_t port) {
		std::thread t([&] { packet(CCTransport::udpAddress(ip, port)); });
		t.join();
	}
};

// Stands in for a UDP socket, so that a test chooses the source address.
class FakeEndpoint : public CCTransport::IEndpoint {
	public:
		explicit FakeEndpoint(Wire& wire, const char* kind = "udp") : mWire(wire), mKind(kind) {}
		bool open(CCTransport::RxCallback cb) override {
			mWire.deliver = std::move(cb);
			for (uint64_t from : mWire.duringOpen) mWire.packet(from);
			return true;
		}
		int sendTo(const uint8_t*, int len, uint64_t) override { return len; }
		void close() override {}
		const char* kind() const override { return mKind; }
	private:
		Wire& mWire;
		const char* mKind;
};

SourceFilter allowList(std::vector<CCMessaging::AllowedSource> allowed) {
	SourceFilter f;
	f.mode = SourceFilterMode::kAllowList;
	f.allowed = std::move(allowed);
	return f;
}

uint32_t openFake(Wire& wire, const SourceFilter& filter) {
	return MessageRouter::openEndpoint(std::make_unique<FakeEndpoint>(wire), filter);
}

bool sendUdp(uint16_t port) {
	const std::vector<uint8_t> p = requestPacket();
	int fd = socket(AF_INET, SOCK_DGRAM, 0);
	if (fd < 0) return false;
	sockaddr_in to{};
	to.sin_family = AF_INET;
	to.sin_port = htons(port);
	to.sin_addr.s_addr = inet_addr("127.0.0.1");
	const ssize_t r = sendto(fd, p.data(), p.size(), 0, reinterpret_cast<sockaddr*>(&to), sizeof(to));
	close(fd);
	return r == static_cast<ssize_t>(p.size());
}
}

TEST(filter_allow_all_unchanged) {
	Wire udp;
	Wire fake;
	RouterSession router;
	udp.listen();

	const uint32_t ch = MessageRouter::openUdp("127.0.0.1", testPort(39041));
	REQUIRE(ch != 0);
	REQUIRE(sendUdp(testPort(39041)));
	CHECK(waitUntil([&] { return udp.hits.load() == 1; }, 2000));

	// The other forms without a filter: any source gets through.
	const uint32_t plain = MessageRouter::openEndpoint(std::make_unique<FakeEndpoint>(fake));
	REQUIRE(plain != 0);
	fake.inject("192.0.2.1", 9);
	CHECK(udp.hits.load() == 2);
	CHECK(MessageRouter::stats().droppedSource == 0);

	// A channel without a list has nothing to add to or remove from.
	CHECK(!MessageRouter::addAllowedSource(ch, "127.0.0.1", 0));
	CHECK(!MessageRouter::removeAllowedSource(plain, "192.0.2.1", 9));
	CHECK(!MessageRouter::addAllowedSource(plain + 100, "127.0.0.1", 0));
}

TEST(filter_empty_list_drops_all) {
	Wire wire;
	RouterSession router;
	wire.listen();

	REQUIRE(openFake(wire, allowList({})) != 0);
	wire.inject("127.0.0.1", 3400);
	wire.inject("192.0.2.1", 3388);
	CHECK(MessageRouter::stats().droppedSource == 2);
	CHECK(wire.hits.load() == 0);

	// The same on a real socket.
	REQUIRE(MessageRouter::openUdp("127.0.0.1", testPort(39042), allowList({})) != 0);
	REQUIRE(sendUdp(testPort(39042)));
	CHECK(waitUntil([&] { return MessageRouter::stats().droppedSource == 3; }, 2000));
	CHECK(wire.hits.load() == 0);

	// Rejected before the bytes are looked at.
	std::thread t([&] {
		const uint8_t junk[3] = {1, 2, 3};
		wire.deliver(junk, 3, CCTransport::udpAddress("192.0.2.1", 1));
	});
	t.join();
	CHECK(MessageRouter::stats().droppedShort == 0);
}

TEST(filter_ip_and_port) {
	Wire wire;
	RouterSession router;
	wire.listen();

	REQUIRE(openFake(wire, allowList({{"192.0.2.1", 3388}, {"192.0.2.2", 0}})) != 0);
	wire.inject("192.0.2.1", 3388);
	CHECK(wire.hits.load() == 1);
	wire.inject("192.0.2.1", 3389);      // right address, other port
	wire.inject("192.0.2.3", 3388);      // right port, other address
	CHECK(wire.hits.load() == 1);
	CHECK(MessageRouter::stats().droppedSource == 2);
	wire.inject("192.0.2.2", 1);
	wire.inject("192.0.2.2", 65535);
	CHECK(wire.hits.load() == 3);
	CHECK(MessageRouter::stats().droppedSource == 2);

	// A bad entry, or a list on a FIFO: nothing is opened.
	CHECK(openFake(wire, allowList({{"localhost", 0}})) == 0);
	CHECK(openFake(wire, allowList({{"0.0.0.0", 3388}})) == 0);
	CHECK(MessageRouter::openUdp("127.0.0.1", testPort(39043), allowList({{"1.2.3", 0}})) == 0);
	CHECK(MessageRouter::openEndpoint(std::make_unique<FakeEndpoint>(wire, "fifo"), allowList({})) == 0);
	CHECK(MessageRouter::openUdp(nullptr, testPort(39043), allowList({})) == 0);
}

TEST(filter_counted_remove) {
	Wire wire;
	RouterSession router;
	wire.listen();

	const uint32_t ch = openFake(wire, allowList({}));
	REQUIRE(ch != 0);
	REQUIRE(MessageRouter::addAllowedSource(ch, "192.0.2.1", 3388));
	REQUIRE(MessageRouter::addAllowedSource(ch, "192.0.2.1", 3388));
	REQUIRE(MessageRouter::removeAllowedSource(ch, "192.0.2.1", 3388));
	wire.inject("192.0.2.1", 3388);
	CHECK(wire.hits.load() == 1);
	REQUIRE(MessageRouter::removeAllowedSource(ch, "192.0.2.1", 3388));
	wire.inject("192.0.2.1", 3388);
	CHECK(wire.hits.load() == 1);
	CHECK(MessageRouter::stats().droppedSource == 1);
	CHECK(!MessageRouter::removeAllowedSource(ch, "192.0.2.1", 3388));

	CHECK(!MessageRouter::addAllowedSource(ch, nullptr, 1));
	CHECK(!MessageRouter::addAllowedSource(ch, "host", 1));
	CHECK(!MessageRouter::addAllowedSource(ch, "0.0.0.0", 1));
	CHECK(!MessageRouter::removeAllowedSource(ch, nullptr, 1));
}

TEST(filter_active_before_open) {
	Wire wire;
	RouterSession router;
	wire.listen();
	wire.duringOpen = {CCTransport::udpAddress("192.0.2.9", 3388), CCTransport::udpAddress("192.0.2.1", 3388)};

	uint32_t ch = 0;
	std::thread t([&] { ch = openFake(wire, allowList({{"192.0.2.1", 3388}})); });
	t.join();
	REQUIRE(ch != 0);
	CHECK(wire.hits.load() == 1);
	CHECK(MessageRouter::stats().droppedSource == 1);
}

TEST(filter_add_remove_race) {
	Wire wire;
	RouterSession router;
	wire.listen();

	const uint32_t ch = openFake(wire, allowList({{"192.0.2.2", 0}}));
	REQUIRE(ch != 0);
	constexpr int kRounds = 2000;
	const uint64_t changing = CCTransport::udpAddress("192.0.2.1", 3388);
	const uint64_t fixed = CCTransport::udpAddress("192.0.2.2", 3388);
	std::thread receiver([&] {
		for (int i = 0; i < kRounds; ++i) {
			wire.packet(changing);
			wire.packet(fixed);
		}
	});
	int failed = 0;
	for (int i = 0; i < kRounds; ++i) {
		if (!MessageRouter::addAllowedSource(ch, "192.0.2.1", 3388)) ++failed;
		if (!MessageRouter::removeAllowedSource(ch, "192.0.2.1", 3388)) ++failed;
	}
	receiver.join();
	CHECK(failed == 0);
	const int hits = wire.hits.load();
	CHECK(hits >= kRounds);
	CHECK(static_cast<uint64_t>(hits) + MessageRouter::stats().droppedSource == 2u * kRounds);
}
