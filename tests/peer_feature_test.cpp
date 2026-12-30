#include "testlib.h"
#include "test_helpers.h"

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <memory>
#include <string>

#include "message/FwVersion.h"
#include "message/HeartbeatMsg.h"
#include "messaging/MessageRouter.h"
#include "messaging/PeerFeature.h"
#include "messaging/PeerIni.h"
#include "peermgmt/LocalPeerMgmt.h"
#include "peermgmt/PeerMgmt.h"
#include "peermgmt/RemotePeerMgmt.h"
#include "peermgmt/UdpPeer.h"
#include "transport/PeerAddress.h"

// loadPeerMgmt and the [peer] section.

namespace {
using CCMessaging::MessageRouter;
using CCMessaging::PeerConfig;
using CCMessaging::LoadResult;
using CCPeer::LocalPeerMgmt;

struct Clean {
	Clean() { reset(); MessageRouter::Init(); }
	~Clean() { reset(); }
	static void reset() {
		CCMessaging::unloadPeerMgmt();
		CCPeer::PeerMgmt::Reset();
		MessageRouter::Reset();
	}
};

struct CountChannel : CCMessaging::IChannel {
	CCPeer::PeerType peerType() const override { return CCPeer::PeerType::Udp; }
	int sendBytes(const uint8_t*, int len, uint64_t) override { ++sent; return len; }
	int sent = 0;
};

void beat(uint32_t channel) {
	CCMessage::HeartbeatMsg hb(MSG_HEARTBEAT_ID, 5);
	uint8_t buf[32];
	const int n = hb.encode(buf, sizeof(buf));
	MessageRouter::onReceive(channel, buf, n, CCTransport::udpAddress("127.0.0.1", 5000));
}

bool read(const std::string& body, PeerConfig& cfg) {
	const std::string path = testScratchDir() + "peer.ini";
	FILE* f = std::fopen(path.c_str(), "w");
	if (f == nullptr) return false;
	std::fputs(body.c_str(), f);
	std::fclose(f);
	return CCMessaging::readPeerIni(path, cfg);
}
}  // namespace

TEST(peer_ini_values_checked) {
	Clean clean;
	PeerConfig cfg;
	CHECK(read("[log]\nenabled = false\n", cfg));
	CHECK(cfg.peerId == 0 && cfg.fwVersion == 0 && cfg.module.periodMs == 5000 && cfg.module.maxPeers == 256);
	CHECK(read("[peer]\npeer_id = 4294967295\nheartbeat_period_s = 3\nmax_peers = 4096\nfw_version = 1.2.3\n", cfg));
	CHECK(cfg.peerId == 4294967295u && cfg.module.periodMs == 3000 && cfg.module.maxPeers == 4096);
	CHECK(cfg.fwVersion == CCMessage::fwVersion(1, 2, 3));

	const char* bad[] = {
		"peer_id = 0", "peer_id = abc", "peer_id = 4294967296", "peer_id = -1",
		"heartbeat_period_s = 0", "heartbeat_period_s = 2", "heartbeat_period_s = 3601", "heartbeat_period_s = x",
		"max_peers = 0", "max_peers = 4097", "max_peers = x",
		"fw_version = 1.2", "fw_version = 256.0.0",
	};
	for (const char* line : bad) {
		PeerConfig kept;
		kept.peerId = 9;
		// A good key read before the bad one must not be taken either. Keys are visited in
		// alphabetical order, so the good key is fw_version (first of all), except when the bad
		// line is fw_version itself: nothing sorts before it.
		const bool badFw = std::strncmp(line, "fw_version", 10) == 0;
		const std::string good = badFw ? "peer_id = 7" : "fw_version = 1.2.3";
		CHECK(!read("[peer]\n" + good + "\n" + line + "\n", kept));
		CHECK(kept.peerId == 9 && kept.module.periodMs == 5000 && kept.module.maxPeers == 256 && kept.fwVersion == 0);
	}

	PeerConfig tooShort;
	tooShort.module.periodMs = 2000;
	CHECK(CCMessaging::loadPeerMgmt(tooShort) == LoadResult::kFailed);
	CHECK(LocalPeerMgmt::peerId() == 0);
	CHECK(CCMessaging::loadPeerMgmt(PeerConfig{}) == LoadResult::kOn);
	const uint32_t id = LocalPeerMgmt::peerId();
	CHECK(id != 0);
	CHECK(CCMessaging::loadPeerMgmt(PeerConfig{}) == LoadResult::kFailed);
	CHECK(LocalPeerMgmt::peerId() == id);
}

TEST(peer_load_failure_leaves_nothing) {
	Clean clean;
	auto end = std::make_shared<CountChannel>();
	const uint32_t ch = MessageRouter::addChannel(end);
	PeerConfig bad;
	bad.module.maxPeers = 0;
	CHECK(CCMessaging::loadPeerMgmt(bad) == LoadResult::kFailed);
	CHECK(LocalPeerMgmt::peerId() == 0);
	beat(ch);
	CHECK(end->sent == 0);
	CHECK(CCMessaging::loadPeerMgmt(PeerConfig{}) == LoadResult::kOn);
	beat(ch);
	CHECK(end->sent == 1);

	// The handler stays registered: it answers nothing once the module is stopped or unloaded.
	CCMessaging::stopPeerMgmt();
	beat(ch);
	CHECK(end->sent == 1);
	CCMessaging::unloadPeerMgmt();
	beat(ch);
	CHECK(end->sent == 1);

	// A module someone else turned on stays on.
	REQUIRE(CCPeer::PeerMgmt::Init(CCPeer::PeerMgmtConfig{}));
	CHECK(CCMessaging::loadPeerMgmt(PeerConfig{}) == LoadResult::kFailed);
	auto peer = std::make_shared<CCPeer::UdpPeer>(ch);
	REQUIRE(peer->setAddress("127.0.0.1"));
	peer->setPort(5001);
	CHECK(CCPeer::RemotePeerMgmt::heartbeatSeen(6, peer) == CCPeer::SeenResult::Added);
}
