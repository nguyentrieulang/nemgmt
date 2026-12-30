// PeerMgmt module (LLD-peermgmt-module.md 4.4, 4.5): local info, list of online peers, checker thread.
// No sockets: the peers are only address objects.
#include <atomic>
#include <chrono>
#include <memory>
#include <string>
#include <thread>
#include <vector>

#include "testlib.h"
#include "../platform/peermgmt/LocalPeerMgmt.h"
#include "../platform/peermgmt/PeerMgmt.h"
#include "../platform/peermgmt/UdpPeer.h"

using CCPeer::LocalPeerInfo;
using CCPeer::LocalPeerMgmt;
using CCPeer::PeerMgmt;
using CCPeer::PeerMgmtConfig;
using CCPeer::PeerPtr;
using CCPeer::RemotePeerMgmt;
using CCPeer::SeenResult;
using CCPeer::UdpPeer;

namespace {
	// Every case starts and ends with an empty module, also when a REQUIRE fails.
	struct CleanPeerMgmt {
		CleanPeerMgmt() { PeerMgmt::Reset(); }
		~CleanPeerMgmt() { PeerMgmt::Reset(); }
	};

	PeerPtr udp(uint16_t port) {
		auto peer = std::make_shared<UdpPeer>(1);
		if (!peer->setAddress("127.0.0.1")) return PeerPtr();   // cannot happen; cases would see Ignored
		peer->setPort(port);
		return peer;
	}

	PeerMgmtConfig config(uint32_t periodMs, uint32_t checkMs, size_t maxPeers = 256) {
		PeerMgmtConfig cfg;
		cfg.periodMs = periodMs;
		cfg.checkMs = checkMs;
		cfg.maxPeers = maxPeers;
		return cfg;
	}

	// true: the rows are in ascending peer_id order and no two have the same address.
	bool listIsConsistent(const std::vector<CCPeer::RemotePeer>& rows) {
		for (size_t i = 0; i < rows.size(); ++i) {
			if (i > 0 && rows[i - 1].peer->peerId() >= rows[i].peer->peerId()) return false;
			for (size_t j = i + 1; j < rows.size(); ++j) {
				if (rows[i].peer->sameAddress(*rows[j].peer)) return false;
			}
		}
		return true;
	}
}

TEST(peer_first_heartbeat_adds_online) {
	CleanPeerMgmt clean;
	const PeerPtr a = udp(1001);
	CHECK(RemotePeerMgmt::heartbeatSeen(11, a) == SeenResult::Ignored);   // not initialised
	REQUIRE(PeerMgmt::Init(config(5000, 60000)));
	CHECK(RemotePeerMgmt::listOnline().empty());
	CHECK(RemotePeerMgmt::heartbeatSeen(0, a) == SeenResult::Ignored);
	CHECK(RemotePeerMgmt::heartbeatSeen(11, PeerPtr()) == SeenResult::Ignored);
	CHECK(RemotePeerMgmt::heartbeatSeen(11, std::make_shared<UdpPeer>(1)) == SeenResult::Ignored);
	CHECK(RemotePeerMgmt::listOnline().empty());

	CHECK(RemotePeerMgmt::heartbeatSeen(11, a) == SeenResult::Added);
	const auto first = RemotePeerMgmt::find(11);
	REQUIRE(first.has_value());
	CHECK(first->peer->peerId() == 11);
	CHECK(first->peer->sameAddress(*a));

	std::this_thread::sleep_for(std::chrono::milliseconds(20));
	CHECK(RemotePeerMgmt::heartbeatSeen(11, udp(1001)) == SeenResult::Refreshed);
	const auto second = RemotePeerMgmt::find(11);
	REQUIRE(second.has_value());
	CHECK(second->peer.get() == first->peer.get());                       // no new object
	CHECK(second->lastHeartbeat > first->lastHeartbeat);

	const auto byAddress = RemotePeerMgmt::findByAddress(*a);             // a has no peer_id
	REQUIRE(byAddress.has_value());
	CHECK(byAddress->peer->peerId() == 11);
	CHECK(!RemotePeerMgmt::findByAddress(*udp(1002)).has_value());
	CHECK(!RemotePeerMgmt::findByAddress(UdpPeer(1)).has_value());
	CHECK(!RemotePeerMgmt::find(12).has_value());
	CHECK(RemotePeerMgmt::listOnline().size() == 1);
}

TEST(peer_same_id_new_address_updates_row) {
	CleanPeerMgmt clean;
	REQUIRE(PeerMgmt::Init(config(5000, 60000)));
	const PeerPtr oldAddress = udp(1001);
	const PeerPtr newAddress = udp(1002);
	REQUIRE(RemotePeerMgmt::heartbeatSeen(11, oldAddress) == SeenResult::Added);
	const auto before = RemotePeerMgmt::find(11);
	REQUIRE(before.has_value());

	std::this_thread::sleep_for(std::chrono::milliseconds(20));
	CHECK(RemotePeerMgmt::heartbeatSeen(11, newAddress) == SeenResult::AddressChanged);
	const auto after = RemotePeerMgmt::find(11);
	REQUIRE(after.has_value());
	CHECK(RemotePeerMgmt::listOnline().size() == 1);
	CHECK(after->peer->sameAddress(*newAddress));
	CHECK(after->joinedAt == before->joinedAt);
	CHECK(after->lastHeartbeat > before->lastHeartbeat);
	CHECK(before->peer->sameAddress(*oldAddress));                       // the old copy is unchanged
	CHECK(!RemotePeerMgmt::findByAddress(*oldAddress).has_value());
}

TEST(peer_same_address_new_id_replaces_row) {
	CleanPeerMgmt clean;
	REQUIRE(PeerMgmt::Init(config(5000, 60000, 2)));
	const PeerPtr x = udp(1001);
	const PeerPtr y = udp(1002);
	REQUIRE(RemotePeerMgmt::heartbeatSeen(1, x) == SeenResult::Added);
	CHECK(RemotePeerMgmt::heartbeatSeen(2, x) == SeenResult::Added);
	CHECK(RemotePeerMgmt::listOnline().size() == 1);
	CHECK(!RemotePeerMgmt::find(1).has_value());
	REQUIRE(RemotePeerMgmt::find(2).has_value());

	// A full list still takes a new id at a known address.
	REQUIRE(RemotePeerMgmt::heartbeatSeen(3, y) == SeenResult::Added);
	CHECK(RemotePeerMgmt::heartbeatSeen(4, x) == SeenResult::Added);
	CHECK(RemotePeerMgmt::listOnline().size() == 2);
	CHECK(!RemotePeerMgmt::find(2).has_value());

	// A known id moves to the address of another row: that row goes away.
	CHECK(RemotePeerMgmt::heartbeatSeen(4, y) == SeenResult::AddressChanged);
	const auto rows = RemotePeerMgmt::listOnline();
	REQUIRE(rows.size() == 1);
	CHECK(rows[0].peer->peerId() == 4);
	CHECK(rows[0].peer->sameAddress(*y));
	CHECK(!RemotePeerMgmt::findByAddress(*x).has_value());
}

TEST(peer_expires_after_three_periods) {
	CleanPeerMgmt clean;
	REQUIRE(PeerMgmt::Init(config(1000, 60000, 4)));                      // the thread does not run
	const PeerPtr a = udp(1001);
	const PeerPtr c = udp(1003);
	REQUIRE(RemotePeerMgmt::heartbeatSeen(11, a) == SeenResult::Added);
	REQUIRE(RemotePeerMgmt::heartbeatSeen(12, udp(1002)) == SeenResult::Added);
	REQUIRE(RemotePeerMgmt::heartbeatSeen(13, c) == SeenResult::Added);
	REQUIRE(RemotePeerMgmt::heartbeatSeen(14, udp(1004)) == SeenResult::Added);
	const auto before = RemotePeerMgmt::find(11);
	const auto before12 = RemotePeerMgmt::find(12);
	const auto before14 = RemotePeerMgmt::find(14);
	REQUIRE(before.has_value());
	REQUIRE(before12.has_value());
	REQUIRE(before14.has_value());
	CHECK(RemotePeerMgmt::listOnline().size() == 4);

	REQUIRE(waitUntil([] { return RemotePeerMgmt::listOnline().empty(); }, 10000));
	CHECK(std::chrono::steady_clock::now() - before->lastHeartbeat > std::chrono::milliseconds(3000));
	CHECK(!RemotePeerMgmt::find(11).has_value());
	CHECK(!RemotePeerMgmt::findByAddress(*a).has_value());

	CHECK(RemotePeerMgmt::heartbeatSeen(11, a) == SeenResult::Added);
	const auto after = RemotePeerMgmt::find(11);
	REQUIRE(after.has_value());
	CHECK(after->joinedAt > before->joinedAt);

	// A new id at the address of an expired row.
	CHECK(RemotePeerMgmt::heartbeatSeen(30, c) == SeenResult::Added);
	CHECK(!RemotePeerMgmt::find(13).has_value());

	// An expired id comes back from a new address.
	CHECK(RemotePeerMgmt::heartbeatSeen(12, udp(1005)) == SeenResult::Added);
	const auto after12 = RemotePeerMgmt::find(12);
	REQUIRE(after12.has_value());
	CHECK(after12->joinedAt > before12->joinedAt);

	// An expired id comes back at the address of a row that is still online.
	CHECK(RemotePeerMgmt::heartbeatSeen(14, c) == SeenResult::Added);
	const auto after14 = RemotePeerMgmt::find(14);
	REQUIRE(after14.has_value());
	CHECK(after14->joinedAt > before14->joinedAt);
	CHECK(after14->peer->sameAddress(*c));
	CHECK(!RemotePeerMgmt::find(30).has_value());

	// Rows 13 and 30 are really gone: there is still a place in the list.
	CHECK(RemotePeerMgmt::heartbeatSeen(40, udp(1006)) == SeenResult::Added);
	CHECK(RemotePeerMgmt::listOnline().size() == 4);
}

TEST(peer_list_full_refuses_new_keeps_old) {
	CleanPeerMgmt clean;
	REQUIRE(PeerMgmt::Init(config(1000, 10, 2)));
	const PeerPtr a = udp(1001);
	const PeerPtr b = udp(1002);
	const PeerPtr c = udp(1003);
	REQUIRE(RemotePeerMgmt::heartbeatSeen(1, a) == SeenResult::Added);
	REQUIRE(RemotePeerMgmt::heartbeatSeen(2, b) == SeenResult::Added);
	CHECK(RemotePeerMgmt::heartbeatSeen(3, c) == SeenResult::Full);
	CHECK(RemotePeerMgmt::heartbeatSeen(1, a) == SeenResult::Refreshed);
	CHECK(RemotePeerMgmt::heartbeatSeen(2, b) == SeenResult::Refreshed);
	CHECK(!RemotePeerMgmt::find(3).has_value());

	// A full list still lets a known id move to a free address.
	const PeerPtr d = udp(1004);
	CHECK(RemotePeerMgmt::heartbeatSeen(1, d) == SeenResult::AddressChanged);
	const auto moved = RemotePeerMgmt::find(1);
	REQUIRE(moved.has_value());
	CHECK(moved->peer->sameAddress(*d));
	CHECK(RemotePeerMgmt::listOnline().size() == 2);

	// Expired rows keep their place until the thread removes them: Added proves it did.
	CHECK(waitUntil([&] { return RemotePeerMgmt::heartbeatSeen(3, c) == SeenResult::Added; }, 10000));
}

TEST(peer_mgmt_stop_wakes_thread) {
	CleanPeerMgmt clean;
	CHECK(!PeerMgmt::Init(config(0, 5000)));
	CHECK(!PeerMgmt::Init(config(5000, 0)));
	CHECK(!PeerMgmt::Init(config(3600001, 5000)));
	CHECK(!PeerMgmt::Init(config(5000, 5000, 0)));
	CHECK(!PeerMgmt::Init(config(5000, 5000, 4097)));

	REQUIRE(PeerMgmt::Init(config(5000, 60000)));
	CHECK(!PeerMgmt::Init(config(5000, 60000)));
	const PeerPtr a = udp(1001);
	REQUIRE(RemotePeerMgmt::heartbeatSeen(11, a) == SeenResult::Added);
	std::this_thread::sleep_for(std::chrono::milliseconds(50));          // let the thread go to sleep

	const auto start = std::chrono::steady_clock::now();
	PeerMgmt::Stop();
	CHECK(std::chrono::steady_clock::now() - start < std::chrono::seconds(2));
	PeerMgmt::Stop();

	CHECK(RemotePeerMgmt::heartbeatSeen(11, a) == SeenResult::Ignored);
	CHECK(RemotePeerMgmt::heartbeatSeen(12, udp(1002)) == SeenResult::Ignored);
	CHECK(RemotePeerMgmt::listOnline().size() == 1);
	CHECK(!PeerMgmt::Init(config(5000, 60000)));                          // Reset is needed first

	PeerMgmt::Reset();
	CHECK(RemotePeerMgmt::listOnline().empty());
	CHECK(RemotePeerMgmt::heartbeatSeen(11, a) == SeenResult::Ignored);
	REQUIRE(PeerMgmt::Init(config(5000, 60000)));
	CHECK(RemotePeerMgmt::heartbeatSeen(11, a) == SeenResult::Added);
}

TEST(peer_list_concurrent_access) {
	CleanPeerMgmt clean;
	REQUIRE(PeerMgmt::Init(config(5, 1, 4)));

	std::vector<PeerPtr> addresses;
	for (uint16_t i = 0; i < 6; ++i) addresses.push_back(udp(static_cast<uint16_t>(1001 + i)));

	std::atomic<bool> quit{false};
	std::atomic<bool> resetDone{false};
	std::atomic<uint32_t> seen{0};
	std::atomic<uint32_t> ignoredAfterReset{0};
	std::atomic<uint32_t> notIgnoredAfterReset{0};
	std::atomic<uint32_t> badLists{0};
	std::atomic<uint32_t> reads{0};

	std::vector<std::thread> threads;
	for (uint32_t t = 0; t < 4; ++t) {
		threads.emplace_back([&, t] {
			for (uint32_t i = t * 7; !quit.load(); ++i) {
				const bool after = resetDone.load();
				const SeenResult r = RemotePeerMgmt::heartbeatSeen(1 + (i % 8), addresses[(i / 3 + t) % 6]);
				++seen;
				if (!after) continue;
				if (r == SeenResult::Ignored) ++ignoredAfterReset;
				else ++notIgnoredAfterReset;
			}
		});
	}
	threads.emplace_back([&] {
		while (!quit.load()) {
			if (!listIsConsistent(RemotePeerMgmt::listOnline())) ++badLists;
			RemotePeerMgmt::find(1 + (reads.load() % 8));
			RemotePeerMgmt::findByAddress(*addresses[reads.load() % 6]);
			++reads;
		}
	});

	const bool ran = waitUntil([&] { return seen.load() > 2000 && reads.load() > 200; }, 20000);
	const bool consistent = listIsConsistent(RemotePeerMgmt::listOnline());
	PeerMgmt::Stop();
	PeerMgmt::Reset();
	resetDone = true;
	const bool ranAfter = waitUntil([&] { return ignoredAfterReset.load() > 100; }, 20000);
	const bool emptyWhileCalled = RemotePeerMgmt::listOnline().empty();
	quit = true;
	for (auto& thread : threads) thread.join();

	CHECK(ran);
	CHECK(consistent);
	CHECK(ranAfter);
	CHECK(emptyWhileCalled);
	CHECK(badLists.load() == 0);
	CHECK(notIgnoredAfterReset.load() == 0);
}

TEST(local_peer_loads_once) {
	CleanPeerMgmt clean;
	LocalPeerInfo info;
	CHECK(!LocalPeerMgmt::load(info));                                    // peer_id 0
	LocalPeerMgmt::setFwVersion(0x01020003);                              // not loaded: ignored
	CHECK(LocalPeerMgmt::peerId() == 0);
	CHECK(LocalPeerMgmt::info().fwVersion == 0);

	info.peerId = 7;
	info.fwVersion = 100;
	REQUIRE(LocalPeerMgmt::load(info));
	LocalPeerInfo other;
	other.peerId = 8;
	other.fwVersion = 200;
	CHECK(!LocalPeerMgmt::load(other));
	CHECK(LocalPeerMgmt::peerId() == 7);
	CHECK(LocalPeerMgmt::info().fwVersion == 100);

	LocalPeerMgmt::setFwVersion(101);
	CHECK(LocalPeerMgmt::info().fwVersion == 101);
	LocalPeerMgmt::setFwVersion(102);
	CHECK(LocalPeerMgmt::info().fwVersion == 102);
	CHECK(LocalPeerMgmt::peerId() == 7);

	PeerMgmt::Reset();
	CHECK(LocalPeerMgmt::peerId() == 0);
	CHECK(LocalPeerMgmt::load(other));
	CHECK(LocalPeerMgmt::peerId() == 8);
}
