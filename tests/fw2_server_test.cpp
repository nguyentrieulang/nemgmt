#include "testlib.h"
#include "test_helpers.h"

#include <arpa/inet.h>
#include <string.h>
#include <unistd.h>
#include <atomic>
#include <chrono>
#include <cstdio>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <set>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>

#include "command/FwResponderCommands.h"
#include "firmwaremgmt/FirmwareMgmt.h"
#include "firmwaremgmt/IFirmwareStore.h"
#include "message/FwMessages.h"
#include "message/FwVersion.h"
#include "messaging/FirmwareFeature.h"
#include "messaging/FirmwareIni.h"
#include "messaging/MessageRouter.h"
#include "messaging/PeerFeature.h"
#include "peermgmt/LocalPeerMgmt.h"
#include "peermgmt/RemotePeerMgmt.h"
#include "transport/PeerAddress.h"
#include "utils/crc32.h"

// The server side of the firmware update: the five commands, loadFirmware, apply and the notify.
// Requests enter through MessageRouter::onReceive; a channel records what the server sends.

namespace {
using CCCommand::kFwNotifyBatch;
using CCFirmware::FirmwareMgmt;
using CCFirmware::FwStoreResult;
using CCMessage::FwResult;
using CCMessaging::FirmwareConfig;
using CCMessaging::LoadResult;
using CCMessaging::MessageRouter;
using CCPeer::LocalPeerMgmt;

const uint32_t kOld = CCMessage::fwVersion(1, 0, 0), kNew = CCMessage::fwVersion(2, 0, 0);
const std::vector<uint8_t> kImage = { 1, 2, 3, 4, 5, 6, 7, 8, 9, 10 };   // blocks of 4, 4, 2
constexpr uint16_t kClientPort = 1001, kFirstPeerPort = 20000;
constexpr int kPeers = 40;                  // two notify batches
static_assert(kPeers > static_cast<int>(kFwNotifyBatch), "the test needs more than one batch");

enum class ApplyMode { Ok, Fail, Throw };

struct FakeStore : CCFirmware::IFirmwareStore {
	std::atomic<bool> holdApply{false};
	std::atomic<int> inApply{0}, applies{0}, discards{0};
	std::atomic<ApplyMode> applyMode{ApplyMode::Ok};

	FwStoreResult begin(uint32_t) override { return FwStoreResult::kOk; }
	FwStoreResult write(uint32_t, const uint8_t*, size_t) override { return FwStoreResult::kOk; }
	FwStoreResult verify(uint32_t, uint32_t, const std::atomic<bool>&) override { return FwStoreResult::kOk; }
	FwStoreResult apply(uint32_t) override {
		++inApply;
		waitUntil([this] { return !holdApply.load(); }, 10000);    // bounded: Shutdown waits for us
		++applies;
		if (applyMode == ApplyMode::Throw) throw std::runtime_error("apply");
		return applyMode == ApplyMode::Ok ? FwStoreResult::kOk : FwStoreResult::kIoError;
	}
	FwStoreResult discard() override { ++discards; return FwStoreResult::kOk; }
	uint32_t runningVersion() override { return kOld; }
};

struct Packet {
	uint64_t addr;
	std::vector<uint8_t> bytes;
	uint16_t msgId() const { uint16_t v; memcpy(&v, bytes.data(), sizeof(v)); return ntohs(v); }
};

struct CaptureChannel : CCMessaging::IChannel {
	std::mutex mtx;
	std::vector<Packet> sent;
	std::set<uint64_t> throwTo;                  // set before the send that has to fail
	std::function<void()> onFirstNotify;         // set before the apply request
	bool notified = false;

	CCPeer::PeerType peerType() const override { return CCPeer::PeerType::Udp; }
	int sendBytes(const uint8_t* buf, int len, uint64_t addr) override {
		Packet p{addr, std::vector<uint8_t>(buf, buf + len)};
		std::function<void()> hook;
		{
			std::lock_guard<std::mutex> g(mtx);
			if (throwTo.count(addr) != 0) throw std::runtime_error("send");
			if (p.msgId() == MSG_FW_APPLY_NOTIFY_ID && !notified) {
				notified = true;
				hook = onFirstNotify;
			}
		}
		if (hook) hook();                        // before the packet is visible to the test
		std::lock_guard<std::mutex> g(mtx);
		sent.push_back(std::move(p));
		return len;
	}
	std::vector<Packet> packets(uint16_t msgId) {
		std::lock_guard<std::mutex> g(mtx);
		std::vector<Packet> out;
		for (const Packet& p : sent) {
			if (p.msgId() == msgId) out.push_back(p);
		}
		return out;
	}
};

CCWorker::WorkerConfig workers(uint16_t number, size_t queueLimit = 10000, size_t poolThreads = 4) {
	CCWorker::WorkerConfig cfg;
	cfg.numberWorker = number;
	cfg.queueLimit = queueLimit;
	cfg.blockingThreads = poolThreads;
	return cfg;
}

// A server with PeerMgmt and the firmware update on a fake store, torn down in the order of an app.
struct Server {
	std::shared_ptr<FakeStore> store = std::make_shared<FakeStore>();
	std::shared_ptr<CaptureChannel> wire = std::make_shared<CaptureChannel>();
	uint32_t channel = 0;
	uint64_t tid = 0;
	bool stopped = false, ready = false;

	explicit Server(const CCWorker::WorkerConfig& cfg, FirmwareConfig fw = FirmwareConfig()) {
		CCWorker::WorkerManagement::Init(cfg);
		MessageRouter::Init();
		channel = MessageRouter::addChannel(wire);
		CCMessaging::PeerConfig peer;
		peer.peerId = 7;
		fw.store = store;
		ready = CCMessaging::loadPeerMgmt(peer) == LoadResult::kOn
			&& CCMessaging::loadFirmware(fw) == LoadResult::kOn;
	}
	void stop() {
		if (stopped) return;
		stopped = true;
		MessageRouter::Stop();
		CCMessaging::stopFirmware();
		CCMessaging::stopPeerMgmt();
		CCWorker::WorkerManagement::Shutdown();
	}
	~Server() {
		store->holdApply = false;
		stop();
		MessageRouter::Close();
		CCMessaging::unloadFirmware();
		CCMessaging::unloadPeerMgmt();
		MessageRouter::Reset();
	}

	static uint64_t address(uint16_t port) { return CCTransport::udpAddress("127.0.0.1", port); }

	void addPeers(int count) {
		for (int i = 0; i < count; ++i) {
			CCPeer::RemotePeerMgmt::heartbeatSeen(100 + i,
				MessageRouter::udpPeer(channel, "127.0.0.1", static_cast<uint16_t>(kFirstPeerPort + i)));
		}
	}

	// Sends msg from the client; returns its TID.
	uint64_t request(CCMessage::IIPBaseMessage& msg) {
		msg.setTID(++tid);
		uint8_t buf[MessageRouter::kMaxMsgSize];
		const int n = msg.encode(buf, sizeof(buf));
		if (n < 0) return 0;
		CCMessage::stampWireLengthAndSeq(buf, n);
		MessageRouter::onReceive(channel, buf, n, address(kClientPort));
		return tid;
	}

	// Waits for the reply with this TID and decodes it.
	template <class Reply>
	bool reply(uint64_t id, Reply& out, int timeoutMs = 3000) {
		const uint16_t msgId = Reply().getMsgID();
		return waitUntil([&] {
			for (Packet& p : wire->packets(msgId)) {
				if (out.decode(p.bytes.data(), static_cast<uint16_t>(p.bytes.size())) >= 0 && out.getTID() == id) {
					return true;
				}
			}
			return false;
		}, timeoutMs);
	}

	// Open, the three blocks and block 0. Returns the session, 0 on failure.
	uint64_t upload(uint32_t version = kNew) {
		CCMessage::FwUpdateRequest open;
		open.set(version, static_cast<uint32_t>(kImage.size()), CCUtils::crc32(kImage.data(), kImage.size()));
		CCMessage::FwUpdateReply opened;
		if (!reply(request(open), opened) || opened.status() != FwResult::Ok) return 0;
		for (uint32_t block : { 1u, 2u, 3u, 0u }) {
			CCMessage::FwDataRequest data;
			const size_t from = block == 0 ? 0 : (block - 1) * 4;
			const size_t len = block == 0 ? 0 : std::min<size_t>(4, kImage.size() - from);
			data.set(opened.session(), block, kImage.data() + from, len);
			CCMessage::FwDataReply stored;
			if (!reply(request(data), stored) || stored.status() != FwResult::Ok || stored.block() != block) return 0;
		}
		return opened.session();
	}

	FwResult apply(uint64_t session) {
		CCMessage::FwUpdateApply msg;
		msg.setSession(session);
		CCMessage::FwUpdateApplyReply answer;
		return reply(request(msg), answer) ? answer.status() : FwResult::Busy;
	}
	FwResult status(uint64_t session) {
		CCMessage::FwUpdateStatus msg;
		msg.setSession(session);
		CCMessage::FwUpdateStatusReply answer;
		return reply(request(msg), answer) ? answer.status() : FwResult::Busy;
	}
	FwResult abort(uint64_t session) {
		CCMessage::FwUpdateAbort msg;
		msg.setSession(session);
		CCMessage::FwUpdateAbortReply answer;
		return reply(request(msg), answer) ? answer.status() : FwResult::Busy;
	}

	bool waitNotifies(size_t count, int timeoutMs = 3000) {
		return waitUntil([&] { return wire->packets(MSG_FW_APPLY_NOTIFY_ID).size() >= count; }, timeoutMs);
	}
	// Exactly one notify to each of the peers [first, kPeers), all with this status and the new version.
	bool notifiedEachPeer(FwResult status, int first = 0) {
		std::map<uint64_t, int> count;
		for (Packet& p : wire->packets(MSG_FW_APPLY_NOTIFY_ID)) {
			CCMessage::FwUpdateApplyNotify n;
			if (n.decode(p.bytes.data(), static_cast<uint16_t>(p.bytes.size())) < 0) return false;
			if (n.status() != status || n.version() != kNew) return false;
			++count[p.addr];
		}
		if (count.size() != static_cast<size_t>(kPeers - first)) return false;
		for (int i = first; i < kPeers; ++i) {
			if (count[address(static_cast<uint16_t>(kFirstPeerPort + i))] != 1) return false;
		}
		return true;
	}
};

// Takes the only pool thread until the gate opens.
struct PoolBlocker {
	std::shared_ptr<Probe> probe = std::make_shared<Probe>();
	std::shared_ptr<std::atomic<bool>> open = std::make_shared<std::atomic<bool>>(false);
	std::shared_ptr<std::atomic<bool>> inside = std::make_shared<std::atomic<bool>>(false);

	bool start() {
		post();
		return waitUntil([&] { return inside->load(); }, 2000);
	}
	// Submits the blocking job without waiting for a pool thread to take it.
	void post() {
		auto gate = open;
		auto in = inside;
		probe->startHook = [gate, in](CCWorker::Context& ctx, const CCMessage::IMessage*) {
			ctx.runBlocking([gate, in] {
				*in = true;
				waitUntil([gate] { return gate->load(); }, 10000);
				return std::unique_ptr<CCWorker::JobResult>();
			}, 20000);
			return CMD_CONTINUE;
		};
		CCWorker::WorkerManagement::create<ProbeCmd>(nullptr, probe, CMD_CONTINUE, CMD_CONTINUE);
	}
};

// Lets something go only after Shutdown() has started: it takes the instance, and with it the
// blocking pool, away first.
void waitShutdownStarted() {
	waitUntil([] { return !CCWorker::WorkerManagement::hasBlockingPool(); }, 5000);
}

bool readIni(const std::string& body, FirmwareConfig& cfg) {
	const std::string path = testScratchDir() + "fwupdate.ini";
	FILE* f = std::fopen(path.c_str(), "w");
	if (f == nullptr) return false;
	std::fputs(body.c_str(), f);
	std::fclose(f);
	return CCMessaging::readFirmwareIni(path, cfg);
}
}  // namespace

TEST(fw2_apply_order_and_notify) {
	FirmwareConfig fromIni;
	CHECK(readIni("[fwupdate]\nsession_timeout_s = 60\nmax_image_mb = 1\nversion = 1.0.0\nblock_size = 512\n", fromIni));
	CHECK(fromIni.sessionTimeoutMs == 60000 && fromIni.maxImageSize == 1024u * 1024u);
	CHECK(fromIni.file.defaultVersion == kOld && fromIni.enabled && fromIni.file.dir.empty());
	CHECK(!readIni("[fwupdate]\nenabled = false\nmax_image_mb = 1025\n", fromIni));
	CHECK(!readIni("[fwupdate]\ndir = relative\n", fromIni));
	CHECK(fromIni.enabled && fromIni.maxImageSize == 1024u * 1024u);

	Server server(workers(2), fromIni);
	REQUIRE(server.ready);
	CHECK(LocalPeerMgmt::info().fwVersion == kOld);                    // set from the store
	FirmwareConfig second;
	second.store = server.store;
	CHECK(CCMessaging::loadFirmware(second) == LoadResult::kFailed);   // the first one keeps running
	second.enabled = false;
	CHECK(CCMessaging::loadFirmware(second) == LoadResult::kFailed);   // disabled too
	CHECK(CCMessaging::loadFirmware(FirmwareConfig()) == LoadResult::kFailed);   // no directory too
	server.addPeers(kPeers);
	const uint64_t session = server.upload();
	REQUIRE(session != 0);

	// What is true when the first notify leaves: idle, both versions new, not restarted yet.
	std::atomic<bool> orderOk{false};
	const CCPeer::PeerPtr client = MessageRouter::udpPeer(server.channel, "127.0.0.1", kClientPort);
	server.wire->onFirstNotify = [&orderOk, client, session] {
		orderOk = FirmwareMgmt::status(session, client) == FwResult::Idle
			&& FirmwareMgmt::runningVersion() == kNew && LocalPeerMgmt::info().fwVersion == kNew
			&& FirmwareMgmt::restartRequests() == 0;
	};
	server.store->holdApply = true;
	REQUIRE(server.apply(session) == FwResult::Ok);                    // answered while the store is busy
	REQUIRE(waitUntil([&] { return server.store->inApply == 1; }, 2000));
	CHECK(server.status(session) == FwResult::Ongoing);
	CHECK(server.abort(session) == FwResult::Ongoing);
	CHECK(server.apply(session) == FwResult::Ongoing);
	CHECK(FirmwareMgmt::runningVersion() == kOld && LocalPeerMgmt::info().fwVersion == kOld);
	CHECK(server.wire->packets(MSG_FW_APPLY_NOTIFY_ID).empty());

	server.store->holdApply = false;
	REQUIRE(server.waitNotifies(kPeers));
	REQUIRE(waitUntil([] { return FirmwareMgmt::restartRequests() == 1; }, 2000));
	CHECK(orderOk);
	CHECK(server.notifiedEachPeer(FwResult::Ok));
	CHECK(server.status(session) == FwResult::Idle);
	CHECK(server.store->applies == 1);
	for (uint32_t version : { kOld, kNew }) {
		CCMessage::FwUpdateRequest open;
		open.set(version, 10, 0);
		CCMessage::FwUpdateReply answer;
		REQUIRE(server.reply(server.request(open), answer));
		CHECK(answer.status() == FwResult::VersionInvalid && answer.session() == 0);
	}
}

TEST(fw2_apply_fail_notifies) {
	Server server(workers(1));
	REQUIRE(server.ready);
	server.addPeers(kPeers);
	uint64_t session = server.upload();
	REQUIRE(session != 0);
	const int discards = server.store->discards;
	{
		std::lock_guard<std::mutex> g(server.wire->mtx);
		server.wire->throwTo.insert(Server::address(kFirstPeerPort));    // the first of the first batch
	}
	server.store->applyMode = ApplyMode::Fail;
	REQUIRE(server.apply(session) == FwResult::Ok);
	REQUIRE(server.waitNotifies(kPeers - 1));
	CHECK(server.notifiedEachPeer(FwResult::ApplyFail, 1));             // the others still get it
	CHECK(server.status(session) == FwResult::Idle);
	CHECK(FirmwareMgmt::runningVersion() == kOld && LocalPeerMgmt::info().fwVersion == kOld);
	CHECK(server.store->discards == discards + 1);
	CHECK(FirmwareMgmt::restartRequests() == 0);

	// A store that throws: the session ends the same way.
	{
		std::lock_guard<std::mutex> g(server.wire->mtx);
		server.wire->throwTo.clear();
		server.wire->sent.clear();
	}
	session = server.upload();
	REQUIRE(session != 0);
	server.store->applyMode = ApplyMode::Throw;
	REQUIRE(server.apply(session) == FwResult::Ok);
	REQUIRE(server.waitNotifies(kPeers));
	CHECK(server.notifiedEachPeer(FwResult::ApplyFail));
	CHECK(server.status(session) == FwResult::Idle);
	CHECK(FirmwareMgmt::runningVersion() == kOld && FirmwareMgmt::restartRequests() == 0);
}

TEST(fw2_apply_result_lost) {
	Server server(workers(1, 2));
	REQUIRE(server.ready);
	server.addPeers(kPeers);
	const uint64_t session = server.upload();
	REQUIRE(session != 0);
	server.store->holdApply = true;
	REQUIRE(server.apply(session) == FwResult::Ok);
	REQUIRE(waitUntil([&] { return server.store->inApply == 1; }, 2000));

	// Block the only worker and fill its queue, so that the JobResult of the apply is dropped.
	auto probe = std::make_shared<Probe>();
	auto gate = std::make_shared<std::atomic<bool>>(false);
	auto inside = std::make_shared<std::atomic<bool>>(false);
	probe->startHook = [gate, inside](CCWorker::Context&, const CCMessage::IMessage*) {
		*inside = true;
		waitUntil([gate] { return gate->load(); }, 10000);
		return CMD_CONTINUE;
	};
	const auto ref = CCWorker::WorkerManagement::create<ProbeCmd>(nullptr, probe, CMD_CONTINUE, CMD_CONTINUE);
	REQUIRE(ref.valid());
	REQUIRE(waitUntil([&] { return inside->load(); }, 2000));
	CHECK(CCWorker::WorkerManagement::sendMessage(ref, std::make_unique<TestMsg>(1)));
	CHECK(CCWorker::WorkerManagement::sendMessage(ref, std::make_unique<TestMsg>(2)));
	server.store->holdApply = false;
	const bool dropped = waitUntil(
		[] { return CCWorker::WorkerManagement::getStats()[0].droppedJobResult == 1; }, 2000);
	*gate = true;
	REQUIRE(dropped);
	REQUIRE(server.waitNotifies(kPeers, 6000));                          // found by the poll timer
	CHECK(server.notifiedEachPeer(FwResult::Ok));
	CHECK(waitUntil([] { return FirmwareMgmt::restartRequests() == 1; }, 2000));
	CHECK(server.status(session) == FwResult::Idle);
}

TEST(fw2_shutdown_apply) {
	// The apply runs while the app stops: the image is applied, the notify leaves from onShutdown.
	{
		Server server(workers(1));
		REQUIRE(server.ready);
		server.addPeers(kPeers);
		const uint64_t session = server.upload();
		REQUIRE(session != 0);
		server.store->holdApply = true;
		REQUIRE(server.apply(session) == FwResult::Ok);
		REQUIRE(waitUntil([&] { return server.store->inApply == 1; }, 2000));
		std::thread release([&] {
			waitShutdownStarted();
			server.store->holdApply = false;
		});
		server.stop();
		release.join();
		CHECK(server.store->applies == 1);
		CHECK(server.notifiedEachPeer(FwResult::Ok));
		CHECK(FirmwareMgmt::runningVersion() == kNew && LocalPeerMgmt::info().fwVersion == kNew);
		CHECK(FirmwareMgmt::restartRequests() == 0);
	}
	// The apply job is still queued at Shutdown (the module loads again): the store is not called.
	{
		Server server(workers(1, 10000, 1));
		REQUIRE(server.ready);
		server.addPeers(kPeers);
		const uint64_t session = server.upload();
		REQUIRE(session != 0);
		PoolBlocker blocker;
		REQUIRE(blocker.start());
		REQUIRE(server.apply(session) == FwResult::Ok);
		std::thread release([&] {
			waitShutdownStarted();
			// The pool drops its queue right after that; the running job must still hold it then.
			std::this_thread::sleep_for(std::chrono::milliseconds(100));
			*blocker.open = true;
		});
		server.stop();
		release.join();
		CHECK(server.store->inApply == 0);
		CHECK(server.notifiedEachPeer(FwResult::ApplyFail));
		CHECK(FirmwareMgmt::runningVersion() == kOld);
	}
	// The apply job starts after stopFirmware(): the store is not touched.
	{
		Server server(workers(1, 10000, 1));
		REQUIRE(server.ready);
		server.addPeers(kPeers);
		const uint64_t session = server.upload();
		REQUIRE(session != 0);
		PoolBlocker blocker;
		REQUIRE(blocker.start());
		REQUIRE(server.apply(session) == FwResult::Ok);
		const int discards = server.store->discards;
		MessageRouter::Stop();
		CCMessaging::stopFirmware();
		*blocker.open = true;
		REQUIRE(server.waitNotifies(kPeers));
		CHECK(server.notifiedEachPeer(FwResult::ApplyFail));
		CHECK(server.store->inApply == 0 && server.store->discards == discards);
		CHECK(FirmwareMgmt::runningVersion() == kOld && FirmwareMgmt::restartRequests() == 0);
	}
}

TEST(fw2_apply_reply_not_sent) {
	Server server(workers(1));
	REQUIRE(server.ready);
	server.addPeers(kPeers);
	const uint64_t session = server.upload();
	REQUIRE(session != 0);
	{
		std::lock_guard<std::mutex> g(server.wire->mtx);
		server.wire->throwTo.insert(Server::address(kClientPort));       // the Ok cannot be sent
	}
	CCMessage::FwUpdateApply msg;
	msg.setSession(session);
	server.request(msg);
	REQUIRE(server.waitNotifies(kPeers));                              // applied and told anyway
	CHECK(server.notifiedEachPeer(FwResult::Ok));
	CHECK(waitUntil([] { return FirmwareMgmt::restartRequests() == 1; }, 2000));
	CHECK(server.store->applies == 1 && FirmwareMgmt::runningVersion() == kNew);
	CHECK(server.wire->packets(CCMessage::FwUpdateApplyReply().getMsgID()).empty());
}

TEST(fw2_apply_pool_full) {
	CCWorker::WorkerConfig cfg = workers(1, 10000, 1);
	cfg.blockingQueueLimit = 1;
	Server server(cfg);
	REQUIRE(server.ready);
	server.addPeers(kPeers);
	const uint64_t session = server.upload();
	REQUIRE(session != 0);
	PoolBlocker running, queued;
	REQUIRE(running.start());                        // the only thread
	queued.post();                                   // the only place in the queue
	CCMessage::FwUpdateApply msg;
	msg.setSession(session);
	server.request(msg);
	// Answered by the same worker after the apply request, so that one has been handled.
	const FwResult state = server.status(session);
	CHECK(state != FwResult::Busy && state != FwResult::Ongoing);
	CHECK(server.wire->packets(CCMessage::FwUpdateApplyReply().getMsgID()).empty());
	CHECK(server.store->inApply == 0);

	*queued.open = true;
	*running.open = true;
	REQUIRE(waitUntil([&] { return queued.inside->load(); }, 2000));   // the queue is free again
	REQUIRE(server.apply(session) == FwResult::Ok);
	REQUIRE(server.waitNotifies(kPeers));
	CHECK(server.notifiedEachPeer(FwResult::Ok));
	CHECK(server.store->applies == 1);
}

// The app stops while the first batch of notifies goes out: onShutdown sends the rest, once each.
TEST(fw2_shutdown_between_batches) {
	Server server(workers(1));
	REQUIRE(server.ready);
	server.addPeers(kPeers);
	const uint64_t session = server.upload();
	REQUIRE(session != 0);
	std::atomic<bool> sending{false};
	server.wire->onFirstNotify = [&sending] {
		sending = true;
		waitShutdownStarted();
		// The stop of the worker is posted right after the pool stops.
		std::this_thread::sleep_for(std::chrono::milliseconds(200));
	};
	REQUIRE(server.apply(session) == FwResult::Ok);
	REQUIRE(waitUntil([&] { return sending.load(); }, 3000));
	server.stop();
	CHECK(server.notifiedEachPeer(FwResult::Ok));
	CHECK(FirmwareMgmt::restartRequests() == 0);
}

TEST(fw2_load_refused) {
	auto store = std::make_shared<FakeStore>();
	auto load = [&](FirmwareConfig fw, size_t poolThreads, bool withPeer) {
		CCWorker::WorkerManagement::Init(workers(1, 10000, poolThreads));
		MessageRouter::Init();
		CCMessaging::PeerConfig peer;
		peer.peerId = 7;
		if (withPeer) CHECK(CCMessaging::loadPeerMgmt(peer) == LoadResult::kOn);
		const uint32_t before = LocalPeerMgmt::info().fwVersion;
		CHECK(CCMessaging::loadFirmware(std::move(fw)) == LoadResult::kFailed);
		CHECK(!FirmwareMgmt::initialised());
		CHECK(LocalPeerMgmt::info().fwVersion == before);
		MessageRouter::Stop();
		CCMessaging::stopPeerMgmt();
		CCWorker::WorkerManagement::Shutdown();
		MessageRouter::Close();
		CCMessaging::unloadPeerMgmt();
		MessageRouter::Reset();
	};
	FirmwareConfig withStore;
	withStore.store = store;
	load(withStore, 0, true);                        // no blocking pool
	load(withStore, 1, false);                       // PeerMgmt not loaded
	CHECK(store->discards == 0);                     // the module has not touched the store
	FirmwareConfig relative;
	relative.file.dir = "fw2-relative-dir";
	load(relative, 1, true);                         // unsafe directory
	CHECK(::access("fw2-relative-dir", F_OK) != 0);
}
