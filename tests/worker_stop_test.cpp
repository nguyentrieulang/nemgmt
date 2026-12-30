// Worker::stopCommand end to end (X14): a command that owns a User timer, a pending request
// (tx) and a pending blocking job returns CMD_STOP. Afterwards nothing of it may be left or
// delivered: the tid is released, the load is back to zero, a late reply and a late job result
// never reach it, and its destructor ran exactly once on the worker thread.
// Every wait has a generous limit and polls a condition; nothing relies on a short sleep.
// The same scenario with an allocation failure injected before CMD_STOP lives in
// ledger_oom_main.cpp (own binary, replaces operator new).
#include "testlib.h"
#include "test_helpers.h"
#include "worker/TidTable.h"

#include <chrono>
#include <condition_variable>
#include <memory>
#include <mutex>
#include <thread>

using CCCommand::CommandRef;
using CCWorker::TidTable;
using CCWorker::WorkerManagement;

namespace {
	constexpr uint64_t kLongMs  = 3600ull * 1000;   // never fires within a test
	constexpr int      kWaitMs  = 10000;

	// The job function blocks here until the test opens it (or 20 s pass, so a failed test cannot hang).
	struct Gate {
		std::mutex              mtx;
		std::condition_variable cv;
		bool                    open = false;
		std::atomic<int>        jobsRun{0};
		void release() {
			{ std::lock_guard<std::mutex> g(mtx); open = true; }
			cv.notify_all();
		}
		void wait() {
			std::unique_lock<std::mutex> lk(mtx);
			cv.wait_for(lk, std::chrono::seconds(20), [this] { return open; });
		}
	};

	// Opens the gate on every way out of a test, so a failed REQUIRE cannot leave Shutdown waiting
	// for the blocked job (up to 20 s).
	struct GateGuard {
		std::shared_ptr<Gate> gate;
		explicit GateGuard(std::shared_ptr<Gate> g) : gate(std::move(g)) {}
		~GateGuard() { gate->release(); }
	};

	size_t liveCommands() {
		auto stats = WorkerManagement::getStats();
		return stats.empty() ? 0 : stats[0].liveCommands;
	}

	// What the command set up in onStart.
	struct Setup {
		std::atomic<uint64_t> tid{0};
		std::atomic<uint64_t> timer{0};
		std::atomic<uint64_t> timer2{0};
		std::atomic<uint64_t> job{0};
		std::atomic<int>      done{0};
	};

	// S14-5: stopCommand destroys the command AFTER mCmds.erase and subLoad. The destructor reads the
	// worker's load: 0 with the new order (the old order, erase() inside the call, gave 1).
	// getStats() from there is safe: the worker thread holds no lock while it destroys a command.
	// Only armed for the one stop under test: Shutdown destroys commands too, and must not call in.
	std::atomic<bool> gRecordLive{false};
	std::atomic<long> gLiveAtDtor{-1};
	std::atomic<int>  gDtorSeen{0};

	// Clears the S14-5 recording flag on every way out of a test (a failed REQUIRE included).
	struct RecordGuard {
		RecordGuard() { gRecordLive = false; gLiveAtDtor = -1; gDtorSeen = 0; }
		~RecordGuard() { gRecordLive = false; }
	};

	class LiveProbeCmd : public ProbeCmd {
	public:
		using ProbeCmd::ProbeCmd;
		~LiveProbeCmd() override {
			if (gRecordLive.load()) {
				gLiveAtDtor = static_cast<long>(liveCommands());
				gDtorSeen++;
			}
		}
	};

	CCWorker::WorkerConfig oneWorkerWithPool() {
		CCWorker::WorkerConfig cfg;
		cfg.numberWorker       = 1;
		cfg.blockingThreads    = 1;
		cfg.monitorIntervalMs  = 0;
		cfg.statsLogIntervalMs = 0;
		return cfg;
	}

	// onStart: one User timer (two when twoTimers), one pending request, one pending job.
	std::function<int(CCWorker::Context&, const CCMessage::IMessage*)>
	makeStart(std::shared_ptr<Setup> s, std::shared_ptr<Gate> gate, uint64_t timerMs, bool twoTimers) {
		return [s, gate, timerMs, twoTimers](CCWorker::Context& ctx, const CCMessage::IMessage*) {
			s->timer = ctx.startTimer(timerMs);
			if (twoTimers) s->timer2 = ctx.startTimer(timerMs);
			s->tid = ctx.sendRequest(std::make_unique<TestIpMsg>(0x1002), testPeer(), kLongMs);
			s->job = ctx.runBlocking([gate]() -> std::unique_ptr<CCWorker::JobResult> {
				gate->jobsRun++;
				gate->wait();
				return std::make_unique<IntResult>(1);
			}, kLongMs);
			s->done = 1;
			return CMD_CONTINUE;
		};
	}

	// Everything that must hold once the command is gone.
	void expectGone(bool& _failed, const std::shared_ptr<Probe>& probe, const Setup& s, size_t tidsBase) {
		CHECK(waitUntil([&] { return probe->destroyed == 1; }, kWaitMs));
		CHECK(waitUntil([&] { return liveCommands() == 0; }, kWaitMs));
		CHECK(TidTable::size() == tidsBase);                          // the pending tx released its tid
		CHECK(!TidTable::find(s.tid.load()).has_value());
		std::lock_guard<std::mutex> g(probe->mtx);
		REQUIRE(probe->startTids.size() == 1);
		REQUIRE(probe->destructorTids.size() == 1);                   // destroyed exactly once ...
		CHECK(probe->destructorTids[0] == probe->startTids[0]);       // ... on its worker thread
		CHECK(probe->destructorTids[0] != std::this_thread::get_id());
	}
}

TEST(stop_command_releases_timer_tx_and_job_and_drops_late_events) {
	const size_t tidsBase = TidTable::size();
	WorkerSession s(oneWorkerWithPool());
	auto sender = std::make_shared<FakeSender>();
	SenderScope scope(sender);
	TestMsg::destroyed = 0;
	TestIpMsg::destroyed = 0;
	IntResult::destroyed = 0;
	auto probe = std::make_shared<Probe>();
	auto setup = std::make_shared<Setup>();
	auto gate  = std::make_shared<Gate>();
	GateGuard gateGuard(gate);
	probe->startHook = makeStart(setup, gate, kLongMs, false);
	// startRet CONTINUE; any callback after the start (the message below) returns CMD_STOP.
	RecordGuard recordGuard;
	CommandRef ref = WorkerManagement::create<LiveProbeCmd>(nullptr, probe, CMD_CONTINUE, CMD_STOP);
	REQUIRE(ref.valid());
	REQUIRE(waitUntil([&] { return setup->done == 1; }, kWaitMs));
	REQUIRE(setup->tid != 0);
	REQUIRE(setup->timer != 0);
	REQUIRE(setup->job != 0);
	CHECK(liveCommands() == 1);
	CHECK(TidTable::size() == tidsBase + 1);
	CHECK(TidTable::find(setup->tid.load()).has_value());
	REQUIRE(waitUntil([&] { return gate->jobsRun == 1; }, kWaitMs));      // the job is running (blocked)

	gRecordLive = true;
	REQUIRE(WorkerManagement::sendMessage(ref, std::make_unique<TestMsg>(1)));   // onMessage -> CMD_STOP
	expectGone(_failed, probe, *setup, tidsBase);
	CHECK(waitUntil([&] { return gDtorSeen == 1; }, kWaitMs));
	gRecordLive = false;
	CHECK(gLiveAtDtor == 0);              // S14-5: erase and subLoad happened before the destructor
	CHECK(probe->messages == 1);

	// A reply for the stopped command's tid is dropped (and freed), never delivered.
	TestIpMsg::destroyed = 0;
	WorkerManagement::deliverReply(ref, setup->tid.load(),
	                               std::make_unique<TestIpMsg>(0x2002, setup->tid.load()));
	CHECK(waitUntil([&] { return TestIpMsg::destroyed == 1; }, kWaitMs));
	// The job finishes after the command is gone: its result is dropped (freed), never delivered.
	gate->release();
	CHECK(waitUntil([&] { return IntResult::destroyed == 1; }, kWaitMs));
	CHECK(probe->messages == 1);          // only the CMD_STOP message ever reached the command
	CHECK(probe->jobResults == 0);
	CHECK(probe->jobTimeouts == 0);
	CHECK(probe->timeouts == 0);
	CHECK(probe->replyTimeouts == 0);
	CHECK(probe->shutdowns == 0);
	CHECK(probe->destroyed == 1);
	CHECK(TidTable::size() == tidsBase);
}

// CMD_STOP from onTimeout: a second timer of the same command is due in the same turn and must
// not fire any more; tx and job are cleaned up as above.
TEST(stop_from_timeout_cancels_sibling_timer_and_cleans_tx_and_job) {
	const size_t tidsBase = TidTable::size();
	WorkerSession s(oneWorkerWithPool());
	auto sender = std::make_shared<FakeSender>();
	SenderScope scope(sender);
	IntResult::destroyed = 0;
	auto probe = std::make_shared<Probe>();
	auto setup = std::make_shared<Setup>();
	auto gate  = std::make_shared<Gate>();
	GateGuard gateGuard(gate);
	probe->startHook = makeStart(setup, gate, 0, true);       // both timers 0 ms: due in the same turn
	RecordGuard recordGuard;
	gRecordLive = true;                   // the stop comes from the timer: armed from the start
	CommandRef ref = WorkerManagement::create<LiveProbeCmd>(nullptr, probe, CMD_CONTINUE, CMD_STOP);
	REQUIRE(ref.valid());
	REQUIRE(waitUntil([&] { return setup->done == 1; }, kWaitMs));
	REQUIRE(waitUntil([&] { return probe->timeouts >= 1; }, kWaitMs));   // onTimeout returns CMD_STOP
	expectGone(_failed, probe, *setup, tidsBase);
	CHECK(waitUntil([&] { return gDtorSeen == 1; }, kWaitMs));
	gRecordLive = false;
	CHECK(gLiveAtDtor == 0);              // S14-5
	CHECK(probe->timeouts == 1);          // the sibling timer was cancelled with the command
	gate->release();
	CHECK(waitUntil([&] { return IntResult::destroyed == 1; }, kWaitMs));
	CHECK(probe->jobResults == 0);
	CHECK(probe->jobTimeouts == 0);
	CHECK(probe->replyTimeouts == 0);
	CHECK(probe->timeouts == 1);
	CHECK(TidTable::size() == tidsBase);
}
