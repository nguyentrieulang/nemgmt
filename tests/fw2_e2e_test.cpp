#include "testlib.h"
#include "test_helpers.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <deque>
#include <fstream>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include "command/FwUpdateCommand.h"
#include "firmwaremgmt/IFirmwareStore.h"
#include "message/FwMessages.h"
#include "message/FwVersion.h"
#include "messaging/FirmwareFeature.h"
#include "messaging/FwUpdateMessages.h"
#include "messaging/MessageRouter.h"
#include "messaging/PeerFeature.h"
#include "peermgmt/RemotePeerMgmt.h"
#include "transport/PeerAddress.h"

// The real FwUpdateCommand against the real server commands, in one process. Packets go back into
// MessageRouter on a delivery thread, which loses and duplicates some of them; the store opens
// slower than the client waits for the open reply.

namespace {
using CCCommand::FwOutcome;
using CCCommand::FwReport;
using CCCommand::FwUpdateCommand;
using CCCommand::FwUpdateOptions;
using CCFirmware::FwStoreResult;
using CCMessage::FwResult;
using CCMessaging::MessageRouter;

constexpr uint16_t kE2eServer = 3100, kE2eClient = 3101;     // no socket: addresses of the channel

struct SlowStore : CCFirmware::IFirmwareStore {
	std::mutex mtx;
	std::vector<uint8_t> bytes;
	std::atomic<int> begins{0}, applies{0};
	uint32_t applied = 0;

	FwStoreResult begin(uint32_t length) override {
		++begins;
		std::this_thread::sleep_for(std::chrono::milliseconds(900));   // longer than openTimeoutMs
		std::lock_guard<std::mutex> g(mtx);
		bytes.assign(length, 0);
		return FwStoreResult::kOk;
	}
	FwStoreResult write(uint32_t offset, const uint8_t* data, size_t len) override {
		std::lock_guard<std::mutex> g(mtx);
		if (offset > bytes.size() || len > bytes.size() - offset) return FwStoreResult::kIoError;
		std::copy(data, data + len, bytes.begin() + offset);
		return FwStoreResult::kOk;
	}
	FwStoreResult verify(uint32_t, uint32_t, const std::atomic<bool>&) override { return FwStoreResult::kOk; }
	FwStoreResult apply(uint32_t version) override {
		++applies;
		std::lock_guard<std::mutex> g(mtx);
		applied = version;
		return FwStoreResult::kOk;
	}
	FwStoreResult discard() override { return FwStoreResult::kOk; }
	uint32_t runningVersion() override { return CCMessage::fwVersion(1, 0, 0); }
};

// Carries what one side sends to the other. The n-th packet of a MsgID may be lost or doubled.
struct Loopback : CCMessaging::IChannel {
	std::mutex mtx;
	std::condition_variable cv;
	std::deque<std::pair<uint64_t, std::vector<uint8_t>>> queue;   // source address, bytes
	std::map<uint16_t, int> seen;
	int lost = 0, doubled = 0, busy = 0;
	bool quit = false;
	uint32_t channel = 0;
	std::thread thread;

	static uint64_t address(uint16_t port) { return CCTransport::udpAddress("127.0.0.1", port); }

	CCPeer::PeerType peerType() const override { return CCPeer::PeerType::Udp; }
	int sendBytes(const uint8_t* buf, int len, uint64_t to) override {
		const uint16_t id = static_cast<uint16_t>((buf[0] << 8) | buf[1]);
		const uint64_t from = address(to == address(kE2eServer) ? kE2eClient : kE2eServer);
		std::lock_guard<std::mutex> g(mtx);
		const int n = ++seen[id];
		if (id == MSG_FW_UPDATE_REPLY_ID && len > CCMessage::kMsgHeaderSize
		    && buf[CCMessage::kMsgHeaderSize] == static_cast<uint8_t>(FwResult::Busy)) {
			++busy;
		}
		if ((id == MSG_FW_UPDATE_REPLY_ID && n == 1)
		    || (id == MSG_FW_DATA_REPLY_ID && (n == 2 || n == 7))) {
			++lost;
			return len;
		}
		int copies = 1;
		// Only the first open request is doubled: it arrives while the store is still opening.
		if ((id == MSG_FW_UPDATE_ID && n == 1) || (id == MSG_FW_DATA_ID && (n == 1 || n == 5))) {
			copies = 2;
			++doubled;
		}
		for (int i = 0; i < copies; ++i) queue.emplace_back(from, std::vector<uint8_t>(buf, buf + len));
		cv.notify_all();
		return len;
	}
	void deliver() {
		for (;;) {
			std::pair<uint64_t, std::vector<uint8_t>> p;
			{
				std::unique_lock<std::mutex> g(mtx);
				cv.wait_for(g, std::chrono::milliseconds(10), [this] { return quit || !queue.empty(); });
				if (quit) return;
				if (queue.empty()) continue;
				p = std::move(queue.front());
				queue.pop_front();
			}
			MessageRouter::onReceive(channel, p.second.data(), static_cast<int>(p.second.size()), p.first);
		}
	}
	void stop() {
		{
			std::lock_guard<std::mutex> g(mtx);
			quit = true;
			cv.notify_all();
		}
		if (thread.joinable()) thread.join();
	}
};

struct E2eResult {
	std::mutex mtx;
	int dones = 0, notifies = 0;
	FwReport report;
	uint32_t notified = 0;
	FwResult notifyStatus = FwResult::Busy;
};

// Both sides in one process, torn down in the order of an app.
struct E2e {
	std::shared_ptr<SlowStore> store = std::make_shared<SlowStore>();
	std::shared_ptr<Loopback> wire = std::make_shared<Loopback>();
	std::shared_ptr<E2eResult> result = std::make_shared<E2eResult>();
	bool ready = false;

	E2e() {
		CCWorker::WorkerManagement::Init(2);
		MessageRouter::Init();
		wire->channel = MessageRouter::addChannel(wire);
		CCMessaging::PeerConfig peer;
		peer.peerId = 11;
		CCMessaging::FirmwareConfig fw;
		fw.store = store;
		ready = CCMessaging::loadPeerMgmt(peer) == CCMessaging::LoadResult::kOn
			&& CCMessaging::loadFirmware(fw) == CCMessaging::LoadResult::kOn;
		std::shared_ptr<E2eResult> out = result;
		CCMessaging::registerFwUpdateClient([out](FwResult status, uint32_t version) {
			std::lock_guard<std::mutex> g(out->mtx);
			++out->notifies;
			out->notifyStatus = status;
			out->notified = version;
		});
		wire->thread = std::thread([w = wire.get()] { w->deliver(); });
		CCPeer::RemotePeerMgmt::heartbeatSeen(100,
			MessageRouter::udpPeer(wire->channel, "127.0.0.1", kE2eClient));
	}
	~E2e() {
		MessageRouter::Stop();
		CCMessaging::stopFirmware();
		CCMessaging::stopPeerMgmt();
		CCWorker::WorkerManagement::Shutdown();
		wire->stop();
		MessageRouter::Close();
		CCMessaging::unloadFirmware();
		CCMessaging::unloadPeerMgmt();
		MessageRouter::Reset();
	}
};
} // namespace

TEST(fw2_end_to_end_slow_open) {
	std::vector<uint8_t> image;
	for (int i = 0; i < 200; ++i) image.push_back(static_cast<uint8_t>(i * 11 + 3));
	const std::string path = testScratchDir() + "fw2_e2e.img";
	std::ofstream(path, std::ios::binary | std::ios::trunc)
		.write(reinterpret_cast<const char*>(image.data()), static_cast<std::streamsize>(image.size()));
	const uint32_t target = CCMessage::fwVersion(2, 0, 0);

	E2e e2e;
	REQUIRE(e2e.ready);
	FwUpdateOptions o;
	o.blockSize = 16;                    // 13 blocks
	o.replyTimeoutMs = 500;
	o.openTimeoutMs = 400;               // the store needs 900 ms
	o.maxResends = 10;
	o.statusIntervalMs = 50;
	std::shared_ptr<E2eResult> out = e2e.result;
	FwUpdateCommand::ResultCallback done = [out](const FwReport& r) {
		std::lock_guard<std::mutex> g(out->mtx);
		++out->dones;
		out->report = r;
	};
	REQUIRE(FwUpdateCommand::create(MessageRouter::udpPeer(e2e.wire->channel, "127.0.0.1", kE2eServer), path, target, o, done));
	REQUIRE(waitUntil([out] {
		std::lock_guard<std::mutex> g(out->mtx);
		return out->dones > 0 && out->notifies > 0;
	}, 60000));
	std::this_thread::sleep_for(std::chrono::milliseconds(200));   // late duplicates

	{
		std::lock_guard<std::mutex> g(out->mtx);
		CHECK(out->dones == 1);
		CHECK(out->report.outcome == FwOutcome::Success);
		CHECK(out->report.serverVersion == target);
		CHECK(out->notifyStatus == FwResult::Ok && out->notified == target);
	}
	CHECK(e2e.store->begins.load() == 1);
	CHECK(e2e.store->applies.load() == 1);
	{
		std::lock_guard<std::mutex> g(e2e.store->mtx);
		CHECK(e2e.store->bytes == image);
		CHECK(e2e.store->applied == target);
	}
	std::lock_guard<std::mutex> g(e2e.wire->mtx);
	CHECK(e2e.wire->busy == 0);
	CHECK(e2e.wire->lost == 3 && e2e.wire->doubled >= 3);
	CHECK(e2e.wire->seen[MSG_FW_UPDATE_ID] >= 3);
}
