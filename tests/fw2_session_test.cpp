// firmwaremgmt module (LLD-fw-update-v2-server.md 4.1-4.7): the session table, the store right,
// the session limit and the file store. No sockets and no workers: FirmwareMgmt is called directly,
// threads of the test stand in for the blocking pool, the peers are only address objects.
#include <fcntl.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#include <atomic>
#include <chrono>
#include <fstream>
#include <iterator>
#include <memory>
#include <stdexcept>
#include <string>
#include <thread>
#include <type_traits>
#include <utility>
#include <vector>

#include "testlib.h"
#include "stdout_capture.h"
#include "../platform/firmwaremgmt/FileFirmwareStore.h"
#include "../platform/firmwaremgmt/FirmwareMgmt.h"
#include "../platform/firmwaremgmt/FirmwareUpdateSession.h"
#include "../platform/firmwaremgmt/FwMgmtConfig.h"
#include "../platform/message/FwVersion.h"
#include "../platform/peermgmt/LocalPeerMgmt.h"
#include "../platform/peermgmt/PeerMgmt.h"
#include "../platform/peermgmt/UdpPeer.h"
#include "../platform/utils/crc32.h"

using CCFirmware::FileFirmwareStore;
using CCFirmware::FileFirmwareStoreConfig;
using CCFirmware::FirmwareMgmt;
using CCFirmware::FwAction;
using CCFirmware::FwAnswer;
using CCFirmware::FwImageInfo;
using CCFirmware::FwStoreResult;
using CCMessage::FwResult;
using CCPeer::LocalPeerMgmt;
using CCPeer::PeerPtr;

// What the module decided in a job cannot be assigned from outside it.
#define FW_JOB_READ_ONLY(getter) static_assert( \
	!std::is_assignable<decltype(std::declval<CCFirmware::FwStoreJob&>().getter()), \
		decltype(std::declval<CCFirmware::FwStoreJob&>().getter())>::value, #getter " is assignable")
FW_JOB_READ_ONLY(op);
FW_JOB_READ_ONLY(length);
FW_JOB_READ_ONLY(crc);
FW_JOB_READ_ONLY(version);
FW_JOB_READ_ONLY(offset);
FW_JOB_READ_ONLY(len);
FW_JOB_READ_ONLY(block);
#undef FW_JOB_READ_ONLY

namespace {
	constexpr uint32_t kOld = 0x01000000, kNew = 0x02000000;
	const std::vector<uint8_t> kImage = { 1, 2, 3, 4, 5, 6, 7, 8, 9, 10 };   // blocks of 4, 4, 2

	enum class Fail { No, Result, Throw };

	// A store whose calls can be held at a gate and made to fail.
	struct FakeStore : CCFirmware::IFirmwareStore {
		std::atomic<bool> holdBegin{false}, holdWrite{false}, holdVerify{false};
		std::atomic<int> begins{0}, writes{0}, verifies{0}, applies{0}, discards{0};
		std::atomic<int> inBegin{0}, inWrite{0}, inVerify{0};
		std::atomic<int> users{0};
		std::atomic<bool> overlapped{false}, staged{false}, sawCancel{false};
		std::atomic<Fail> beginFail{Fail::No}, writeFail{Fail::No}, verifyFail{Fail::No}, applyFail{Fail::No};
		std::atomic<FwStoreResult> beginResult{FwStoreResult::kIoError};
		std::atomic<FwStoreResult> verifyResult{FwStoreResult::kCrcMismatch};

		struct Use {
			FakeStore& s;
			explicit Use(FakeStore& store) : s(store) { if (++s.users != 1) s.overlapped = true; }
			~Use() { --s.users; }
		};

		FwStoreResult begin(uint32_t) override {
			Use use(*this);
			++begins;
			++inBegin;
			waitUntil([this] { return !holdBegin.load(); }, 10000);
			if (beginFail == Fail::Throw) throw std::runtime_error("begin");
			if (beginFail == Fail::Result) return beginResult;
			staged = true;
			return FwStoreResult::kOk;
		}
		FwStoreResult write(uint32_t, const uint8_t*, size_t) override {
			Use use(*this);
			++writes;
			++inWrite;
			waitUntil([this] { return !holdWrite.load(); }, 10000);
			if (writeFail == Fail::Throw) throw std::runtime_error("write");
			return writeFail == Fail::Result ? FwStoreResult::kIoError : FwStoreResult::kOk;
		}
		FwStoreResult verify(uint32_t, uint32_t, const std::atomic<bool>& cancel) override {
			Use use(*this);
			++verifies;
			++inVerify;
			waitUntil([&] { return !holdVerify.load() || cancel.load(); }, 10000);
			if (cancel.load()) {
				sawCancel = true;
				return FwStoreResult::kCancelled;
			}
			return verifyFail == Fail::Result ? verifyResult.load() : FwStoreResult::kOk;
		}
		FwStoreResult apply(uint32_t) override {
			Use use(*this);
			++applies;
			if (applyFail == Fail::Throw) throw std::runtime_error("apply");
			return applyFail == Fail::Result ? FwStoreResult::kIoError : FwStoreResult::kOk;
		}
		FwStoreResult discard() override {
			Use use(*this);
			++discards;
			staged = false;
			return FwStoreResult::kOk;
		}
		uint32_t runningVersion() override { return kOld; }
	};

	PeerPtr udp(uint16_t port) {
		auto peer = std::make_shared<CCPeer::UdpPeer>(1);
		if (!peer->setAddress("127.0.0.1")) return PeerPtr();
		peer->setPort(port);
		return peer;
	}

	// The module with a fake store; empty again at the end, also when a REQUIRE fails.
	struct Rig {
		std::shared_ptr<FakeStore> store = std::make_shared<FakeStore>();
		PeerPtr a = udp(1001), b = udp(1002);
		std::thread worker;                  // one held store call
		FwAnswer late;                       // its answer, read after join()
		bool ready = false;

		explicit Rig(uint64_t sessionMs = 300000) {
			FirmwareMgmt::Reset();
			CCPeer::PeerMgmt::Reset();
			CCPeer::LocalPeerInfo info;
			info.peerId = 7;
			info.fwVersion = kOld;
			LocalPeerMgmt::load(info);
			CCFirmware::FwMgmtConfig cfg;
			cfg.store = store;
			auto counter = std::make_shared<std::atomic<uint32_t>>(0);
			cfg.random32 = [counter] { return ++*counter; };
			cfg.maxImageSize = 1000;
			cfg.sessionTimeoutMs = sessionMs;
			ready = FirmwareMgmt::Init(cfg);
		}
		~Rig() {
			release();
			join();
			FirmwareMgmt::Reset();
			CCPeer::PeerMgmt::Reset();
		}
		void release() { store->holdBegin = store->holdWrite = store->holdVerify = false; }
		void join() { if (worker.joinable()) worker.join(); }
	};

	FwImageInfo image(uint32_t version = kNew, uint32_t length = 0) {
		FwImageInfo info;
		info.version = version;
		info.length = length ? length : static_cast<uint32_t>(kImage.size());
		info.crc = CCUtils::crc32(kImage.data(), kImage.size());
		return info;
	}

	bool isReply(const FwAnswer& x, FwResult status, uint32_t block = 0) {
		return x.action == FwAction::Reply && x.status == status && x.block == block && !x.job;
	}
	bool isDrop(const FwAnswer& x) { return x.action == FwAction::Drop && !x.job; }
	bool isRun(const FwAnswer& x) { return x.action == FwAction::Run && x.job != nullptr; }

	std::vector<uint8_t> blockData(uint32_t block) {
		if (block == 0) return {};
		const size_t from = (block - 1) * 4;
		return std::vector<uint8_t>(kImage.begin() + from,
			kImage.begin() + std::min(from + 4, kImage.size()));
	}

	FwAnswer accept(uint64_t session, const PeerPtr& from, uint32_t block, const std::vector<uint8_t>& data) {
		return FirmwareMgmt::acceptBlock(session, from, block, static_cast<uint16_t>(data.size()), data.size());
	}

	// accept + the blocking part, as a command does.
	FwAnswer send(uint64_t session, const PeerPtr& from, uint32_t block) {
		const std::vector<uint8_t> data = blockData(block);
		FwAnswer x = accept(session, from, block, data);
		if (!isRun(x)) return x;
		return FirmwareMgmt::storeBlock(*x.job, data);
	}

	// 0 on failure.
	uint64_t openSession(const PeerPtr& from, const FwImageInfo& info) {
		FwAnswer x = FirmwareMgmt::acceptOpen(info, from);
		if (!isRun(x)) return 0;
		const FwAnswer done = FirmwareMgmt::open(*x.job);
		return isReply(done, FwResult::Ok) ? done.session : 0;
	}

	bool sendBlocks(uint64_t session, const PeerPtr& from, uint32_t last) {
		for (uint32_t block = 1; block <= last; ++block) {
			if (!isReply(send(session, from, block), FwResult::Ok, block)) return false;
		}
		return true;
	}

	// Starts a store call on the rig thread and returns once it is inside the held store.
	bool holdBlock(Rig& rig, uint64_t session, uint32_t block) {
		std::atomic<bool>& gate = block ? rig.store->holdWrite : rig.store->holdVerify;
		std::atomic<int>& inside = block ? rig.store->inWrite : rig.store->inVerify;
		gate = true;
		const int before = inside;
		const std::vector<uint8_t> data = blockData(block);
		FwAnswer x = accept(session, rig.a, block, data);
		if (!isRun(x)) return false;
		rig.join();
		rig.worker = std::thread([&rig, job = std::move(x.job), data] {
			rig.late = FirmwareMgmt::storeBlock(*job, data);
		});
		return waitUntil([&] { return inside.load() > before; });
	}

	bool holdOpen(Rig& rig, const FwImageInfo& info) {
		rig.store->holdBegin = true;
		const int before = rig.store->inBegin;
		FwAnswer x = FirmwareMgmt::acceptOpen(info, rig.a);
		if (!isRun(x)) return false;
		rig.worker = std::thread([&rig, job = std::move(x.job)] { rig.late = FirmwareMgmt::open(*job); });
		return waitUntil([&] { return rig.store->inBegin.load() > before; });
	}

	// Columns I, opening and I-old of the table: every block, apply, status and abort.
	bool noSession(uint64_t session, const PeerPtr& from) {
		return isReply(accept(session, from, 1, blockData(1)), FwResult::UnknownSession)
			&& isReply(accept(session, from, 0, {}), FwResult::UnknownSession)
			&& isReply(FirmwareMgmt::acceptApply(session, from), FwResult::UnknownSession)
			&& FirmwareMgmt::status(session, from) == FwResult::Idle
			&& FirmwareMgmt::abort(session, from) == FwResult::UnknownSession;
	}

	// Wrong number, wrong address, no address, number 0.
	bool strangersRefused(uint64_t session, const Rig& rig) {
		return noSession(session + 1, rig.a) && noSession(session, rig.b) && noSession(session, PeerPtr())
			&& noSession(0, rig.a);
	}

	// The session alone, without a cleaner thread: after the limit only the packet can close it.
	struct Bare {
		CCFirmware::FirmwareUpdateSession& s = CCFirmware::FirmwareUpdateSession::instance();
		PeerPtr a = udp(1001);
		Bare(uint64_t sessionMs) {
			FirmwareMgmt::Reset();
			s.start(kOld, 1000, sessionMs);
		}
		~Bare() { s.reset(); }
		// Opens session `number`, with the whole image stored and checked when `full`.
		bool open(uint64_t number, bool full = false) {
			FwAnswer x = s.acceptOpen(image(), a, number);
			if (!isRun(x) || !isReply(s.openDone(*x.job, FwStoreResult::kOk), FwResult::Ok)) return false;
			if (!full) return true;
			x = s.acceptBlock(number, a, 1, 10, 10);
			if (!isRun(x) || !isReply(s.writeDone(*x.job, FwStoreResult::kOk), FwResult::Ok, 1)) return false;
			x = s.acceptBlock(number, a, 0, 0, 0);
			return isRun(x) && isReply(s.verifyDone(*x.job, FwStoreResult::kOk), FwResult::Ok);
		}
	};

	long threadCpuMs() {
		struct timespec t;
		::clock_gettime(CLOCK_THREAD_CPUTIME_ID, &t);
		return static_cast<long>(t.tv_sec) * 1000 + t.tv_nsec / 1000000;
	}

	// Bytes that must never reach the store: replies DataInvalid with the block waited for.
	bool badBytesRefused(uint64_t session, const PeerPtr& a, uint32_t waited) {
		return isReply(FirmwareMgmt::acceptBlock(session, a, 1, 0, 0), FwResult::DataInvalid, waited)
			&& isReply(FirmwareMgmt::acceptBlock(session, a, 1, 4, 3), FwResult::DataInvalid, waited)
			&& isReply(FirmwareMgmt::acceptBlock(session, a, 0, 4, 4), FwResult::DataInvalid, waited)
			&& isReply(FirmwareMgmt::acceptBlock(session, a, 0, 0, 1), FwResult::DataInvalid, waited);
	}
}

TEST(fw2_reply_table) {
	{   // I, opening, R, R-busy, full-unchecked
		Rig rig;
		REQUIRE(rig.ready);
		CHECK(noSession(1, rig.a));
		REQUIRE(holdOpen(rig, image()));
		CHECK(noSession(1, rig.a));
		rig.release();
		rig.join();
		REQUIRE(isReply(rig.late, FwResult::Ok));
		const uint64_t s = rig.late.session;
		REQUIRE(s != 0);
		CHECK(strangersRefused(s, rig));

		// R
		REQUIRE(sendBlocks(s, rig.a, 1));
		CHECK(badBytesRefused(s, rig.a, 2));
		CHECK(isReply(accept(s, rig.a, 1, blockData(1)), FwResult::WrongBlock, 2));
		CHECK(isReply(accept(s, rig.a, 3, blockData(3)), FwResult::WrongBlock, 2));
		CHECK(isReply(accept(s, rig.a, 0xFFFFFFFFu, blockData(1)), FwResult::WrongBlock, 2));
		CHECK(isReply(accept(s, rig.a, 0, {}), FwResult::WrongBlock, 2));
		CHECK(isReply(FirmwareMgmt::acceptBlock(s, rig.a, 2, 2020, 2020), FwResult::DataInvalid, 2));
		CHECK(isReply(FirmwareMgmt::acceptApply(s, rig.a), FwResult::UnfinishImage));
		CHECK(FirmwareMgmt::status(s, rig.a) == FwResult::Receiving);
		CHECK(rig.store->writes == 1);

		// R-busy: every packet of the session is dropped
		REQUIRE(holdBlock(rig, s, 2));
		CHECK(isDrop(accept(s, rig.a, 2, blockData(2))));
		CHECK(isDrop(accept(s, rig.a, 1, blockData(1))));
		CHECK(isDrop(accept(s, rig.a, 0, {})));
		CHECK(isDrop(FirmwareMgmt::acceptBlock(s, rig.a, 2, 4, 3)));
		CHECK(isDrop(FirmwareMgmt::acceptApply(s, rig.a)));
		CHECK(FirmwareMgmt::status(s, rig.a) == FwResult::Receiving);
		CHECK(strangersRefused(s, rig));
		rig.release();
		rig.join();
		CHECK(isReply(rig.late, FwResult::Ok, 2));

		// full, not checked
		CHECK(isReply(send(s, rig.a, 3), FwResult::Ok, 3));
		CHECK(badBytesRefused(s, rig.a, 0));
		CHECK(isReply(accept(s, rig.a, 3, blockData(3)), FwResult::WrongBlock, 0));
		CHECK(isReply(accept(s, rig.a, 1, blockData(1)), FwResult::WrongBlock, 0));
		CHECK(isReply(FirmwareMgmt::acceptApply(s, rig.a), FwResult::UnfinishImage));
		CHECK(rig.store->writes == 3);

		// checked
		CHECK(isReply(send(s, rig.a, 0), FwResult::Ok));
		CHECK(badBytesRefused(s, rig.a, 0));
		CHECK(isReply(accept(s, rig.a, 2, blockData(2)), FwResult::WrongBlock, 0));
		CHECK(isReply(accept(s, rig.a, 0, {}), FwResult::Ok));
		CHECK(FirmwareMgmt::status(s, rig.a) == FwResult::Receiving);
		CHECK(strangersRefused(s, rig));

		// applying (the job is held, not run)
		FwAnswer apply = FirmwareMgmt::acceptApply(s, rig.a);
		REQUIRE(isRun(apply));
		CHECK(apply.job->version() == kNew);
		CHECK(badBytesRefused(s, rig.a, 0));
		CHECK(isReply(accept(s, rig.a, 1, blockData(1)), FwResult::WrongBlock, 0));
		CHECK(isReply(accept(s, rig.a, 0, {}), FwResult::Ok));
		CHECK(isReply(FirmwareMgmt::acceptApply(s, rig.a), FwResult::Ongoing));
		CHECK(FirmwareMgmt::status(s, rig.a) == FwResult::Ongoing);
		CHECK(FirmwareMgmt::abort(s, rig.a) == FwResult::Ongoing);
		CHECK(FirmwareMgmt::status(s, rig.a) == FwResult::Ongoing);
		CHECK(strangersRefused(s, rig));
		CHECK(rig.store->writes == 3);
		CHECK(rig.store->verifies == 1);
	}
	{   // I-old, and abort in R, R-busy, full and checked
		Rig rig;
		REQUIRE(rig.ready);
		uint64_t s = openSession(rig.a, image());
		REQUIRE(s != 0);
		REQUIRE(holdBlock(rig, s, 1));
		CHECK(FirmwareMgmt::abort(s, rig.a) == FwResult::Ok);
		CHECK(noSession(s, rig.a));
		CHECK(isReply(FirmwareMgmt::acceptOpen(image(), rig.a), FwResult::Busy));
		rig.release();
		rig.join();
		CHECK(isReply(rig.late, FwResult::UnknownSession));
		for (uint32_t blocks : { 0u, 1u, 3u, 4u }) {           // 4: checked too
			REQUIRE(waitUntil([&] { return (s = openSession(rig.a, image())) != 0; }));
			REQUIRE(sendBlocks(s, rig.a, std::min(blocks, 3u)));
			if (blocks == 4) REQUIRE(isReply(send(s, rig.a, 0), FwResult::Ok));
			CHECK(FirmwareMgmt::abort(s, rig.a) == FwResult::Ok);
			CHECK(noSession(s, rig.a));
		}
		CHECK(!rig.store->overlapped);
	}
}

TEST(fw2_open_refused) {
	Rig rig;
	REQUIRE(rig.ready);
	FwImageInfo info = image();
	for (uint32_t length : { 0u, 0xFFFFFFFFu, 1001u }) {
		info.length = length;
		const FwAnswer x = FirmwareMgmt::acceptOpen(info, rig.a);
		CHECK(isReply(x, FwResult::DataInvalid));
		CHECK(x.session == 0);
	}
	for (uint32_t version : { kOld, kOld - 1, 0u }) {
		const FwAnswer x = FirmwareMgmt::acceptOpen(image(version), rig.a);
		CHECK(isReply(x, FwResult::VersionInvalid));
		CHECK(x.session == 0);
	}
	CHECK(isDrop(FirmwareMgmt::acceptOpen(image(), PeerPtr())));
	CHECK(isDrop(FirmwareMgmt::acceptOpen(image(), std::make_shared<CCPeer::UdpPeer>(1))));   // no address
	CHECK(rig.store->begins == 0);

	const FwStoreResult results[] = { FwStoreResult::kNoSpace, FwStoreResult::kIoError };
	for (int round = 0; round < 3; ++round) {
		rig.store->beginFail = round == 2 ? Fail::Throw : Fail::Result;
		if (round < 2) rig.store->beginResult = results[round];
		const int discards = rig.store->discards;
		FwAnswer x = FirmwareMgmt::acceptOpen(image(), rig.a);
		REQUIRE(isRun(x));
		const FwAnswer done = FirmwareMgmt::open(*x.job);
		CHECK(isReply(done, FwResult::WriteFail));
		CHECK(done.session == 0);
		CHECK(rig.store->discards == discards + 1);       // a failed begin() leaves nothing behind
	}
	rig.store->beginFail = Fail::No;
	CHECK(openSession(rig.b, image()) != 0);             // nothing was left behind
}

TEST(fw2_open_repeat) {
	Rig rig;
	REQUIRE(rig.ready);
	REQUIRE(holdOpen(rig, image()));
	CHECK(isDrop(FirmwareMgmt::acceptOpen(image(), rig.a)));
	CHECK(isReply(FirmwareMgmt::acceptOpen(image(), rig.b), FwResult::Busy));
	FwImageInfo other = image(kNew + 1);
	CHECK(isReply(FirmwareMgmt::acceptOpen(other, rig.a), FwResult::Busy));
	other = image(kNew, 9);
	CHECK(isReply(FirmwareMgmt::acceptOpen(other, rig.a), FwResult::Busy));
	other = image();
	++other.crc;
	CHECK(isReply(FirmwareMgmt::acceptOpen(other, rig.a), FwResult::Busy));
	rig.release();
	rig.join();
	REQUIRE(isReply(rig.late, FwResult::Ok));
	const uint64_t s = rig.late.session;

	const FwAnswer again = FirmwareMgmt::acceptOpen(image(), rig.a);
	CHECK(isReply(again, FwResult::Ok));
	CHECK(again.session == s);
	CHECK(isReply(FirmwareMgmt::acceptOpen(other, rig.a), FwResult::Busy));
	CHECK(isReply(FirmwareMgmt::acceptOpen(image(), rig.b), FwResult::Busy));
	CHECK(rig.store->begins == 1);
	REQUIRE(sendBlocks(s, rig.a, 1));
	const FwAnswer late = FirmwareMgmt::acceptOpen(image(), rig.a);
	CHECK(isReply(late, FwResult::Busy));
	CHECK(late.session == 0);
}

TEST(fw2_open_job_rejected) {
	{   // a job older than Reset() + Init() gives back nothing that is not its own
		FwAnswer old;
		{
			Rig rig;
			REQUIRE(rig.ready);
			const uint64_t s = openSession(rig.a, image());
			REQUIRE(s != 0);
			old = accept(s, rig.a, 1, blockData(1));
			REQUIRE(isRun(old));
		}
		Rig rig;                                             // Reset() and Init() again
		REQUIRE(rig.ready);
		const uint64_t s = openSession(rig.a, image());
		REQUIRE(s != 0);
		const FwAnswer held = accept(s, rig.a, 1, blockData(1));
		REQUIRE(isRun(held));
		old = FwAnswer();                                    // must not free the right `held` has
		CHECK(isDrop(accept(s, rig.a, 1, blockData(1))));
	}
	Rig rig;
	REQUIRE(rig.ready);
	// Each answer, and with it the job, is destroyed without having run.
	CHECK(isRun(FirmwareMgmt::acceptOpen(image(), rig.a)));
	CHECK(isRun(FirmwareMgmt::acceptOpen(image(), rig.a)));
	CHECK(isRun(FirmwareMgmt::acceptOpen(image(), rig.b)));
	CHECK(rig.store->begins == 0);
	CHECK(openSession(rig.a, image()) != 0);
}

TEST(fw2_block_repeat_written_once) {
	Rig rig;
	REQUIRE(rig.ready);
	const uint64_t s = openSession(rig.a, image());
	REQUIRE(s != 0);
	CHECK(isReply(send(s, rig.a, 1), FwResult::Ok, 1));
	CHECK(isReply(send(s, rig.a, 1), FwResult::WrongBlock, 2));
	CHECK(isReply(send(s, rig.a, 3), FwResult::WrongBlock, 2));
	CHECK(isReply(send(s, rig.a, 2), FwResult::Ok, 2));
	CHECK(isReply(send(s, rig.a, 3), FwResult::Ok, 3));
	CHECK(isReply(send(s, rig.a, 3), FwResult::WrongBlock, 0));      // the last reply was lost
	CHECK(rig.store->writes == 3);
	CHECK(isReply(send(s, rig.a, 0), FwResult::Ok));
	CHECK(isReply(send(s, rig.a, 0), FwResult::Ok));
	FwAnswer apply = FirmwareMgmt::acceptApply(s, rig.a);
	REQUIRE(isRun(apply));
	CHECK(isReply(send(s, rig.a, 0), FwResult::Ok));
	CHECK(rig.store->verifies == 1);

	FwResult result = FwResult::Busy;
	CHECK(!FirmwareMgmt::applyResult(apply.job, result));
	FirmwareMgmt::finishApply(apply.job);                            // not done: nothing
	CHECK(FirmwareMgmt::restartRequests() == 0);
	CHECK(FirmwareMgmt::apply(*apply.job) == FwResult::Ok);
	CHECK(FirmwareMgmt::applyResult(apply.job, result));
	CHECK(result == FwResult::Ok);
	CHECK(FirmwareMgmt::status(s, rig.a) == FwResult::Idle);
	CHECK(FirmwareMgmt::runningVersion() == kNew);
	CHECK(LocalPeerMgmt::info().fwVersion == kNew);

	// A later session is applied before finishApply: the restart still names the job's version.
	const uint64_t later = openSession(rig.a, image(kNew + 1));
	REQUIRE(later != 0);
	REQUIRE(sendBlocks(later, rig.a, 3));
	REQUIRE(isReply(send(later, rig.a, 0), FwResult::Ok));
	const FwAnswer laterApply = FirmwareMgmt::acceptApply(later, rig.a);
	REQUIRE(isRun(laterApply));
	REQUIRE(FirmwareMgmt::apply(*laterApply.job) == FwResult::Ok);
	REQUIRE(FirmwareMgmt::runningVersion() == kNew + 1);

	StdoutCapture capture;
	FirmwareMgmt::finishApply(apply.job);
	FirmwareMgmt::finishApply(apply.job);
	const std::string log = capture.stop();
	CHECK(log.find("after applying version " + CCMessage::formatFwVersion(kNew) + " ") != std::string::npos);
	CHECK(FirmwareMgmt::restartRequests() == 1);
	CHECK(isReply(FirmwareMgmt::acceptOpen(image(kNew), rig.a), FwResult::VersionInvalid));
	CHECK(openSession(rig.a, image(kNew + 2)) != 0);                 // while the old job still exists
}

TEST(fw2_bad_image_closes_session) {
	Rig rig;
	REQUIRE(rig.ready);
	int discards = rig.store->discards;
	auto closed = [&](uint64_t s) {
		const bool ok = rig.store->discards == ++discards && FirmwareMgmt::status(s, rig.a) == FwResult::Idle;
		discards = rig.store->discards;
		return ok;
	};

	for (FwStoreResult bad : { FwStoreResult::kCrcMismatch, FwStoreResult::kIoError }) {
		const uint64_t s = openSession(rig.a, image());
		REQUIRE(s != 0);
		REQUIRE(sendBlocks(s, rig.a, 3));
		rig.store->verifyFail = Fail::Result;
		rig.store->verifyResult = bad;
		CHECK(isReply(send(s, rig.a, 0),
			bad == FwStoreResult::kCrcMismatch ? FwResult::CrcMismatch : FwResult::WriteFail));
		CHECK(closed(s));
		rig.store->verifyFail = Fail::No;
	}
	for (Fail how : { Fail::Result, Fail::Throw }) {
		const uint64_t s = openSession(rig.a, image());
		REQUIRE(s != 0);
		rig.store->writeFail = how;
		CHECK(isReply(send(s, rig.a, 1), FwResult::WriteFail, 1));
		CHECK(closed(s));
		rig.store->writeFail = Fail::No;
	}
	for (Fail how : { Fail::Result, Fail::Throw }) {
		const uint64_t s = openSession(rig.a, image());
		REQUIRE(s != 0);
		REQUIRE(sendBlocks(s, rig.a, 3));
		REQUIRE(isReply(send(s, rig.a, 0), FwResult::Ok));
		FwAnswer apply = FirmwareMgmt::acceptApply(s, rig.a);
		REQUIRE(isRun(apply));
		rig.store->applyFail = how;
		CHECK(FirmwareMgmt::apply(*apply.job) == FwResult::ApplyFail);
		CHECK(closed(s));
		FirmwareMgmt::finishApply(apply.job);
		CHECK(FirmwareMgmt::restartRequests() == 0);
		CHECK(FirmwareMgmt::runningVersion() == kOld);
		CHECK(LocalPeerMgmt::info().fwVersion == kOld);
		rig.store->applyFail = Fail::No;
	}
	CHECK(openSession(rig.a, image()) != 0);
}

TEST(fw2_drop_while_store_busy) {
	Rig rig;
	REQUIRE(rig.ready);
	const uint64_t s = openSession(rig.a, image());
	REQUIRE(s != 0);

	// jobs destroyed without having run give the right back
	CHECK(isRun(accept(s, rig.a, 1, blockData(1))));
	{   // a job of another kind is not opened
		const FwAnswer x = accept(s, rig.a, 1, blockData(1));
		REQUIRE(isRun(x));
		const int begins = rig.store->begins;
		CHECK(isDrop(FirmwareMgmt::open(*x.job)));
		CHECK(rig.store->begins == begins);
	}
	REQUIRE(holdBlock(rig, s, 1));
	CHECK(isDrop(accept(s, rig.a, 1, blockData(1))));
	CHECK(rig.store->writes == 1);
	rig.release();
	rig.join();
	CHECK(isReply(rig.late, FwResult::Ok, 1));
	CHECK(isReply(send(s, rig.a, 2), FwResult::Ok, 2));
	CHECK(isReply(send(s, rig.a, 3), FwResult::Ok, 3));

	CHECK(isRun(accept(s, rig.a, 0, {})));
	REQUIRE(holdBlock(rig, s, 0));
	CHECK(isDrop(accept(s, rig.a, 0, {})));
	CHECK(rig.store->verifies == 1);
	rig.release();
	rig.join();
	CHECK(isReply(rig.late, FwResult::Ok));

	CHECK(isRun(FirmwareMgmt::acceptApply(s, rig.a)));           // never run
	CHECK(FirmwareMgmt::status(s, rig.a) == FwResult::Receiving);
	CHECK(rig.store->applies == 0);
	FwAnswer apply = FirmwareMgmt::acceptApply(s, rig.a);         // the image is still complete
	REQUIRE(isRun(apply));
	CHECK(FirmwareMgmt::apply(*apply.job) == FwResult::Ok);
	CHECK(!rig.store->overlapped);

	// bytes that are not the ones acceptBlock counted never reach the store
	const uint64_t next = openSession(rig.a, image(kNew + 1));
	REQUIRE(next != 0);
	const int writes = rig.store->writes;
	const int discards = rig.store->discards;
	const FwAnswer block = accept(next, rig.a, 1, blockData(1));
	REQUIRE(isRun(block));
	CHECK(isReply(FirmwareMgmt::storeBlock(*block.job, { 1, 2, 3 }), FwResult::WriteFail, 1));
	CHECK(rig.store->writes == writes);
	CHECK(rig.store->discards == discards + 1);
}

TEST(fw2_abort_during_write) {
	Rig rig;
	REQUIRE(rig.ready);
	uint64_t s = openSession(rig.a, image());
	REQUIRE(s != 0);
	REQUIRE(holdBlock(rig, s, 1));
	int discards = rig.store->discards;
	CHECK(FirmwareMgmt::abort(s, rig.a) == FwResult::Ok);
	CHECK(isReply(FirmwareMgmt::acceptOpen(image(), rig.b), FwResult::Busy));
	CHECK(rig.store->discards == discards);               // not while the write runs
	rig.release();
	rig.join();
	CHECK(isReply(rig.late, FwResult::UnknownSession));
	CHECK(waitUntil([&] { return rig.store->discards == discards + 1; }));

	REQUIRE(waitUntil([&] { return (s = openSession(rig.a, image())) != 0; }));
	REQUIRE(sendBlocks(s, rig.a, 3));
	REQUIRE(holdBlock(rig, s, 0));
	discards = rig.store->discards;
	CHECK(FirmwareMgmt::abort(s, rig.a) == FwResult::Ok);   // the gate stays closed: only cancel
	rig.join();
	CHECK(rig.store->sawCancel);
	CHECK(isReply(rig.late, FwResult::UnknownSession));
	CHECK(waitUntil([&] { return rig.store->discards == discards + 1; }));
	rig.release();

	// abort, then at once a new session: its image is not removed
	for (int round = 0; round < 20; ++round) {
		REQUIRE(waitUntil([&] { return (s = openSession(rig.a, image())) != 0; }));
		CHECK(FirmwareMgmt::abort(s, rig.a) == FwResult::Ok);
		REQUIRE(waitUntil([&] { return (s = openSession(rig.a, image())) != 0; }));
		discards = rig.store->discards;
		std::this_thread::sleep_for(std::chrono::milliseconds(2));
		CHECK(sendBlocks(s, rig.a, 3));
		CHECK(rig.store->staged);
		CHECK(rig.store->discards == discards);
		CHECK(FirmwareMgmt::abort(s, rig.a) == FwResult::Ok);
	}
	CHECK(!rig.store->overlapped);
}

TEST(fw2_session_timeout) {
	using std::chrono::milliseconds;
	using Clock = std::chrono::steady_clock;
	constexpr int kMs = 400;
	{
		Rig rig(kMs);
		REQUIRE(rig.ready);
		// Correct blocks keep coming: they do not move the limit.
		FwImageInfo info = image(kNew, 1000);
		uint64_t s = openSession(rig.a, info);
		REQUIRE(s != 0);
		const auto start = Clock::now();
		const int discards = rig.store->discards;
		uint32_t block = 1;
		FwAnswer x;
		const std::vector<uint8_t> four(4, 0x5A);      // the image of this round is 1000 bytes
		for (;;) {
			x = accept(s, rig.a, block, four);
			if (isRun(x)) x = FirmwareMgmt::storeBlock(*x.job, four);
			if (!isReply(x, FwResult::Ok, block) || Clock::now() - start > milliseconds(5 * kMs)) break;
			++block;
			std::this_thread::sleep_for(milliseconds(20));
		}
		// The packet or the cleaner closes it; a packet may also meet the cleaner's discard.
		CHECK(isReply(x, FwResult::UnknownSession));
		CHECK(block > 1);
		CHECK(Clock::now() - start >= milliseconds(kMs - 50));
		CHECK(Clock::now() - start < milliseconds(3 * kMs));
		CHECK(waitUntil([&] { return rig.store->discards == discards + 1; }));

		// Silence: the cleaner closes on its own.
		REQUIRE(waitUntil([&] { return (s = openSession(rig.a, info)) != 0; }));
		CHECK(waitUntil([&] { return FirmwareMgmt::status(s, rig.a) == FwResult::Idle; }, 3 * kMs));

		// The open repeated after the limit gets a new session, never the old one.
		uint64_t first = 0;
		REQUIRE(waitUntil([&] { return (first = openSession(rig.a, info)) != 0; }));
		std::this_thread::sleep_for(milliseconds(kMs + 20));
		uint64_t second = 0;
		REQUIRE(waitUntil([&] { return (second = openSession(rig.a, info)) != 0; }));
		CHECK(second != first);
	}
	{   // a check of the CRC is running when the time is up
		Rig rig(kMs);
		REQUIRE(rig.ready);
		const uint64_t s = openSession(rig.a, image());
		REQUIRE(s != 0);
		REQUIRE(sendBlocks(s, rig.a, 3));
		REQUIRE(holdBlock(rig, s, 0));
		std::this_thread::sleep_for(milliseconds(kMs + 100));
		CHECK(FirmwareMgmt::status(s, rig.a) == FwResult::Receiving);
		CHECK(isDrop(accept(s, rig.a, 0, {})));
		CHECK(isDrop(FirmwareMgmt::acceptApply(s, rig.a)));
		CHECK(isReply(FirmwareMgmt::acceptOpen(image(), rig.a), FwResult::Busy));    // never Ok
		rig.release();
		rig.join();
		CHECK(isReply(rig.late, FwResult::Ok));
		CHECK(waitUntil([&] { return FirmwareMgmt::status(s, rig.a) == FwResult::Idle; }, 3 * kMs));
	}
	{   // the first block is still being written when the time is up: the repeated open is not Ok
		Rig rig(kMs);
		REQUIRE(rig.ready);
		const uint64_t s = openSession(rig.a, image());
		REQUIRE(s != 0);
		REQUIRE(holdBlock(rig, s, 1));
		std::this_thread::sleep_for(milliseconds(kMs + 100));
		CHECK(isReply(FirmwareMgmt::acceptOpen(image(), rig.a), FwResult::Busy));
		rig.release();
		rig.join();
	}
	{   // the first packet after the limit closes the session itself (no cleaner thread here)
		Bare bare(kMs);
		REQUIRE(bare.open(11));
		std::this_thread::sleep_for(milliseconds(kMs + 20));
		CHECK(isReply(bare.s.acceptBlock(11, bare.a, 1, 4, 4), FwResult::UnknownSession));

		REQUIRE(bare.open(12, true));
		std::this_thread::sleep_for(milliseconds(kMs + 20));
		CHECK(isReply(bare.s.acceptApply(12, bare.a), FwResult::UnknownSession));

		REQUIRE(bare.open(13));
		std::this_thread::sleep_for(milliseconds(kMs + 20));
		const FwAnswer again = bare.s.acceptOpen(image(), bare.a, 14);
		CHECK(isRun(again));                              // a new open, not Ok for the old session
		CHECK(bare.s.status(13, bare.a) == FwResult::Idle);
	}
	{   // the cleaner wakes at the limit, however long its period is
		Bare bare(kMs);
		REQUIRE(bare.open(21));
		const auto start = Clock::now();
		const CCFirmware::FwCleanup work = bare.s.waitForCleanup(milliseconds(5000));
		CHECK(work.expired);
		CHECK(work.discard != nullptr);
		CHECK(Clock::now() - start >= milliseconds(kMs - 50));
		CHECK(Clock::now() - start < milliseconds(3 * kMs));
	}
	{   // past the limit with the store busy: the cleaner sleeps until the release, it does not spin
		Bare bare(kMs);
		REQUIRE(bare.open(31));
		FwAnswer held = bare.s.acceptBlock(31, bare.a, 1, 4, 4);
		REQUIRE(isRun(held));
		std::this_thread::sleep_for(milliseconds(kMs + 20));
		bool expired = false;
		long cpu = -1;
		std::thread cleaner([&] {
			const long before = threadCpuMs();
			expired = bare.s.waitForCleanup(milliseconds(5000)).expired;
			cpu = threadCpuMs() - before;
		});
		std::this_thread::sleep_for(milliseconds(kMs));
		const auto released = Clock::now();
		held = FwAnswer();                                // the job was never run
		cleaner.join();
		CHECK(expired);
		CHECK(Clock::now() - released < milliseconds(kMs));
		CHECK(cpu >= 0 && cpu < kMs / 4);
	}
	{   // Applying is not closed
		Rig rig(kMs);
		REQUIRE(rig.ready);
		const uint64_t s = openSession(rig.a, image());
		REQUIRE(s != 0);
		REQUIRE(sendBlocks(s, rig.a, 3));
		REQUIRE(isReply(send(s, rig.a, 0), FwResult::Ok));
		FwAnswer apply = FirmwareMgmt::acceptApply(s, rig.a);
		REQUIRE(isRun(apply));
		std::this_thread::sleep_for(milliseconds(kMs + 100));
		CHECK(FirmwareMgmt::status(s, rig.a) == FwResult::Ongoing);
		CHECK(FirmwareMgmt::apply(*apply.job) == FwResult::Ok);
	}
	{   // Stop does not wait for the cleaner's period; a stopped module answers nothing
		Rig rig;
		REQUIRE(rig.ready);
		const uint64_t s = openSession(rig.a, image());
		REQUIRE(s != 0);
		REQUIRE(sendBlocks(s, rig.a, 3));
		REQUIRE(holdBlock(rig, s, 0));
		const auto start = Clock::now();
		FirmwareMgmt::Stop();
		CHECK(Clock::now() - start < milliseconds(1000));
		rig.join();                                       // cancelled by Stop
		CHECK(rig.store->sawCancel);
		CHECK(isDrop(rig.late));
		CHECK(isDrop(FirmwareMgmt::acceptOpen(image(), rig.a)));
		CHECK(isDrop(accept(s, rig.a, 0, {})));
		CHECK(isDrop(FirmwareMgmt::acceptApply(s, rig.a)));
	}
}

TEST(fw2_file_store) {
	const std::string root = testScratchDir() + "fw2store";
	const std::string dir = root + "/images";
	const std::string link = root + "/link";
	const std::string victim = root + "/victim";
	REQUIRE(::mkdir(root.c_str(), 0700) == 0);
	// Only fixed names are created, so they can all be removed, however the case ends.
	struct Cleanup {
		std::string root, dir, link, victim;
		~Cleanup() {
			for (const char* name : { "/staged.img", "/current.img", "/running.version", "/running.version.tmp" })
				::unlink((dir + name).c_str());
			::unlink(link.c_str());
			::unlink(victim.c_str());
			::rmdir(dir.c_str());
			::rmdir(root.c_str());
		}
	} cleanup{root, dir, link, victim};

	auto config = [](const std::string& path) {
		FileFirmwareStoreConfig cfg;
		cfg.dir = path;
		cfg.defaultVersion = kOld;
		cfg.maxImageSize = 1000;
		cfg.reserveBytes = 0;
		return cfg;
	};
	CHECK(!FileFirmwareStore(config("relative/dir")).open());
	CHECK(!FileFirmwareStore(config(root + "/../x")).open());
	CHECK(!FileFirmwareStore(config("/")).open());
	REQUIRE(::mkdir(dir.c_str(), 0700) == 0);
	REQUIRE(::symlink(dir.c_str(), link.c_str()) == 0);
	// Only existence is checked: a link to the directory and a group-writable one are accepted.
	CHECK(FileFirmwareStore(config(link)).open());
	REQUIRE(::chmod(dir.c_str(), 0770) == 0);
	CHECK(FileFirmwareStore(config(dir)).open());
	REQUIRE(::chmod(dir.c_str(), 0700) == 0);
	CHECK(!FileFirmwareStore(config(root + "/missing/fw")).open());

	const uint32_t crc = CCUtils::crc32(kImage.data(), kImage.size());
	const uint32_t size = static_cast<uint32_t>(kImage.size());
	std::atomic<bool> go{false}, stop{true};
	struct stat st;
	{
		FileFirmwareStore store(config(dir));
		REQUIRE(store.open());
		CHECK(store.runningVersion() == kOld);
		CHECK(store.discard() == FwStoreResult::kOk);                   // nothing staged
		CHECK(store.begin(1001) == FwStoreResult::kNoSpace);
		CHECK(store.begin(size) == FwStoreResult::kOk);
		REQUIRE(::stat((dir + "/staged.img").c_str(), &st) == 0);
		CHECK((st.st_mode & 0777) == 0600);
		CHECK(store.write(8, kImage.data(), 4) != FwStoreResult::kOk);  // beyond the image
		CHECK(store.apply(kNew) != FwStoreResult::kOk);                 // not verified
		CHECK(store.write(0, kImage.data(), size) == FwStoreResult::kOk);
		CHECK(store.verify(size, crc, stop) == FwStoreResult::kCancelled);
		CHECK(store.verify(size, crc + 1, go) == FwStoreResult::kCrcMismatch);
		CHECK(store.apply(kNew) != FwStoreResult::kOk);
		CHECK(store.verify(size, crc, go) == FwStoreResult::kOk);
		CHECK(store.apply(kNew) == FwStoreResult::kOk);
		CHECK(::stat((dir + "/staged.img").c_str(), &st) != 0);
		REQUIRE(::stat((dir + "/current.img").c_str(), &st) == 0);
		CHECK((st.st_mode & 0777) == 0600);
		CHECK(st.st_size == static_cast<off_t>(size));
		std::ifstream file(dir + "/running.version");
		std::string text;
		std::getline(file, text);
		CHECK(text == "2.0.0");

		CHECK(store.begin(size) == FwStoreResult::kOk);
		CHECK(store.discard() == FwStoreResult::kOk);
		CHECK(::stat((dir + "/staged.img").c_str(), &st) != 0);
		CHECK(::stat((dir + "/current.img").c_str(), &st) == 0);        // untouched
	}
	{
		FileFirmwareStore store(config(dir));
		REQUIRE(store.open());
		CHECK(store.runningVersion() == kNew);
	}
	{   // not enough free space (no overflow with the largest reserve)
		FileFirmwareStoreConfig cfg = config(dir);
		cfg.reserveBytes = UINT64_MAX;
		FileFirmwareStore store(cfg);
		REQUIRE(store.open());
		CHECK(store.begin(size) == FwStoreResult::kNoSpace);
		CHECK(::lstat((dir + "/staged.img").c_str(), &st) != 0);
	}
	{   // a staged.img that is a symlink is replaced, never written through
		REQUIRE(::symlink(victim.c_str(), (dir + "/staged.img").c_str()) == 0);
		std::ofstream(victim) << "keep";
		FileFirmwareStore store(config(dir));
		REQUIRE(store.open());
		CHECK(store.begin(size) == FwStoreResult::kOk);
		CHECK(store.write(0, kImage.data(), size) == FwStoreResult::kOk);
		REQUIRE(::lstat((dir + "/staged.img").c_str(), &st) == 0);
		CHECK(S_ISREG(st.st_mode));
		std::string text;
		std::ifstream file(victim);
		std::getline(file, text);
		CHECK(text == "keep");
		CHECK(store.discard() == FwStoreResult::kOk);
	}
	{
		std::ofstream file(dir + "/running.version");
		file << "not a version\n";
	}
	CHECK(!FileFirmwareStore(config(dir)).open());
}

TEST(fw2_file_store_lock) {
	const std::string dir = testScratchDir() + "fw2lock";
	const std::string staged = dir + "/staged.img";
	REQUIRE(::mkdir(dir.c_str(), 0700) == 0);
	struct Cleanup {
		std::string dir;
		~Cleanup() {
			for (const char* name : { "/staged.img", "/current.img", "/running.version", "/running.version.tmp" })
				::unlink((dir + name).c_str());
			::rmdir(dir.c_str());
		}
	} cleanup{dir};

	FileFirmwareStoreConfig cfg;
	cfg.dir = dir;
	cfg.defaultVersion = kOld;
	cfg.maxImageSize = 1000;
	cfg.reserveBytes = 0;
	const uint32_t size = static_cast<uint32_t>(kImage.size());
	const uint32_t half = size / 2;
	const std::atomic<bool> go{false};
	auto content = [&staged] {
		std::ifstream file(staged, std::ios::binary);
		return std::string(std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>());
	};
	{
		FileFirmwareStore first(cfg);
		REQUIRE(first.open());
		REQUIRE(first.begin(size) == FwStoreResult::kOk);
		REQUIRE(first.write(0, kImage.data(), half) == FwStoreResult::kOk);
		const std::string before = content();
		{
			FileFirmwareStore second(cfg);
			CHECK(!second.open());
		}
		CHECK(content() == before);
		CHECK(!FileFirmwareStore(cfg).open());       // the refused store released nothing
		// The first store is not disturbed.
		CHECK(first.write(half, kImage.data() + half, size - half) == FwStoreResult::kOk);
		CHECK(first.verify(size, CCUtils::crc32(kImage.data(), kImage.size()), go) == FwStoreResult::kOk);
		CHECK(first.apply(kNew) == FwStoreResult::kOk);
	}
	FileFirmwareStore next(cfg);
	CHECK(next.open());                              // unlocked by the destructor
	CHECK(next.runningVersion() == kNew);
}
