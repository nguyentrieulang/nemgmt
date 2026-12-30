#include "testlib.h"
#include "test_helpers.h"

#include <sys/stat.h>
#include <sys/types.h>
#include <string.h>
#include <algorithm>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdio>
#include <deque>
#include <fstream>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <set>
#include <stdexcept>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#include "command/FwUpdateCommand.h"
#include "message/FwMessages.h"
#include "message/FwVersion.h"
#include "message/GetDeviceInfoReply.h"
#include "message/GetDeviceInfoRequest.h"
#include "messaging/FwClientIni.h"
#include "messaging/FwUpdateMessages.h"
#include "messaging/MessageRouter.h"
#include "messaging/PeerFeature.h"
#include "transport/PeerAddress.h"
#include "utils/crc32.h"

// The client side of the firmware update against a scripted server: a channel records what
// FwUpdateCommand sends, the test thread answers through MessageRouter::onReceive.

namespace {
using CCCommand::FwOutcome;
using CCCommand::FwReport;
using CCCommand::FwStep;
using CCCommand::FwUpdateCommand;
using CCCommand::FwUpdateOptions;
using CCMessage::FwResult;
using CCMessaging::MessageRouter;
using Clock = std::chrono::steady_clock;

const uint32_t kOld = CCMessage::fwVersion(1, 0, 0), kNew = CCMessage::fwVersion(2, 0, 0);
constexpr uint32_t kBlockSize = 4;
constexpr uint16_t kServerPort = 3000;           // no socket: only an address of the fake channel

// One request of the client, decoded. nth counts the requests with the same MsgID, from 1.
struct Req {
	uint16_t id = 0;
	uint64_t tid = 0, session = 0;
	uint32_t block = 0, version = 0, length = 0, crc = 0;
	std::vector<uint8_t> data;
	int nth = 0;
};

struct Wire : CCMessaging::IChannel {
	std::mutex mtx;
	std::condition_variable cv;
	std::deque<std::vector<uint8_t>> queue;
	std::set<uint16_t> failing, throwing;          // MsgIDs whose send does not work
	std::map<uint16_t, int> attempts;              // by MsgID, failed sends included

	CCPeer::PeerType peerType() const override { return CCPeer::PeerType::Udp; }
	int sendBytes(const uint8_t* buf, int len, uint64_t) override {
		const uint16_t id = static_cast<uint16_t>((buf[0] << 8) | buf[1]);
		std::lock_guard<std::mutex> g(mtx);
		++attempts[id];
		if (throwing.count(id) != 0) throw std::runtime_error("send");
		if (failing.count(id) != 0) return -1;
		queue.emplace_back(buf, buf + len);
		cv.notify_all();
		return len;
	}
	int tried(uint16_t id) {
		std::lock_guard<std::mutex> g(mtx);
		return attempts[id];
	}
};

struct Outcome {
	std::mutex mtx;
	int count = 0;
	FwReport report;
	int calls() {
		std::lock_guard<std::mutex> g(mtx);
		return count;
	}
	FwReport get() {
		std::lock_guard<std::mutex> g(mtx);
		return report;
	}
};

template <class T>
bool decodeAs(std::vector<uint8_t>& bytes, T& out) {
	return out.decode(bytes.data(), static_cast<uint16_t>(bytes.size())) >= 0;
}

// A server that accepts everything, unless the hook takes the request over (returns true) or
// mutes it (the state changes, the reply is lost).
struct Rig {
	std::shared_ptr<Wire> wire = std::make_shared<Wire>();
	std::shared_ptr<Outcome> done = std::make_shared<Outcome>();
	uint32_t channel = 0;
	bool stopped = false, ready = false;
	bool throwInDone = false;
	CCCommand::CommandRef ref;                     // of the last command started

	std::vector<Req> log;
	std::function<bool(const Req&)> hook;
	bool mute = false;
	uint64_t session = 0, sessions = 100;
	uint32_t expected = 1, length = 0, target = kNew, reported = kNew;
	std::vector<uint8_t> received;
	int statusAsked = 0;
	std::vector<std::pair<Clock::time_point, std::vector<uint8_t>>> delayed;

	std::vector<uint8_t> image;
	std::string path;

	// config: null for two workers and the default blocking pool.
	explicit Rig(size_t imageSize = 10, const CCWorker::WorkerConfig* config = nullptr) {
		for (size_t i = 0; i < imageSize; ++i) image.push_back(static_cast<uint8_t>(i * 7 + 1));
		path = testScratchDir() + "fw2_client.img";
		std::ofstream(path, std::ios::binary | std::ios::trunc)
			.write(reinterpret_cast<const char*>(image.data()), static_cast<std::streamsize>(image.size()));
		if (config) CCWorker::WorkerManagement::Init(*config);
		else CCWorker::WorkerManagement::Init(2);
		MessageRouter::Init();
		channel = MessageRouter::addChannel(wire);
		CCMessaging::PeerConfig peer;
		peer.peerId = 9;
		ready = CCMessaging::loadPeerMgmt(peer) == CCMessaging::LoadResult::kOn;
		CCMessaging::registerFwUpdateClient(nullptr);
	}
	void shutdown() {
		if (stopped) return;
		stopped = true;
		MessageRouter::Stop();
		CCMessaging::stopPeerMgmt();
		CCWorker::WorkerManagement::Shutdown();
	}
	~Rig() {
		shutdown();
		MessageRouter::Close();
		CCMessaging::unloadPeerMgmt();
		MessageRouter::Reset();
	}

	static FwUpdateOptions options() {
		FwUpdateOptions o;
		o.blockSize = kBlockSize;
		o.replyTimeoutMs = 5000;                   // no loss: long enough for a slow run (tsan)
		o.openTimeoutMs = 5000;
		o.finishTimeoutMs = 5000;
		o.busyRetryMs = 50;
		o.statusIntervalMs = 20;
		o.resultTimeoutMs = 5000;
		return o;
	}
	// For the cases that lose a data, apply, status or info packet and wait for the resend.
	static FwUpdateOptions lossy() {
		FwUpdateOptions o = options();
		o.replyTimeoutMs = 400;
		o.finishTimeoutMs = 400;
		return o;
	}

	bool start(const FwUpdateOptions& o) { return start(o, path); }
	bool start(const FwUpdateOptions& o, const std::string& file) {
		std::shared_ptr<Outcome> out = done;
		const bool raise = throwInDone;
		FwUpdateCommand::ResultCallback callback = [out, raise](const FwReport& r) {
			{
				std::lock_guard<std::mutex> g(out->mtx);
				++out->count;
				out->report = r;
			}
			if (raise) throw std::runtime_error("done");
		};
		if (!ready) return false;
		ref = CCWorker::WorkerManagement::create<FwUpdateCommand>(nullptr, MessageRouter::udpPeer(channel, "127.0.0.1", kServerPort), file, target, o, callback);
		return ref.valid();
	}

	void inject(const std::vector<uint8_t>& bytes) {
		MessageRouter::onReceive(channel, bytes.data(), static_cast<int>(bytes.size()),
			CCTransport::udpAddress("127.0.0.1", kServerPort));
	}
	static std::vector<uint8_t> pack(CCMessage::IIPBaseMessage& msg, uint64_t tid) {
		msg.setTID(tid);
		std::vector<uint8_t> buf(MessageRouter::kMaxMsgSize);
		const int n = msg.encode(buf.data(), static_cast<uint16_t>(buf.size()));
		buf.resize(n > 0 ? n : 0);
		if (n > 0) CCMessage::stampWireLengthAndSeq(buf.data(), n);
		return buf;
	}
	void send(CCMessage::IIPBaseMessage& msg, uint64_t tid) {
		if (!mute) inject(pack(msg, tid));
	}
	void opened(uint64_t tid, FwResult st, uint64_t s) {
		CCMessage::FwUpdateReply m;
		m.set(st, s);
		send(m, tid);
	}
	void stored(uint64_t tid, FwResult st, uint32_t block) {
		CCMessage::FwDataReply m;
		m.set(st, block);
		send(m, tid);
	}
	void applied(uint64_t tid, FwResult st) {
		CCMessage::FwUpdateApplyReply m;
		m.setStatus(st);
		send(m, tid);
	}
	void status(uint64_t tid, FwResult st) {
		CCMessage::FwUpdateStatusReply m;
		m.setStatus(st);
		send(m, tid);
	}
	void info(uint64_t tid, uint32_t version) {
		CCMessage::GetDeviceInfoReply m;
		if (version != 0) m.setFwVersion(version);
		send(m, tid);
	}
	// A device info reply whose VALUE is not JSON.
	void badInfo(uint64_t tid) {
		CCMessage::GetDeviceInfoReply m;
		std::vector<uint8_t> bytes = pack(m, tid);
		if (bytes.size() > static_cast<size_t>(CCMessage::kMsgHeaderSize)) bytes.back() = '!';
		inject(bytes);
	}

	void serve(const Req& r) {
		if (r.id == MSG_FW_UPDATE_ID) {
			if (session == 0 || !received.empty()) {
				session = ++sessions;
				received.clear();
				expected = 1;
				length = r.length;
			}
			opened(r.tid, FwResult::Ok, session);
		} else if (r.id == MSG_FW_DATA_ID) {
			const bool complete = received.size() == length;
			if (session == 0 || r.session != session) {
				stored(r.tid, FwResult::UnknownSession, r.block);
			} else if (r.block == 0 && complete) {
				stored(r.tid, FwResult::Ok, 0);
			} else if (r.block == expected && !complete) {
				received.insert(received.end(), r.data.begin(), r.data.end());
				stored(r.tid, FwResult::Ok, expected++);
			} else {
				stored(r.tid, FwResult::WrongBlock, complete ? 0 : expected);
			}
		} else if (r.id == MSG_FW_APPLY_ID) {
			applied(r.tid, FwResult::Ok);
		} else if (r.id == MSG_FW_STATUS_ID) {
			status(r.tid, ++statusAsked == 1 ? FwResult::Ongoing : FwResult::Idle);
		} else if (r.id == MSG_FW_ABORT_ID) {
			CCMessage::FwUpdateAbortReply m;
			send(m, r.tid);
		} else {
			info(r.tid, reported);
		}
	}

	Req parse(std::vector<uint8_t>& bytes) {
		Req r;
		r.id = static_cast<uint16_t>((bytes[0] << 8) | bytes[1]);
		CCMessage::FwUpdateRequest open;
		CCMessage::FwDataRequest data;
		CCMessage::FwUpdateApply apply;
		CCMessage::FwUpdateStatus ask;
		CCMessage::FwUpdateAbort abort;
		CCMessage::GetDeviceInfoRequest device;
		if (r.id == open.getMsgID() && decodeAs(bytes, open)) {
			r.tid = open.getTID(); r.version = open.version(); r.length = open.length(); r.crc = open.crc();
		} else if (r.id == data.getMsgID() && decodeAs(bytes, data)) {
			r.tid = data.getTID(); r.session = data.session(); r.block = data.block(); r.data = data.data();
		} else if (r.id == apply.getMsgID() && decodeAs(bytes, apply)) {
			r.tid = apply.getTID(); r.session = apply.session();
		} else if (r.id == ask.getMsgID() && decodeAs(bytes, ask)) {
			r.tid = ask.getTID(); r.session = ask.session();
		} else if (r.id == abort.getMsgID() && decodeAs(bytes, abort)) {
			r.tid = abort.getTID(); r.session = abort.session();
		} else if (r.id == device.getMsgID() && decodeAs(bytes, device)) {
			r.tid = device.getTID();
		}
		r.nth = count(r.id) + 1;
		return r;
	}

	// Answers requests for ms milliseconds, or until pred holds and nothing is waiting.
	bool pump(const std::function<bool()>& pred, int ms) {
		const Clock::time_point end = Clock::now() + std::chrono::milliseconds(ms);
		while (Clock::now() < end) {
			std::vector<uint8_t> bytes;
			{
				std::unique_lock<std::mutex> g(wire->mtx);
				wire->cv.wait_for(g, std::chrono::milliseconds(2), [this] { return !wire->queue.empty(); });
				if (!wire->queue.empty()) {
					bytes = std::move(wire->queue.front());
					wire->queue.pop_front();
				}
			}
			for (size_t i = 0; i < delayed.size();) {
				if (Clock::now() < delayed[i].first) { ++i; continue; }
				inject(delayed[i].second);
				delayed.erase(delayed.begin() + static_cast<long>(i));
			}
			if (!bytes.empty()) {
				const Req r = parse(bytes);
				log.push_back(r);
				mute = false;
				if (!hook || !hook(r)) serve(r);
				continue;
			}
			if (pred()) return true;
		}
		return pred();
	}
	// Serves until done() ran, then takes what is still on the wire (the abort).
	bool finished(int ms = 20000) {
		const bool ok = pump([this] { return done->calls() > 0; }, ms);
		pump([] { return false; }, 50);
		return ok && done->calls() == 1;
	}

	int count(uint16_t id) const {
		int n = 0;
		for (const Req& r : log) n += r.id == id ? 1 : 0;
		return n;
	}
	std::vector<uint32_t> blocks() const {
		std::vector<uint32_t> out;
		for (const Req& r : log) {
			if (r.id == MSG_FW_DATA_ID) out.push_back(r.block);
		}
		return out;
	}
	bool ended(FwOutcome o) {
		const FwReport r = done->get();
		if (r.outcome == o) return true;
		std::printf("    outcome %s at %s, expected %s\n", CCCommand::fwOutcomeName(r.outcome),
			CCCommand::fwStepName(r.step), CCCommand::fwOutcomeName(o));
		return false;
	}
};

const uint16_t kOpen = MSG_FW_UPDATE_ID, kData = MSG_FW_DATA_ID, kApply = MSG_FW_APPLY_ID,
	kStatus = MSG_FW_STATUS_ID, kAbort = MSG_FW_ABORT_ID;
uint16_t infoId() { return CCMessage::GetDeviceInfoRequest().getMsgID(); }
using Blocks = std::vector<uint32_t>;
} // namespace

TEST(fw2_client_success) {
	for (size_t size : { size_t(10), size_t(12) }) {          // short last block, exact multiple
		Rig rig(size);
		REQUIRE(rig.start(Rig::options()));
		REQUIRE(rig.finished());
		CHECK(rig.ended(FwOutcome::Success));
		const FwReport r = rig.done->get();
		CHECK(r.step == FwStep::Verify);
		CHECK(r.targetVersion == kNew && r.serverVersion == kNew && r.hasResult && r.result == FwResult::Idle);
		std::vector<uint16_t> order;
		for (const Req& q : rig.log) order.push_back(q.id);
		CHECK((order == std::vector<uint16_t>{ kOpen, kData, kData, kData, kData, kApply, kStatus, kStatus, infoId() }));
		REQUIRE(order.size() == 9);
		CHECK(rig.log[0].version == kNew && rig.log[0].length == size);
		CHECK(rig.log[0].crc == CCUtils::crc32(rig.image.data(), rig.image.size()));
		CHECK((rig.blocks() == Blocks{ 1, 2, 3, 0 }));
		CHECK(rig.log[3].data.size() == size - 8);
		CHECK(rig.received == rig.image);
		CHECK(rig.log[5].session == rig.session && rig.log[6].session == rig.session);
		rig.shutdown();
		CHECK(rig.done->calls() == 1);
	}
}

TEST(fw2_client_survives_loss) {
	{
		Rig rig;
		rig.hook = [&rig](const Req& r) {
			rig.mute = (r.id == kData && (rig.count(kData) == 2 || rig.count(kData) == 4))   // blocks 2 and 3
				|| (r.id == kData && r.block == 0 && rig.blocks().size() == 6)
				|| ((r.id == kApply || r.id == kStatus || r.id == infoId()) && r.nth == 1);
			return false;
		};
		REQUIRE(rig.start(Rig::lossy()));
		REQUIRE(rig.finished());
		CHECK(rig.ended(FwOutcome::Success));
		// lost 2: resent, told 3; lost 3 (the last one): resent, told 0; lost 0: resent
		CHECK((rig.blocks() == Blocks{ 1, 2, 2, 3, 3, 0, 0 }));
		CHECK(rig.received == rig.image);
		CHECK(rig.count(kApply) == 2 && rig.count(infoId()) == 2 && rig.count(kAbort) == 0);
	}
	for (FwResult failure : { FwResult::CrcMismatch, FwResult::WriteFail }) {
		Rig rig;
		rig.hook = [&rig, failure](const Req& r) {
			if (r.id != kData || r.block != 0 || r.nth != 4) return false;
			rig.session = 0;                              // the server closed the session
			rig.mute = true;
			rig.stored(r.tid, failure, 0);
			return true;
		};
		REQUIRE(rig.start(Rig::lossy()));
		REQUIRE(rig.finished());
		CHECK(rig.ended(FwOutcome::Success));
		CHECK(rig.count(kOpen) == 2 && rig.count(kAbort) == 0);
	}
	{
		Rig rig;
		uint64_t first = 0;
		rig.hook = [&rig, &first](const Req& r) {
			if (r.id != kData) return false;
			if (r.nth == 1) {                              // right tid, wrong class: must resend
				first = r.tid;
				CCMessage::FwUpdateStatusReply wrong;
				wrong.setStatus(FwResult::Idle);
				rig.send(wrong, r.tid);
				return true;
			}
			if (r.nth != 2) return false;
			rig.stored(first, FwResult::CrcMismatch, 1);   // late reply of the old tid
			rig.serve(r);
			rig.stored(r.tid, FwResult::CrcMismatch, 1);   // duplicate of this one
			return true;
		};
		REQUIRE(rig.start(Rig::options()));
		REQUIRE(rig.finished());
		CHECK(rig.ended(FwOutcome::Success));
		CHECK((rig.blocks() == Blocks{ 1, 1, 2, 3, 0 }));
	}
}

TEST(fw2_client_expected_block) {
	{   // back to block 2, then on
		Rig rig(16);                                       // four blocks
		rig.hook = [&rig](const Req& r) {
			if (r.id != kData || r.nth != 4) return false;
			rig.expected = 2;
			rig.received.resize(kBlockSize);
			rig.stored(r.tid, FwResult::WrongBlock, 2);
			return true;
		};
		REQUIRE(rig.start(Rig::options()));
		REQUIRE(rig.finished());
		CHECK(rig.ended(FwOutcome::Success));
		CHECK((rig.blocks() == Blocks{ 1, 2, 3, 4, 2, 3, 4, 0 }));
		CHECK(rig.received == rig.image);
	}
	{   // 0 at block 1: the server has every byte
		Rig rig;
		rig.hook = [&rig](const Req& r) {
			if (r.id != kData || r.nth != 1) return false;
			rig.received = rig.image;
			rig.stored(r.tid, FwResult::WrongBlock, 0);
			return true;
		};
		REQUIRE(rig.start(Rig::options()));
		REQUIRE(rig.finished());
		CHECK(rig.ended(FwOutcome::Success));
		CHECK((rig.blocks() == Blocks{ 1, 0 }));
	}
	{   // no progress
		Rig rig;
		rig.hook = [&rig](const Req& r) {
			if (r.id != kData) return false;
			rig.stored(r.tid, FwResult::WrongBlock, 1);
			return true;
		};
		REQUIRE(rig.start(Rig::options()));
		REQUIRE(rig.finished());
		CHECK(rig.ended(FwOutcome::TransferFailed));
		CHECK((rig.blocks() == Blocks{ 1, 1, 1, 1 }));
		CHECK(rig.count(kAbort) == 1);
	}
	{   // Ok for an old block is not progress: the client may not loop for ever
		Rig rig;
		rig.hook = [&rig](const Req& r) {
			if (r.id != kData) return false;
			if (r.block == 1) rig.stored(r.tid, FwResult::Ok, 1);
			else rig.stored(r.tid, FwResult::WrongBlock, 1);
			return true;
		};
		REQUIRE(rig.start(Rig::options()));
		REQUIRE(rig.finished(5000));
		CHECK(rig.ended(FwOutcome::TransferFailed));
		CHECK((rig.blocks() == Blocks{ 1, 2, 1, 2, 1, 2, 1, 2 }));
		CHECK(rig.count(kAbort) == 1);
	}
	{   // the stuck count is per session: a new furthest block does not clear it
		Rig rig(16);
		rig.hook = [&rig](const Req& r) {
			if (r.id != kData) return false;
			if (r.nth <= 3) {
				rig.stored(r.tid, FwResult::WrongBlock, 1);
				return true;
			}
			if (r.nth != 6) return false;                  // blocks 1 and 2 are stored
			rig.expected = 1;                              // the server goes back once more
			rig.received.clear();
			rig.stored(r.tid, FwResult::WrongBlock, 1);
			return true;
		};
		REQUIRE(rig.start(Rig::options()));
		REQUIRE(rig.finished());
		CHECK(rig.ended(FwOutcome::TransferFailed));
		CHECK((rig.blocks() == Blocks{ 1, 1, 1, 1, 2, 3 }));
		CHECK(rig.count(kAbort) == 1);
	}
	// Out of range: block 1 of 3 sent, so 2 is the furthest the server may ask for.
	for (uint32_t bad : { 3u, 4u, 0xFFFFFFFFu }) {
		Rig rig;
		rig.hook = [&rig, bad](const Req& r) {
			if (r.id != kData) return false;
			rig.stored(r.tid, FwResult::WrongBlock, bad);
			return true;
		};
		REQUIRE(rig.start(Rig::options()));
		REQUIRE(rig.finished());
		CHECK(rig.ended(FwOutcome::TransferFailed));
		CHECK((rig.blocks() == Blocks{ 1 }));
		CHECK(rig.count(kAbort) == 1);
	}
	for (uint32_t bad : { 4u, 5u, 0xFFFFFFFFu }) {             // the same for block 0
		Rig rig;
		rig.hook = [&rig, bad](const Req& r) {
			if (r.id != kData || r.block != 0) return false;
			rig.stored(r.tid, FwResult::WrongBlock, bad);
			return true;
		};
		REQUIRE(rig.start(Rig::options()));
		REQUIRE(rig.finished());
		CHECK(rig.ended(FwOutcome::TransferFailed));
		CHECK((rig.blocks() == Blocks{ 1, 2, 3, 0 }));
		CHECK(rig.count(kAbort) == 1);
	}
}

TEST(fw2_client_open_slow_and_lost) {
	{   // the reply takes longer than replyTimeoutMs, less than openTimeoutMs
		Rig rig;
		rig.hook = [&rig](const Req& r) {
			if (r.id != kOpen) return false;
			rig.session = 77;
			rig.length = r.length;
			CCMessage::FwUpdateReply m;
			m.set(FwResult::Ok, 77);
			rig.delayed.emplace_back(Clock::now() + std::chrono::milliseconds(5500), Rig::pack(m, r.tid));
			return true;
		};
		FwUpdateOptions o = Rig::options();
		o.openTimeoutMs = 10000;
		REQUIRE(rig.start(o));
		REQUIRE(rig.finished());
		CHECK(rig.ended(FwOutcome::Success));
		CHECK(rig.count(kOpen) == 1);
	}
	{   // the reply is lost: the same session comes back
		Rig rig;
		rig.hook = [&rig](const Req& r) {
			rig.mute = r.id == kOpen && r.nth == 1;
			return false;
		};
		FwUpdateOptions o = Rig::options();
		o.openTimeoutMs = 400;
		REQUIRE(rig.start(o));
		REQUIRE(rig.finished());
		CHECK(rig.ended(FwOutcome::Success));
		CHECK(rig.count(kOpen) == 2 && rig.sessions == 101);
	}
	{
		Rig rig;
		rig.hook = [&rig](const Req& r) {
			if (r.id != kOpen || r.nth != 1) return false;
			rig.opened(r.tid, FwResult::Busy, 0);
			return true;
		};
		REQUIRE(rig.start(Rig::options()));
		REQUIRE(rig.finished());
		CHECK(rig.ended(FwOutcome::Success));
		CHECK(rig.count(kOpen) == 2);
	}
	for (uint32_t retries : { 3u, 0u }) {
		Rig rig;
		rig.hook = [&rig](const Req& r) {
			rig.opened(r.tid, FwResult::Busy, 0);
			return true;
		};
		FwUpdateOptions o = Rig::options();
		o.busyRetries = retries;
		REQUIRE(rig.start(o));
		REQUIRE(rig.finished());
		CHECK(rig.ended(FwOutcome::ServerBusy));
		CHECK(rig.count(kOpen) == static_cast<int>(retries) + 1);
		CHECK(rig.count(kAbort) == 0);
	}
}

TEST(fw2_client_errors_and_restarts) {
	for (uint32_t at : { 2u, 0u }) {                           // a data block, block 0
		Rig rig;
		bool lost = false;
		rig.hook = [&rig, &lost, at](const Req& r) {
			if (lost || r.id != kData || r.block != at) return false;
			lost = true;
			rig.session = 0;
			rig.stored(r.tid, FwResult::UnknownSession, at);
			return true;
		};
		REQUIRE(rig.start(Rig::options()));
		REQUIRE(rig.finished());
		CHECK(rig.ended(FwOutcome::Success));
		CHECK(rig.count(kOpen) == 2 && rig.count(kAbort) == 0);
		CHECK((rig.blocks() == (at == 2 ? Blocks{ 1, 2, 1, 2, 3, 0 } : Blocks{ 1, 2, 3, 0, 1, 2, 3, 0 })));
		CHECK(rig.session == 102);
		CHECK(rig.received == rig.image);
	}
	{
		Rig rig;
		rig.hook = [&rig](const Req& r) {
			if (r.id != kData) return false;
			rig.stored(r.tid, FwResult::UnknownSession, 1);
			return true;
		};
		REQUIRE(rig.start(Rig::options()));
		REQUIRE(rig.finished());
		CHECK(rig.ended(FwOutcome::TransferFailed));
		CHECK(rig.count(kOpen) == 4 && rig.count(kAbort) == 0);
	}
	struct OpenCase { FwResult status; uint64_t session; FwOutcome outcome; };
	for (const OpenCase c : { OpenCase{ FwResult::VersionInvalid, 0, FwOutcome::VersionRefused },
			OpenCase{ FwResult::WriteFail, 0, FwOutcome::Rejected },
			OpenCase{ FwResult::DataInvalid, 0, FwOutcome::Rejected },
			OpenCase{ FwResult::Ok, 0, FwOutcome::Rejected },
			OpenCase{ static_cast<FwResult>(200), 5, FwOutcome::Rejected } }) {
		Rig rig;
		rig.hook = [&rig, c](const Req& r) {
			rig.opened(r.tid, c.status, c.session);
			return true;
		};
		REQUIRE(rig.start(Rig::options()));
		REQUIRE(rig.finished());
		CHECK(rig.ended(c.outcome));
		CHECK(rig.log.size() == 1);
		CHECK(rig.done->get().result == c.status);
	}
	for (FwResult bad : { FwResult::WriteFail, FwResult::DataInvalid, FwResult::CrcMismatch,
			static_cast<FwResult>(200) }) {
		Rig rig;
		rig.hook = [&rig, bad](const Req& r) {
			if (r.id != kData) return false;
			rig.stored(r.tid, bad, 1);
			return true;
		};
		REQUIRE(rig.start(Rig::options()));
		REQUIRE(rig.finished());
		CHECK(rig.ended(FwOutcome::TransferFailed));
		CHECK(rig.count(kData) == 1 && rig.count(kAbort) == 1);
		CHECK(rig.log.back().session == rig.session);
	}
	{   // Ok for another block than the one sent
		Rig rig;
		rig.hook = [&rig](const Req& r) {
			if (r.id != kData) return false;
			rig.stored(r.tid, FwResult::Ok, 2);
			return true;
		};
		REQUIRE(rig.start(Rig::options()));
		REQUIRE(rig.finished());
		CHECK(rig.ended(FwOutcome::TransferFailed));
		CHECK(rig.count(kData) == 1 && rig.count(kAbort) == 1);
	}
	{   // Ok for another block than the end block
		Rig rig;
		rig.hook = [&rig](const Req& r) {
			if (r.id != kData || r.block != 0) return false;
			rig.stored(r.tid, FwResult::Ok, 5);
			return true;
		};
		REQUIRE(rig.start(Rig::options()));
		REQUIRE(rig.finished());
		CHECK(rig.ended(FwOutcome::TransferFailed));
		CHECK(rig.done->get().step == FwStep::Finish);
		CHECK(rig.count(kApply) == 0 && rig.count(kAbort) == 1);
	}
	{
		Rig rig;
		rig.hook = [&rig](const Req& r) {
			if (r.id != kApply) return false;
			rig.applied(r.tid, FwResult::UnfinishImage);
			return true;
		};
		REQUIRE(rig.start(Rig::options()));
		REQUIRE(rig.finished());
		CHECK(rig.ended(FwOutcome::ApplyFailed));
		CHECK(rig.count(kApply) == 1 && rig.count(kAbort) == 1);
	}
}

TEST(fw2_client_concludes_by_version) {
	for (FwResult answer : { FwResult::Ongoing, FwResult::UnknownSession }) {
		Rig rig;
		rig.hook = [&rig, answer](const Req& r) {
			if (r.id != kApply) return false;
			rig.applied(r.tid, answer);
			return true;
		};
		REQUIRE(rig.start(Rig::options()));
		REQUIRE(rig.finished());
		CHECK(rig.ended(FwOutcome::Success));
		CHECK((rig.count(kStatus) == 0) == (answer == FwResult::UnknownSession));
	}
	for (uint32_t version : { kOld, 0u }) {
		Rig rig;
		rig.reported = version;
		REQUIRE(rig.start(Rig::options()));
		REQUIRE(rig.finished());
		CHECK(rig.ended(version == 0 ? FwOutcome::Unverified : FwOutcome::VersionMismatch));
		CHECK(rig.done->get().serverVersion == version);
		CHECK(rig.count(infoId()) == 1 && rig.count(kAbort) == 0);
	}
	{   // getdeviceinfo stays silent
		Rig rig;
		rig.hook = [](const Req& r) { return r.id == infoId(); };
		FwUpdateOptions o = Rig::lossy();
		o.maxResends = 1;
		REQUIRE(rig.start(o));
		REQUIRE(rig.finished());
		CHECK(rig.ended(FwOutcome::Unverified));
		CHECK(rig.count(infoId()) == 2);
	}
	for (int good : { 2, 0 }) {                                // a bad body, then a good one or never
		Rig rig;
		rig.hook = [&rig, good](const Req& r) {
			if (r.id != infoId() || r.nth == good) return false;
			rig.badInfo(r.tid);
			return true;
		};
		FwUpdateOptions o = Rig::options();
		o.maxResends = 1;
		REQUIRE(rig.start(o));
		REQUIRE(rig.finished());
		CHECK(rig.ended(good != 0 ? FwOutcome::Success : FwOutcome::Unverified));
		CHECK(rig.count(infoId()) == 2);
	}
	for (bool silent : { true, false }) {                      // no status reply, or Ongoing for ever
		Rig rig;
		rig.hook = [&rig, silent](const Req& r) {
			if (r.id != kStatus) return false;
			if (!silent) rig.status(r.tid, FwResult::Ongoing);
			return true;
		};
		FwUpdateOptions o = silent ? Rig::lossy() : Rig::options();
		o.resultTimeoutMs = 900;
		const Clock::time_point from = Clock::now();
		REQUIRE(rig.start(o));
		REQUIRE(rig.finished());
		CHECK(rig.ended(FwOutcome::ResultTimeout));
		CHECK(Clock::now() - from >= std::chrono::milliseconds(900));
		CHECK(Clock::now() - from < std::chrono::seconds(10));
		CHECK(rig.count(kStatus) >= 2 && rig.count(kAbort) == 1);
	}
	{   // Receiving: the apply did not arrive
		Rig rig;
		rig.hook = [&rig](const Req& r) {
			if (r.id != kStatus) return false;
			rig.status(r.tid, FwResult::Receiving);
			return true;
		};
		FwUpdateOptions o = Rig::options();
		o.maxResends = 2;
		REQUIRE(rig.start(o));
		REQUIRE(rig.finished());
		CHECK(rig.ended(FwOutcome::ApplyFailed));
		CHECK(rig.count(kApply) == 3 && rig.count(kAbort) == 1);
	}
	{   // every apply reply is lost: ask for the status
		Rig rig;
		rig.hook = [&rig](const Req& r) {
			rig.mute = r.id == kApply;
			return false;
		};
		FwUpdateOptions o = Rig::lossy();
		o.maxResends = 1;
		REQUIRE(rig.start(o));
		REQUIRE(rig.finished());
		CHECK(rig.ended(FwOutcome::Success));
		CHECK(rig.count(kApply) == 2 && rig.count(kStatus) == 2);
	}
}

TEST(fw2_client_ends_without_server) {
	{
		Rig rig;
		rig.hook = [](const Req&) { return true; };
		FwUpdateOptions o = Rig::options();
		o.openTimeoutMs = 400;
		REQUIRE(rig.start(o));
		REQUIRE(rig.finished());
		CHECK(rig.ended(FwOutcome::NoReply));
		CHECK(rig.count(kOpen) == 4 && rig.log.size() == 4);
		CHECK(!rig.done->get().hasResult);
	}
	{
		Rig rig;
		rig.hook = [](const Req& r) { return r.id == kData; };
		FwUpdateOptions o = Rig::lossy();
		o.maxResends = 0;
		REQUIRE(rig.start(o));
		REQUIRE(rig.finished());
		CHECK(rig.ended(FwOutcome::NoReply));
		CHECK(rig.count(kData) == 1 && rig.count(kAbort) == 1);
		CHECK(rig.done->get().step == FwStep::Data);
	}
	{
		Rig rig;
		rig.wire->failing.insert(kOpen);
		REQUIRE(rig.start(Rig::options()));
		REQUIRE(rig.finished());
		CHECK(rig.ended(FwOutcome::SendFailed));
		CHECK(rig.wire->tried(kOpen) == 1);
	}
	{
		const std::string empty = testScratchDir() + "fw2_empty.img";
		const std::string fifo = testScratchDir() + "fw2_fifo.img";
		std::ofstream(empty, std::ios::trunc).flush();
		REQUIRE(::mkfifo(fifo.c_str(), 0600) == 0);
		for (const std::string& file : { testScratchDir() + "fw2_missing.img", empty, testScratchDir(), fifo }) {
			Rig rig;
			REQUIRE(rig.start(Rig::options(), file));
			REQUIRE(rig.finished());
			CHECK(rig.ended(FwOutcome::ImageError));
			CHECK(rig.done->get().step == FwStep::Load);
			CHECK(rig.log.empty());
		}
	}
	{   // shutdown in the middle of the transfer
		Rig rig;
		rig.hook = [](const Req& r) { return r.id == kData; };
		FwUpdateOptions o = Rig::options();
		o.replyTimeoutMs = 60000;
		REQUIRE(rig.start(o));
		REQUIRE(rig.pump([&rig] { return rig.count(kData) == 1; }, 10000));
		CHECK(rig.done->calls() == 0);
		rig.shutdown();
		rig.pump([] { return false; }, 50);
		CHECK(rig.done->calls() == 1);
		CHECK(rig.ended(FwOutcome::Cancelled));
		CHECK(rig.count(kAbort) == 1);
	}
}

TEST(fw2_client_wait_bounded) {
	for (bool abortThrows : { false, true }) {
		Rig rig;
		rig.wire->failing.insert(kStatus);                 // sendRequest returns 0 every time
		if (abortThrows) rig.wire->throwing.insert(kAbort);
		else rig.wire->failing.insert(kAbort);
		FwUpdateOptions o = Rig::options();
		o.resultTimeoutMs = 300;
		REQUIRE(rig.start(o));
		REQUIRE(rig.finished());
		CHECK(rig.ended(FwOutcome::ResultTimeout));
		CHECK(rig.wire->tried(kStatus) >= 2 && rig.wire->tried(kAbort) == 1);
		rig.shutdown();
		CHECK(rig.done->calls() == 1);
	}
	{
		Rig rig;
		rig.hook = [](const Req& r) { return r.id == kStatus; };
		FwUpdateOptions o = Rig::options();
		o.replyTimeoutMs = 60000;                          // stays in Wait until the shutdown
		REQUIRE(rig.start(o));
		REQUIRE(rig.pump([&rig] { return rig.count(kStatus) == 1; }, 10000));
		rig.shutdown();
		rig.pump([] { return false; }, 50);
		CHECK(rig.done->calls() == 1);
		CHECK(rig.ended(FwOutcome::Cancelled));
		CHECK(rig.count(kAbort) == 1 && rig.wire->tried(kAbort) == 1);
	}
}

TEST(fw2_client_wait_deadline) {
	{   // the server takes every apply and then says Receiving: one deadline for the command
		Rig rig;
		rig.hook = [&rig](const Req& r) {
			if (r.id != kStatus) return false;
			rig.status(r.tid, FwResult::Receiving);
			return true;
		};
		FwUpdateOptions o = Rig::options();
		o.maxResends = 100000;
		o.resultTimeoutMs = 900;
		const Clock::time_point from = Clock::now();
		REQUIRE(rig.start(o));
		REQUIRE(rig.finished());
		CHECK(rig.ended(FwOutcome::ResultTimeout));
		CHECK(Clock::now() - from >= std::chrono::milliseconds(900));
		CHECK(Clock::now() - from < std::chrono::seconds(10));
		CHECK(rig.count(kApply) >= 2 && rig.count(kAbort) == 1);
	}
	{   // replies of the wrong class in Wait: the next query waits for the interval
		Rig rig;
		rig.hook = [&rig](const Req& r) {
			if (r.id != kStatus) return false;
			rig.applied(r.tid, FwResult::Ok);
			return true;
		};
		FwUpdateOptions o = Rig::options();
		o.statusIntervalMs = 100;
		o.resultTimeoutMs = 900;
		REQUIRE(rig.start(o));
		REQUIRE(rig.finished());
		CHECK(rig.ended(FwOutcome::ResultTimeout));
		CHECK(rig.count(kStatus) >= 2 && rig.count(kStatus) <= 12);
		CHECK(rig.count(kAbort) == 1);
	}
	{   // the apply cannot be sent again: the first one may have arrived
		Rig rig;
		rig.hook = [&rig](const Req& r) {
			if (r.id != kApply) return false;
			std::lock_guard<std::mutex> g(rig.wire->mtx);
			rig.wire->failing.insert(kApply);
			return true;                                   // and its reply is lost
		};
		REQUIRE(rig.start(Rig::lossy()));
		REQUIRE(rig.finished());
		CHECK(rig.ended(FwOutcome::Success));
		CHECK(rig.wire->tried(kApply) == 2);
		CHECK(rig.count(kStatus) == 2 && rig.count(kAbort) == 0);
	}
}

TEST(fw2_client_odd_input) {
	{   // another tid, or a notify, handed to the command does not drive it
		Rig rig;
		bool sent = false;
		rig.hook = [&rig, &sent](const Req& r) {
			if (r.id != kData || r.nth != 1) return false;
			auto other = std::make_unique<CCMessage::FwDataReply>();
			other->set(FwResult::CrcMismatch, 1);
			other->setTID(r.tid + 1000);
			auto notify = std::make_unique<CCMessage::FwUpdateApplyNotify>();
			notify->set(FwResult::ApplyFail, kOld);
			sent = CCWorker::WorkerManagement::sendMessage(rig.ref, std::move(other))
				&& CCWorker::WorkerManagement::sendMessage(rig.ref, std::move(notify));
			return false;                                  // then the real reply
		};
		REQUIRE(rig.start(Rig::options()));
		REQUIRE(rig.finished());
		CHECK(sent);
		CHECK(rig.ended(FwOutcome::Success));
		CHECK((rig.blocks() == Blocks{ 1, 2, 3, 0 }));
	}
	{   // done throws
		Rig rig;
		rig.throwInDone = true;
		REQUIRE(rig.start(Rig::options()));
		REQUIRE(rig.finished());
		CHECK(rig.ended(FwOutcome::Success));
		rig.shutdown();
		CHECK(rig.done->calls() == 1);
	}
	{   // Receiving once: apply again, then the normal end
		Rig rig;
		rig.hook = [&rig](const Req& r) {
			if (r.id != kStatus || r.nth != 1) return false;
			rig.status(r.tid, FwResult::Receiving);
			return true;
		};
		REQUIRE(rig.start(Rig::options()));
		REQUIRE(rig.finished());
		CHECK(rig.ended(FwOutcome::Success));
		CHECK(rig.count(kApply) == 2 && rig.count(kStatus) == 3 && rig.count(kAbort) == 0);
	}
	{   // 0 means the default, for the times and the block size
		Rig rig;
		rig.hook = [&rig](const Req& r) {
			if (r.id != kOpen || r.nth != 1) return false;
			rig.opened(r.tid, FwResult::Busy, 0);
			return true;
		};
		FwUpdateOptions o;
		o.replyTimeoutMs = o.openTimeoutMs = o.busyRetryMs = 0;
		o.finishTimeoutMs = o.statusIntervalMs = o.resultTimeoutMs = 0;
		o.blockSize = 0;
		const Clock::time_point from = Clock::now();
		REQUIRE(rig.start(o));
		REQUIRE(rig.finished());
		CHECK(rig.ended(FwOutcome::Success));
		CHECK((rig.blocks() == Blocks{ 1, 0 }));
		// the busy retry and two status intervals, 2 s each
		CHECK(Clock::now() - from >= std::chrono::milliseconds(5900));
	}
}

// Holds one thread of the blocking pool until released.
struct BlockerCmd : CCCommand::ICommand {
	std::shared_ptr<std::atomic<int>> running;
	std::shared_ptr<std::atomic<bool>> release;
	std::shared_ptr<std::atomic<int>> accepted;            // optional: jobs the pool took
	BlockerCmd(std::shared_ptr<std::atomic<int>> r, std::shared_ptr<std::atomic<bool>> go,
		std::shared_ptr<std::atomic<int>> taken = nullptr)
		: running(std::move(r)), release(std::move(go)), accepted(std::move(taken)) {}
	int onStart(CCWorker::Context& ctx, const CCMessage::IMessage*) override {
		auto r = running;
		auto go = release;
		const uint64_t job = ctx.runBlocking([r, go]() -> std::unique_ptr<CCWorker::JobResult> {
			++*r;
			while (!go->load()) std::this_thread::sleep_for(std::chrono::milliseconds(1));
			return nullptr;
		}, 60000);
		if (job != 0 && accepted) ++*accepted;
		return CMD_CONTINUE;
	}
	int onMessage(CCWorker::Context&, const CCMessage::IMessage&) override { return CMD_CONTINUE; }
	int onTimeout(CCWorker::Context&, uint64_t) override { return CMD_CONTINUE; }
};

TEST(fw2_client_load_not_queued) {
	// One pool thread, busy, and one place in its queue, taken: the image read cannot be queued.
	CCWorker::WorkerConfig config;
	config.numberWorker = 2;
	config.blockingThreads = 1;
	config.blockingQueueLimit = 1;
	Rig rig(10, &config);
	auto running = std::make_shared<std::atomic<int>>(0);
	auto taken = std::make_shared<std::atomic<int>>(0);
	auto release = std::make_shared<std::atomic<bool>>(false);
	struct Release {                                       // before ~Rig: Shutdown() joins the pool
		std::shared_ptr<std::atomic<bool>> go;
		~Release() { go->store(true); }
	} releaser{release};
	REQUIRE(CCWorker::WorkerManagement::create<BlockerCmd>(nullptr, running, release, taken).valid());
	REQUIRE(waitUntil([running] { return running->load() == 1; }, 10000));
	REQUIRE(CCWorker::WorkerManagement::create<BlockerCmd>(nullptr, running, release, taken).valid());
	REQUIRE(waitUntil([taken] { return taken->load() == 2; }, 10000));

	REQUIRE(rig.start(Rig::options()));
	REQUIRE(waitUntil([&rig] { return rig.done->calls() >= 1; }, 10000));
	rig.pump([] { return false; }, 100);
	CHECK(rig.done->calls() == 1);
	CHECK(rig.ended(FwOutcome::Internal));
	CHECK(rig.done->get().step == FwStep::Load);
	CHECK(rig.wire->tried(kOpen) == 0);
	CHECK(rig.wire->tried(infoId()) == 0);
	CHECK(rig.log.empty());
}

TEST(fw2_client_shutdown_points) {
	{   // Load: the read is still queued behind four busy pool threads
		Rig rig;
		auto running = std::make_shared<std::atomic<int>>(0);
		auto release = std::make_shared<std::atomic<bool>>(false);
		for (int i = 0; i < 4; ++i) {
			REQUIRE(CCWorker::WorkerManagement::create<BlockerCmd>(nullptr, running, release).valid());
		}
		REQUIRE(waitUntil([running] { return running->load() == 4; }, 10000));
		REQUIRE(rig.start(Rig::options()));
		std::this_thread::sleep_for(std::chrono::milliseconds(300));   // the command starts
		std::thread releaser([release] {
			// Shutdown() takes the instance, and with it the blocking pool, away first; only then
			// let the pool threads go, so the queued read is dropped and not run.
			waitUntil([] { return !CCWorker::WorkerManagement::hasBlockingPool(); }, 5000);
			std::this_thread::sleep_for(std::chrono::milliseconds(100));
			release->store(true);
		});
		rig.shutdown();                                    // drops the queued read
		releaser.join();
		CHECK(rig.done->calls() == 1);
		CHECK(rig.ended(FwOutcome::Cancelled));
		CHECK(rig.done->get().step == FwStep::Load);
		CHECK(rig.wire->tried(kOpen) == 0);
	}
	struct Point { uint16_t silent; bool busy; FwStep step; int aborts; };
	for (const Point p : { Point{ kOpen, false, FwStep::Open, 0 },
			Point{ kOpen, true, FwStep::Open, 0 },          // waiting to retry after Busy
			Point{ infoId(), false, FwStep::Verify, 0 } }) {
		Rig rig;
		rig.hook = [&rig, p](const Req& r) {
			if (r.id != p.silent) return false;
			if (p.busy) rig.opened(r.tid, FwResult::Busy, 0);
			return true;
		};
		FwUpdateOptions o = Rig::options();
		o.replyTimeoutMs = 60000;
		o.openTimeoutMs = 60000;
		o.busyRetryMs = 60000;
		REQUIRE(rig.start(o));
		REQUIRE(rig.pump([&rig, p] { return rig.count(p.silent) == 1; }, 10000));
		rig.pump([] { return false; }, 100);
		CHECK(rig.done->calls() == 0);
		rig.shutdown();
		rig.pump([] { return false; }, 50);
		CHECK(rig.done->calls() == 1);
		CHECK(rig.ended(FwOutcome::Cancelled));
		CHECK(rig.done->get().step == p.step);
		CHECK(rig.count(kAbort) == p.aborts);
	}
}

TEST(fw2_client_notify_reaches_app) {
	std::mutex mtx;
	std::vector<std::pair<FwResult, uint32_t>> seen;
	Rig rig;
	CCMessaging::registerFwUpdateClient([&](FwResult status, uint32_t version) {
		bool first;
		{
			std::lock_guard<std::mutex> g(mtx);
			seen.emplace_back(status, version);
			first = seen.size() == 1;
		}
		if (first) throw std::runtime_error("notify");
	});
	CCMessage::FwUpdateApplyNotify notify;
	notify.set(FwResult::Ok, kNew);
	const std::vector<uint8_t> good = Rig::pack(notify, 0);
	rig.inject(good);                                          // the handler throws
	std::vector<uint8_t> bad = good;
	bad.push_back(0);
	CCMessage::stampWireLengthAndSeq(bad.data(), static_cast<int>(bad.size()));
	rig.inject(bad);                                           // one byte too long
	notify.set(FwResult::ApplyFail, kOld);
	rig.inject(Rig::pack(notify, 0));
	{
		std::lock_guard<std::mutex> g(mtx);                    // handlers run inside inject()
		REQUIRE(seen.size() == 2);
		CHECK(seen[0].first == FwResult::Ok && seen[0].second == kNew);
		CHECK(seen[1].first == FwResult::ApplyFail && seen[1].second == kOld);
	}

	// readFwClientIni
	const std::string ini = testScratchDir() + "fw2_client.ini";
	auto write = [&ini](const std::string& body) { std::ofstream(ini, std::ios::trunc) << body; };
	write("[fwupdate]\nreply_timeout_ms = 100\nopen_timeout_ms = 600000\nbusy_retries = 0\n"
	      "busy_retry_ms = 250\nmax_resends = 100\nblock_size = 2020\n"
	      "enabled = true\ndir = /tmp/x\nversion = 1.0.0\nmax_image_mb = 1\nsession_timeout_s = 3\n");
	FwUpdateOptions o;
	REQUIRE(CCMessaging::readFwClientIni(ini, o));
	CHECK(o.replyTimeoutMs == 100 && o.openTimeoutMs == 600000 && o.busyRetries == 0);
	CHECK(o.busyRetryMs == 250 && o.maxResends == 100 && o.blockSize == 2020);
	for (const char* line : { "reply_timeout_ms = 99", "open_timeout_ms = 600001", "busy_retries = 101",
			"busy_retry_ms = 0", "max_resends = -1", "block_size = 0", "block_size = 2021" }) {
		write(std::string("[fwupdate]\nbusy_retries = 7\n") + line + "\n");
		FwUpdateOptions kept;
		CHECK(!CCMessaging::readFwClientIni(ini, kept));
		CHECK(kept.busyRetries == 3 && kept.blockSize == 1024);
	}
	write("[other]\n");
	FwUpdateOptions untouched;
	CHECK(CCMessaging::readFwClientIni(ini, untouched) && untouched.blockSize == 1024);
	CHECK(!CCMessaging::readFwClientIni(testScratchDir() + "fw2_no.ini", untouched));
}
