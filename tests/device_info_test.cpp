#include "testlib.h"
#include "test_helpers.h"

#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>

#include <atomic>
#include <chrono>
#include <cstdint>
#include <cstring>
#include <memory>
#include <new>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>

#include "command/GetDeviceInfoCommand.h"
#include "message/FwVersion.h"
#include "message/GetDeviceInfoReply.h"
#include "message/GetDeviceInfoRequest.h"
#include "messaging/MessageRouter.h"
#include "messaging/PeerMessages.h"
#include "peermgmt/LocalPeerMgmt.h"
#include "peermgmt/PeerMgmt.h"
#include "peermgmt/RemotePeerMgmt.h"
#include "peermgmt/UdpPeer.h"

// getdeviceinfo 0x1401/0x2401 over the router, both commands. UDP ports 39090..39092.

namespace {
using CCCommand::DeviceInfo;
using CCCommand::DeviceInfoResult;
using CCCommand::GetDeviceInfoCommand;
using CCMessaging::MessageRouter;
using CCPeer::LocalPeerMgmt;
using CCPeer::PeerMgmt;
using CCPeer::RemotePeerMgmt;

constexpr uint64_t kTid = 0x0102030405060708ull;

// A router with the responders, one UDP endpoint and workers. PeerMgmt is left to the test.
struct Session {
	Session() {
		MessageRouter::Reset();
		PeerMgmt::Reset();
		MessageRouter::Init();
		CCMessaging::registerPeerResponders();
		CCWorker::WorkerManagement::Init(2);
		channel = MessageRouter::openUdp("127.0.0.1", testPort(39090));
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

	void load(uint32_t fwVersion) {
		PeerMgmt::Init(CCPeer::PeerMgmtConfig{});
		LocalPeerMgmt::load({77, fwVersion});
	}
	uint32_t channel = 0;
};

struct RawSock {
	explicit RawSock(uint16_t port) {
		fd = ::socket(AF_INET, SOCK_DGRAM, 0);
		setRecvTimeout(2000);
		sockaddr_in a = addr(port);
		ok = ::bind(fd, reinterpret_cast<sockaddr*>(&a), sizeof(a)) == 0;
	}
	~RawSock() { if (fd >= 0) ::close(fd); }
	static sockaddr_in addr(uint16_t port) {
		sockaddr_in a{};
		a.sin_family = AF_INET;
		a.sin_port = htons(port);
		::inet_pton(AF_INET, "127.0.0.1", &a.sin_addr);
		return a;
	}
	void setRecvTimeout(int ms) {
		timeval tv{ms / 1000, (ms % 1000) * 1000};
		::setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));
	}
	void sendTo(uint16_t port, const std::vector<uint8_t>& p) {
		sockaddr_in a = addr(port);
		::sendto(fd, p.data(), p.size(), 0, reinterpret_cast<sockaddr*>(&a), sizeof(a));
	}
	std::vector<uint8_t> recv() {
		uint8_t buf[2048];
		const ssize_t n = ::recv(fd, buf, sizeof(buf), 0);
		return n > 0 ? std::vector<uint8_t>(buf, buf + n) : std::vector<uint8_t>();
	}
	int fd = -1;
	bool ok = false;
};

std::vector<uint8_t> packet(uint16_t msgId, uint64_t tid, const std::string& value) {
	std::vector<uint8_t> out(CCMessage::kMsgHeaderSize + value.size(), 0);
	CCMessage::IIPBaseMessage hdr;
	hdr.setMsgID(msgId);
	hdr.setTID(tid);
	hdr.encode(out.data(), static_cast<uint16_t>(out.size()));
	CCMessage::stampWireLengthAndSeq(out.data(), static_cast<int>(out.size()));
	if (!value.empty()) std::memcpy(out.data() + CCMessage::kMsgHeaderSize, value.data(), value.size());
	return out;
}

uint64_t tidOf(const std::vector<uint8_t>& p) {
	uint64_t tid = 0;
	for (int i = 4; i < 12; ++i) tid = (tid << 8) | p[i];
	return tid;
}

// Asks over the raw socket; the VALUE of the reply, "<none>" if no valid reply came.
std::string ask(RawSock& sock) {
	sock.sendTo(testPort(39090), packet(MSG_GET_DEVICE_INFO_ID, kTid, ""));
	const std::vector<uint8_t> got = sock.recv();
	if (got.size() < CCMessage::kMsgHeaderSize || tidOf(got) != kTid
		|| ((got[0] << 8) | got[1]) != MSG_GET_DEVICE_INFO_REPLY_ID) return "<none>";
	return std::string(got.begin() + CCMessage::kMsgHeaderSize, got.end());
}

// What the callback got. Written on a worker, read after calls turns 1.
struct Answer {
	std::atomic<int> calls{0};
	std::atomic<DeviceInfoResult> result{DeviceInfoResult::Ok};
	std::atomic<uint32_t> fwVersion{0};
	GetDeviceInfoCommand::ResultCallback done() {
		return [this](DeviceInfoResult r, const DeviceInfo& info) {
			result = r;
			fwVersion = info.fwVersion;
			calls++;
		};
	}
};

bool askCommand(const CCPeer::PeerPtr& to, Answer& a, uint64_t timeoutMs) {
	return GetDeviceInfoCommand::create(to, a.done(), timeoutMs);
}
}  // namespace

TEST(device_info_round_trip) {
	Answer known, unknown, silentEnd;   // they outlive the workers
	Session s;
	REQUIRE(s.channel != 0);
	const uint32_t version = CCMessage::fwVersion(1, 2, 3);
	s.load(version);

	// A sender that never sent a heartbeat is answered, and is not listed by asking.
	RawSock sock(testPort(39091));
	REQUIRE(sock.ok);
	CHECK(ask(sock) == "{\"fwVersion\":\"1.2.3\"}");
	CHECK(RemotePeerMgmt::listOnline().empty());

	// Both commands: the request goes to the own endpoint.
	const CCPeer::PeerPtr self = testPeer(s.channel, testPort(39090));
	REQUIRE(askCommand(self, known, 2000));
	REQUIRE(waitUntil([&] { return known.calls.load() == 1; }));
	CHECK(known.result.load() == DeviceInfoResult::Ok);
	CHECK(known.fwVersion.load() == version);

	LocalPeerMgmt::setFwVersion(0);
	CHECK(ask(sock) == "{}");
	REQUIRE(askCommand(self, unknown, 2000));
	REQUIRE(waitUntil([&] { return unknown.calls.load() == 1; }));
	CHECK(unknown.result.load() == DeviceInfoResult::Ok);
	CHECK(unknown.fwVersion.load() == 0u);

	// The other end stays silent.
	RawSock silent(testPort(39092));
	REQUIRE(silent.ok);
	REQUIRE(askCommand(testPeer(s.channel, testPort(39092)), silentEnd, 200));
	REQUIRE(waitUntil([&] { return silentEnd.calls.load() == 1; }));
	CHECK(silentEnd.result.load() == DeviceInfoResult::Timeout);
}

TEST(device_info_silent_when_not_loaded) {
	Session s;
	REQUIRE(s.channel != 0);
	RawSock sock(testPort(39091));
	REQUIRE(sock.ok);

	sock.setRecvTimeout(300);
	CHECK(ask(sock) == "<none>");        // never loaded
	s.load(CCMessage::fwVersion(2, 0, 0));
	sock.setRecvTimeout(2000);
	CHECK(ask(sock) == "{\"fwVersion\":\"2.0.0\"}");
	PeerMgmt::Reset();                   // unloaded, the handler is still registered
	sock.setRecvTimeout(300);
	CHECK(ask(sock) == "<none>");
	// Silent because the responder stays quiet, not because the request had no handler.
	CHECK(MessageRouter::stats().droppedNoHandler == 0u);
}

TEST(device_info_command_bad_reply_and_send_failed) {
	Answer bad, noDestination;
	Session s;
	REQUIRE(s.channel != 0);
	RawSock other(testPort(39092));
	REQUIRE(other.ok);

	REQUIRE(askCommand(testPeer(s.channel, testPort(39092)), bad, 5000));
	const std::vector<uint8_t> req = other.recv();
	REQUIRE(req.size() == CCMessage::kMsgHeaderSize);
	other.sendTo(testPort(39090), packet(MSG_GET_DEVICE_INFO_REPLY_ID, tidOf(req), "[]"));
	REQUIRE(waitUntil([&] { return bad.calls.load() == 1; }));
	CHECK(bad.result.load() == DeviceInfoResult::BadReply);
	CHECK(bad.fwVersion.load() == 0u);

	REQUIRE(askCommand(CCPeer::PeerPtr{}, noDestination, 5000));
	REQUIRE(waitUntil([&] { return noDestination.calls.load() == 1; }));
	CHECK(noDestination.result.load() == DeviceInfoResult::SendFailed);
}

TEST(device_info_command_reply_of_another_class_and_port_zero) {
	Answer wrongClass, portZero;
	Session s;
	REQUIRE(s.channel != 0);
	RawSock other(testPort(39092));
	REQUIRE(other.ok);

	// A heartbeat reply with the TID of the question decodes, but is not a getdeviceinfo reply.
	REQUIRE(askCommand(testPeer(s.channel, testPort(39092)), wrongClass, 5000));
	const std::vector<uint8_t> req = other.recv();
	REQUIRE(req.size() == CCMessage::kMsgHeaderSize);
	other.sendTo(testPort(39090), packet(0x2001, tidOf(req), std::string("\0\0\0\5", 4)));
	REQUIRE(waitUntil([&] { return wrongClass.calls.load() == 1; }));
	CHECK(wrongClass.result.load() == DeviceInfoResult::BadReply);

	auto noPort = std::make_shared<CCPeer::UdpPeer>(s.channel);
	REQUIRE(noPort->setAddress("127.0.0.1"));
	REQUIRE(askCommand(noPort, portZero, 5000));
	REQUIRE(waitUntil([&] { return portZero.calls.load() == 1; }));
	CHECK(portZero.result.load() == DeviceInfoResult::SendFailed);
}

TEST(device_info_command_send_throws) {
	struct ThrowingSender : CCWorker::ISender {
		int send(const CCPeer::IPeer&, const CCMessage::IIPBaseMessage&) override {
			throw std::bad_alloc();
		}
	};
	Answer a;
	Session s;
	REQUIRE(s.channel != 0);
	CCWorker::WorkerManagement::SetSender(std::make_shared<ThrowingSender>());

	REQUIRE(askCommand(testPeer(s.channel, testPort(39092)), a, 5000));
	REQUIRE(waitUntil([&] { return a.calls.load() == 1; }));
	CHECK(a.result.load() == DeviceInfoResult::SendFailed);
	std::this_thread::sleep_for(std::chrono::milliseconds(100));
	CHECK(a.calls.load() == 1);
}

TEST(device_info_command_done_at_most_once) {
	Answer twice, late;
	Session s;
	REQUIRE(s.channel != 0);
	RawSock other(testPort(39092));
	REQUIRE(other.ok);
	const auto seen = [] {   // replies the router has finished with
		const auto st = MessageRouter::stats();
		return st.routedReplies + st.droppedUnknownTid;
	};

	// Two replies with the same TID.
	REQUIRE(askCommand(testPeer(s.channel, testPort(39092)), twice, 5000));
	std::vector<uint8_t> req = other.recv();
	REQUIRE(req.size() == CCMessage::kMsgHeaderSize);
	const std::vector<uint8_t> rsp = packet(MSG_GET_DEVICE_INFO_REPLY_ID, tidOf(req), "{}");
	other.sendTo(testPort(39090), rsp);
	other.sendTo(testPort(39090), rsp);
	REQUIRE(waitUntil([&] { return twice.calls.load() == 1 && seen() == 2; }));
	std::this_thread::sleep_for(std::chrono::milliseconds(100));
	CHECK(twice.calls.load() == 1);
	CHECK(twice.result.load() == DeviceInfoResult::Ok);

	// A reply that comes after the timeout.
	REQUIRE(askCommand(testPeer(s.channel, testPort(39092)), late, 100));
	req = other.recv();
	REQUIRE(req.size() == CCMessage::kMsgHeaderSize);
	REQUIRE(waitUntil([&] { return late.calls.load() == 1; }));
	other.sendTo(testPort(39090), packet(MSG_GET_DEVICE_INFO_REPLY_ID, tidOf(req), "{}"));
	REQUIRE(waitUntil([&] { return seen() == 3; }));
	std::this_thread::sleep_for(std::chrono::milliseconds(100));
	CHECK(late.calls.load() == 1);
	CHECK(late.result.load() == DeviceInfoResult::Timeout);
}

TEST(device_info_command_shutdown_and_throwing_done) {
	Answer pending, after[4];
	std::atomic<int> thrown{0};
	Session s;
	REQUIRE(s.channel != 0);
	s.load(CCMessage::fwVersion(1, 0, 0));
	const CCPeer::PeerPtr self = testPeer(s.channel, testPort(39090));

	// A callback that throws does not take the worker with it: both workers answer afterwards.
	for (int i = 0; i < 4; ++i) {
		REQUIRE(GetDeviceInfoCommand::create(self,
			GetDeviceInfoCommand::ResultCallback([&](DeviceInfoResult, const DeviceInfo&) {
				thrown++;
				throw std::runtime_error("done");
			}), 2000));
	}
	REQUIRE(waitUntil([&] { return thrown.load() == 4; }));
	for (auto& a : after) REQUIRE(askCommand(self, a, 2000));
	for (auto& a : after) {
		REQUIRE(waitUntil([&] { return a.calls.load() == 1; }));
		CHECK(a.result.load() == DeviceInfoResult::Ok);
	}

	// Shutdown while a question is open: the callback does not run.
	RawSock silent(testPort(39092));
	REQUIRE(silent.ok);
	REQUIRE(askCommand(testPeer(s.channel, testPort(39092)), pending, 5000));
	REQUIRE(silent.recv().size() == CCMessage::kMsgHeaderSize);
	MessageRouter::Stop();
	PeerMgmt::Stop();
	CCWorker::WorkerManagement::Shutdown();
	CHECK(pending.calls.load() == 0);
}
