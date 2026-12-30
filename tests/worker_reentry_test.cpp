#include "testlib.h"
#include "test_helpers.h"

#include <atomic>
#include <memory>
#include <mutex>
#include <stdexcept>
#include <vector>

#include "worker/TidTable.h"

// X7: a command starts a new transaction (sendRequest) or a new blocking job (runBlocking)
// from inside a result callback: onMessage (reply), onReplyTimeout, onJobResult.
// Each test checks that the new transaction/job is booked, that its result reaches the same
// command exactly once, and that nothing is left in TidTable after the command ended.
// Timeouts that must not fire are long; timeouts that must fire are only waited for, never
// asserted to be short.

namespace {
	using CCWorker::TidTable;

	constexpr int kLongMs = 5000;    // a timeout that must not fire during the test
	constexpr int kFireMs = 40;      // a timeout the test waits for
	constexpr int kWaitMs = 3000;

	// True once every TID this test created is gone again (the ledger erases them
	// when the command stops, possibly just after the destructor ran).
	bool tidsBack(size_t before) {
		return waitUntil([&] { return TidTable::size() == before; }, kWaitMs);
	}

	template <typename T>
	std::vector<T> copyOf(Probe& probe, std::vector<T> Probe::*member) {
		std::lock_guard<std::mutex> g(probe.mtx);
		return probe.*member;
	}

	bool deliverTo(uint64_t tid) {
		auto owner = TidTable::find(tid);
		if (!owner) return false;
		return CCWorker::WorkerManagement::deliverReply(
			*owner, tid, std::make_unique<TestIpMsg>(0x2002, tid));
	}
}

// ---- onMessage (reply) ----

TEST(reentry_reply_callback_sends_request) {
	auto probe = std::make_shared<Probe>();
	std::atomic<uint64_t> tid1{0}, tid2{0};
	std::atomic<int> calls{0};
	probe->startHook = [&](CCWorker::Context& ctx, const CCMessage::IMessage*) {
		tid1 = ctx.sendRequest(std::make_unique<TestIpMsg>(0x1002), testPeer(), kLongMs);
		return CMD_CONTINUE;
	};
	probe->msgHook = [&](CCWorker::Context& ctx, const CCMessage::IMessage&) {
		if (calls.fetch_add(1) == 0) {
			tid2 = ctx.sendRequest(std::make_unique<TestIpMsg>(0x1002), testPeer(), kLongMs);
			return CMD_CONTINUE;
		}
		return CMD_STOP;
	};
	auto sender = std::make_shared<FakeSender>();
	size_t before = TidTable::size();
	SenderScope scope(sender);
	WorkerSession session(1);
	CCWorker::WorkerManagement::create<ProbeCmd>(nullptr, probe, CMD_CONTINUE, CMD_CONTINUE);
	REQUIRE(waitUntil([&] { return tid1.load() != 0; }, kWaitMs));
	REQUIRE(deliverTo(tid1.load()));
	REQUIRE(waitUntil([&] { return tid2.load() != 0; }, kWaitMs));
	CHECK(tid2.load() != tid1.load());
	CHECK(TidTable::find(tid2.load()).has_value());      // booked
	CHECK(!TidTable::find(tid1.load()).has_value());     // matched one is gone
	REQUIRE(deliverTo(tid2.load()));
	REQUIRE(waitUntil([&] { return probe->destroyed.load() == 1; }, kWaitMs));
	CHECK(probe->messages.load() == 2);
	CHECK(probe->replyTimeouts.load() == 0);
	CHECK(sender->copy().size() == 2);
	std::vector<uint64_t> tids = copyOf(*probe, &Probe::messageTids);
	REQUIRE(tids.size() == 2);
	CHECK(tids[0] == tid1.load());
	CHECK(tids[1] == tid2.load());
	CHECK(tidsBack(before));
}

TEST(reentry_reply_callback_runs_blocking_job) {
	auto probe = std::make_shared<Probe>();
	std::atomic<uint64_t> tid1{0}, jobId{0};
	std::atomic<int> value{-1};
	probe->startHook = [&](CCWorker::Context& ctx, const CCMessage::IMessage*) {
		tid1 = ctx.sendRequest(std::make_unique<TestIpMsg>(0x1002), testPeer(), kLongMs);
		return CMD_CONTINUE;
	};
	probe->msgHook = [&](CCWorker::Context& ctx, const CCMessage::IMessage&) {
		jobId = ctx.runBlocking([] { return std::make_unique<IntResult>(9); }, kLongMs);
		return CMD_CONTINUE;
	};
	probe->jobHook = [&](CCWorker::Context&, uint64_t, std::unique_ptr<CCWorker::JobResult> r) {
		auto* ir = dynamic_cast<IntResult*>(r.get());
		value = ir ? ir->v : -2;
		return CMD_STOP;
	};
	auto sender = std::make_shared<FakeSender>();
	size_t before = TidTable::size();
	SenderScope scope(sender);
	WorkerSession session(1);
	CCWorker::WorkerManagement::create<ProbeCmd>(nullptr, probe, CMD_CONTINUE, CMD_CONTINUE);
	REQUIRE(waitUntil([&] { return tid1.load() != 0; }, kWaitMs));
	REQUIRE(deliverTo(tid1.load()));
	REQUIRE(waitUntil([&] { return probe->destroyed.load() == 1; }, kWaitMs));
	CHECK(probe->messages.load() == 1);
	CHECK(probe->jobResults.load() == 1);
	CHECK(probe->jobTimeouts.load() == 0);
	CHECK(value.load() == 9);
	CHECK(jobId.load() != 0);
	std::vector<uint64_t> ids = copyOf(*probe, &Probe::jobIds);
	REQUIRE(ids.size() == 1);
	CHECK(ids[0] == jobId.load());
	CHECK(tidsBack(before));
}

// ---- onReplyTimeout ----

TEST(reentry_reply_timeout_callback_sends_request) {
	auto probe = std::make_shared<Probe>();
	std::atomic<uint64_t> tid1{0}, tid2{0};
	std::atomic<int> calls{0};
	probe->startHook = [&](CCWorker::Context& ctx, const CCMessage::IMessage*) {
		tid1 = ctx.sendRequest(std::make_unique<TestIpMsg>(0x1002), testPeer(), kFireMs);
		return CMD_CONTINUE;
	};
	probe->replyTimeoutHook = [&](CCWorker::Context& ctx, uint64_t) {
		if (calls.fetch_add(1) == 0) {
			tid2 = ctx.sendRequest(std::make_unique<TestIpMsg>(0x1002), testPeer(), kFireMs);
			return CMD_CONTINUE;
		}
		return CMD_STOP;
	};
	auto sender = std::make_shared<FakeSender>();
	size_t before = TidTable::size();
	SenderScope scope(sender);
	WorkerSession session(1);
	CCWorker::WorkerManagement::create<ProbeCmd>(nullptr, probe, CMD_CONTINUE, CMD_CONTINUE);
	REQUIRE(waitUntil([&] { return probe->destroyed.load() == 1; }, kWaitMs));
	CHECK(probe->replyTimeouts.load() == 2);
	CHECK(probe->messages.load() == 0);
	CHECK(tid1.load() != 0);
	CHECK(tid2.load() != 0);
	CHECK(tid2.load() != tid1.load());
	CHECK(sender->copy().size() == 2);
	std::vector<uint64_t> tids = copyOf(*probe, &Probe::replyTimeoutTids);
	REQUIRE(tids.size() == 2);
	CHECK(tids[0] == tid1.load());
	CHECK(tids[1] == tid2.load());
	CHECK(tidsBack(before));
}

TEST(reentry_reply_timeout_callback_runs_blocking_job) {
	auto probe = std::make_shared<Probe>();
	std::atomic<uint64_t> tid1{0}, jobId{0};
	std::atomic<int> value{-1};
	probe->startHook = [&](CCWorker::Context& ctx, const CCMessage::IMessage*) {
		tid1 = ctx.sendRequest(std::make_unique<TestIpMsg>(0x1002), testPeer(), kFireMs);
		return CMD_CONTINUE;
	};
	probe->replyTimeoutHook = [&](CCWorker::Context& ctx, uint64_t) {
		jobId = ctx.runBlocking([] { return std::make_unique<IntResult>(5); }, kLongMs);
		return CMD_CONTINUE;
	};
	probe->jobHook = [&](CCWorker::Context&, uint64_t, std::unique_ptr<CCWorker::JobResult> r) {
		auto* ir = dynamic_cast<IntResult*>(r.get());
		value = ir ? ir->v : -2;
		return CMD_STOP;
	};
	auto sender = std::make_shared<FakeSender>();
	size_t before = TidTable::size();
	SenderScope scope(sender);
	WorkerSession session(1);
	CCWorker::WorkerManagement::create<ProbeCmd>(nullptr, probe, CMD_CONTINUE, CMD_CONTINUE);
	REQUIRE(waitUntil([&] { return probe->destroyed.load() == 1; }, kWaitMs));
	CHECK(probe->replyTimeouts.load() == 1);
	CHECK(probe->jobResults.load() == 1);
	CHECK(probe->jobTimeouts.load() == 0);
	CHECK(value.load() == 5);
	CHECK(jobId.load() != 0);
	std::vector<uint64_t> ids = copyOf(*probe, &Probe::jobIds);
	REQUIRE(ids.size() == 1);
	CHECK(ids[0] == jobId.load());
	CHECK(tidsBack(before));
}

// ---- onJobResult ----

TEST(reentry_job_result_callback_sends_request) {
	auto probe = std::make_shared<Probe>();
	std::atomic<uint64_t> tid2{0};
	probe->startHook = [&](CCWorker::Context& ctx, const CCMessage::IMessage*) {
		ctx.runBlocking([] { return std::make_unique<IntResult>(1); }, kLongMs);
		return CMD_CONTINUE;
	};
	probe->jobHook = [&](CCWorker::Context& ctx, uint64_t, std::unique_ptr<CCWorker::JobResult>) {
		tid2 = ctx.sendRequest(std::make_unique<TestIpMsg>(0x1002), testPeer(), kLongMs);
		return CMD_CONTINUE;
	};
	probe->msgHook = [](CCWorker::Context&, const CCMessage::IMessage&) {
		return CMD_STOP;
	};
	auto sender = std::make_shared<FakeSender>();
	size_t before = TidTable::size();
	SenderScope scope(sender);
	WorkerSession session(1);
	CCWorker::WorkerManagement::create<ProbeCmd>(nullptr, probe, CMD_CONTINUE, CMD_CONTINUE);
	REQUIRE(waitUntil([&] { return tid2.load() != 0; }, kWaitMs));
	CHECK(TidTable::find(tid2.load()).has_value());      // booked
	REQUIRE(deliverTo(tid2.load()));
	REQUIRE(waitUntil([&] { return probe->destroyed.load() == 1; }, kWaitMs));
	CHECK(probe->jobResults.load() == 1);
	CHECK(probe->messages.load() == 1);
	CHECK(probe->replyTimeouts.load() == 0);
	CHECK(sender->copy().size() == 1);
	std::vector<uint64_t> tids = copyOf(*probe, &Probe::messageTids);
	REQUIRE(tids.size() == 1);
	CHECK(tids[0] == tid2.load());
	CHECK(tidsBack(before));
}

TEST(reentry_job_result_callback_runs_blocking_job) {
	auto probe = std::make_shared<Probe>();
	std::atomic<uint64_t> job2{0};
	std::atomic<int> calls{0};
	std::mutex mtx;
	std::vector<int> values;
	probe->startHook = [&](CCWorker::Context& ctx, const CCMessage::IMessage*) {
		ctx.runBlocking([] { return std::make_unique<IntResult>(1); }, kLongMs);
		return CMD_CONTINUE;
	};
	probe->jobHook = [&](CCWorker::Context& ctx, uint64_t, std::unique_ptr<CCWorker::JobResult> r) {
		auto* ir = dynamic_cast<IntResult*>(r.get());
		{
			std::lock_guard<std::mutex> g(mtx);
			values.push_back(ir ? ir->v : -2);
		}
		if (calls.fetch_add(1) == 0) {
			job2 = ctx.runBlocking([] { return std::make_unique<IntResult>(2); }, kLongMs);
			return CMD_CONTINUE;
		}
		return CMD_STOP;
	};
	size_t before = TidTable::size();
	WorkerSession session(1);
	CCWorker::WorkerManagement::create<ProbeCmd>(nullptr, probe, CMD_CONTINUE, CMD_CONTINUE);
	REQUIRE(waitUntil([&] { return probe->destroyed.load() == 1; }, kWaitMs));
	CHECK(probe->jobResults.load() == 2);
	CHECK(probe->jobTimeouts.load() == 0);
	CHECK(job2.load() != 0);
	std::vector<uint64_t> ids = copyOf(*probe, &Probe::jobIds);
	REQUIRE(ids.size() == 2);
	CHECK(ids[0] != ids[1]);
	CHECK(ids[1] == job2.load());
	{
		std::lock_guard<std::mutex> g(mtx);
		REQUIRE(values.size() == 2);
		CHECK(values[0] == 1);
		CHECK(values[1] == 2);
	}
	CHECK(tidsBack(before));
}

// ---- X10: sender throws inside sendRequest ----
// Worker-level chain of the X8 fix: ctx.sendRequest -> TxLedger::sendRequest -> sender throws ->
// the ledger erases the tid and rethrows -> Worker::guarded catches it and stops the command.
// Afterwards TidTable is as before (no leaked TID) and the same worker still runs other commands.

TEST(sender_throw_in_send_request_stops_command_without_leaking_tid) {
	struct ThrowingSender : CCWorker::ISender {
		std::atomic<bool>     armed{true};
		std::atomic<int>      throws{0};
		std::atomic<uint64_t> thrownTid{0};
		std::atomic<bool>     tidWasInTable{false};
		FakeSender            good;
		int send(const CCPeer::IPeer& to, const CCMessage::IIPBaseMessage& msg) override {
			if (armed.load()) {
				thrownTid = msg.getTID();
				tidWasInTable = TidTable::find(msg.getTID()).has_value();   // booked before send
				throws.fetch_add(1);
				throw std::runtime_error("send failed");
			}
			return good.send(to, msg);
		}
	};

	// Declared before SenderScope / WorkerSession: the worker thread captures these by reference,
	// and the session joins it on destruction, so they must outlive it.
	auto thrower = std::make_shared<ThrowingSender>();
	auto probeA = std::make_shared<Probe>();
	auto probeB = std::make_shared<Probe>();
	std::atomic<bool> afterSendReached{false};
	std::atomic<uint64_t> tidB{0};
	size_t before = TidTable::size();
	SenderScope scope(thrower);
	WorkerSession session(1);                    // one worker: both commands run on it

	// Command A: its onStart sends a request and the sender throws.
	probeA->startHook = [&](CCWorker::Context& ctx, const CCMessage::IMessage*) {
		ctx.sendRequest(std::make_unique<TestIpMsg>(0x1002), testPeer(), kLongMs);
		afterSendReached = true;                 // must not be reached: the exception propagates
		return CMD_CONTINUE;
	};
	CCWorker::WorkerManagement::create<ProbeCmd>(nullptr, probeA, CMD_CONTINUE, CMD_CONTINUE);
	REQUIRE(waitUntil([&] { return probeA->destroyed.load() == 1; }, kWaitMs));   // guarded stopped it
	CHECK(thrower->throws.load() == 1);
	CHECK(!afterSendReached.load());
	CHECK(thrower->thrownTid.load() != 0);
	CHECK(thrower->tidWasInTable.load());
	CHECK(!TidTable::find(thrower->thrownTid.load()).has_value());
	CHECK(tidsBack(before));                     // TidTable as before: nothing leaked
	CHECK(probeA->replyTimeouts.load() == 0);    // no stray timeout for the erased tid
	CHECK(thrower->good.copy().empty());         // nothing reached the wire

	// Command B on the same worker, sender healthy again: full request/reply round trip.
	thrower->armed = false;
	probeB->startHook = [&](CCWorker::Context& ctx, const CCMessage::IMessage*) {
		tidB = ctx.sendRequest(std::make_unique<TestIpMsg>(0x1002), testPeer(), kLongMs);
		return CMD_CONTINUE;
	};
	probeB->msgHook = [](CCWorker::Context&, const CCMessage::IMessage&) {
		return CMD_STOP;
	};
	CCWorker::WorkerManagement::create<ProbeCmd>(nullptr, probeB, CMD_CONTINUE, CMD_CONTINUE);
	REQUIRE(waitUntil([&] { return tidB.load() != 0; }, kWaitMs));
	CHECK(TidTable::find(tidB.load()).has_value());
	REQUIRE(deliverTo(tidB.load()));
	REQUIRE(waitUntil([&] { return probeB->destroyed.load() == 1; }, kWaitMs));
	CHECK(probeB->messages.load() == 1);
	CHECK(thrower->good.copy().size() == 1);
	CHECK(thrower->throws.load() == 1);          // only the first send threw
	CHECK(tidsBack(before));
}
