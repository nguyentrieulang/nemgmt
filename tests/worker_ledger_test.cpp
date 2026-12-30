// Unit tests of TxLedger: no Worker, no thread. A real TimerHeap and a fake ISender.
#include "testlib.h"

#include <atomic>
#include <chrono>
#include <cstdint>
#include <stdexcept>
#include <vector>

#include "message/IMessage.h"
#include "messaging/MessageRouter.h"
#include "worker/ISender.h"
#include "worker/TidTable.h"
#include "worker/TimerHeap.h"
#include "worker/TxLedger.h"

using CCWorker::TidTable;

namespace {
	constexpr CCCommand::CmdId kA = 11;
	constexpr CCCommand::CmdId kB = 22;
	constexpr uint64_t         kLongMs = 3600 * 1000;

	struct FakeSender : CCWorker::ISender {
		int                   ret = 0;
		int                   calls = 0;
		uint64_t              lastTid = 0;
		bool                  tidInTable = false;     // find(tid) during the last send()
		CCCommand::CommandRef ownerInTable;
		CCPeer::PeerPtr       lastPeer;

		int send(const CCPeer::IPeer& to, const CCMessage::IIPBaseMessage& msg) override {
			++calls;
			lastPeer = to.withPeerId(to.peerId());
			lastTid  = msg.getTID();
			auto owner = TidTable::find(lastTid);
			tidInTable = owner.has_value();
			if (owner) ownerInTable = *owner;
			return ret;
		}
	};

	// One ledger with everything it needs. Pending tids are erased even after a failed REQUIRE.
	struct Fixture {
		const size_t        tidsBefore = TidTable::size();
		CCWorker::TimerHeap timers;
		CCWorker::TxLedger  ledger{5, timers};
		FakeSender          sender;
		CCPeer::PeerPtr     peer = CCMessaging::MessageRouter::udpPeer(1, "127.0.0.1", 77);

		~Fixture() { ledger.clearAll(); }

		uint64_t request(CCCommand::CmdId cmd, bool awaitReply = true) {
			CCMessage::IIPBaseMessage req;
			req.setMsgID(MSG_SAMPLE_ID);
			return ledger.sendRequest(cmd, sender, req, *peer, kLongMs, awaitReply);
		}
		uint64_t job(CCCommand::CmdId cmd) {
			uint64_t id = ledger.newJobId();
			ledger.armJob(cmd, id, kLongMs);
			return id;
		}
		// What Worker does when a timer fires: collect, take, then ask the ledger.
		std::vector<CCWorker::TimerHeap::Fired> fireAll() {
			std::vector<CCWorker::TimerHeap::Fired> fired;
			timers.collectExpired(CCWorker::TimerHeap::Clock::now() + std::chrono::hours(2), fired);
			for (const auto& f : fired) timers.take(f.timerId);
			return fired;
		}
		bool tidsRestored() const { return TidTable::size() == tidsBefore; }
	};

	std::atomic<uint32_t> gCount{1};
	uint32_t counting() { return gCount.fetch_add(1); }

	// Fills TidTable without a syscall per entry; restores it on every exit path.
	struct FullTable {
		std::vector<uint64_t> tids;
		FullTable() {
			TidTable::setRandomForTest(counting);
			tids.reserve(TidTable::kMaxPendingTx);
			while (TidTable::size() < TidTable::kMaxPendingTx) {
				uint64_t tid = TidTable::allocAndInsert({0, 1});
				if (tid == 0) break;
				tids.push_back(tid);
			}
		}
		~FullTable() {
			for (uint64_t tid : tids) TidTable::erase(tid);
			TidTable::setRandomForTest(nullptr);
		}
		FullTable(const FullTable&) = delete;
		FullTable& operator=(const FullTable&) = delete;
	};
}

TEST(match_reply_once) {
	Fixture f;
	uint64_t tid = f.request(kA);
	REQUIRE(tid != 0);
	CHECK(f.ledger.txCount() == 1);
	CHECK(f.timers.activeCount() == 1);
	CHECK(f.ledger.matchReply(tid, kA));
	CHECK(!f.ledger.matchReply(tid, kA));
	CHECK(f.ledger.txCount() == 0);
	CHECK(f.ledger.txCountOf(kA) == 0);
	CHECK(!TidTable::find(tid).has_value());
	CHECK(f.timers.activeCount() == 0);
	CHECK(f.tidsRestored());
}

TEST(match_reply_wrong_command_keeps_tx) {
	Fixture f;
	uint64_t tid = f.request(kA);
	REQUIRE(tid != 0);
	CHECK(!f.ledger.matchReply(tid, kB));
	CHECK(!f.ledger.matchReplyTimeout(tid, kB));
	CHECK(f.ledger.txCount() == 1);
	CHECK(f.timers.activeCount() == 1);
	CHECK(TidTable::find(tid).has_value());
	CHECK(f.ledger.matchReply(tid, kA));
	CHECK(f.tidsRestored());
}

TEST(timeout_after_reply_returns_false) {
	Fixture f;
	uint64_t first = f.request(kA);
	REQUIRE(first != 0);
	CHECK(f.ledger.matchReply(first, kA));
	CHECK(!f.ledger.matchReplyTimeout(first, kA));

	uint64_t second = f.request(kA);
	REQUIRE(second != 0);
	auto fired = f.fireAll();
	REQUIRE(fired.size() == 1);                  // the first request's timer is gone
	CHECK(fired[0].kind == CCWorker::TimerKind::ReplyTimeout);
	CHECK(fired[0].cmd == kA);
	CHECK(fired[0].arg == second);
	CHECK(f.ledger.matchReplyTimeout(second, kA));
	CHECK(!f.ledger.matchReply(second, kA));
	CHECK(f.ledger.txCount() == 0);
	CHECK(f.tidsRestored());
}

TEST(command_stopped_erases_only_that_command) {
	Fixture f;
	uint64_t a1 = f.request(kA);
	uint64_t a2 = f.request(kA);
	uint64_t b1 = f.request(kB);
	REQUIRE(a1 != 0 && a2 != 0 && b1 != 0);
	uint64_t jobA = f.job(kA);
	uint64_t jobB = f.job(kB);
	CHECK(f.ledger.txCountOf(kA) == 2);
	CHECK(f.ledger.jobCountOf(kA) == 1);

	f.timers.cancelAll(kA);                      // same order as Worker
	f.ledger.commandStopped(kA);

	CHECK(f.ledger.txCountOf(kA) == 0);
	CHECK(f.ledger.jobCountOf(kA) == 0);
	CHECK(!TidTable::find(a1).has_value());
	CHECK(!TidTable::find(a2).has_value());
	CHECK(!f.ledger.matchReply(a1, kA));
	CHECK(!f.ledger.matchJobResult(jobA, kA));

	CHECK(f.ledger.txCount() == 1);
	CHECK(f.ledger.jobCount() == 1);
	CHECK(f.timers.activeCount() == 2);
	CHECK(TidTable::find(b1).has_value());
	CHECK(f.ledger.matchReply(b1, kB));
	CHECK(f.ledger.matchJobResult(jobB, kB));
	CHECK(f.tidsRestored());
}

TEST(clear_all_erases_every_tid) {
	Fixture f;
	REQUIRE(f.request(kA) != 0);
	REQUIRE(f.request(kA) != 0);
	REQUIRE(f.request(kB) != 0);
	f.job(kA);
	uint64_t lastJob = f.job(kB);
	CHECK(TidTable::size() == f.tidsBefore + 3);

	f.ledger.clearAll();

	CHECK(f.ledger.txCount() == 0);
	CHECK(f.ledger.jobCount() == 0);
	CHECK(f.ledger.txCountOf(kA) == 0);
	CHECK(f.ledger.jobCountOf(kB) == 0);
	CHECK(f.tidsRestored());
	CHECK(f.ledger.newJobId() > lastJob);        // the counter is not reset
}

TEST(send_failure_erases_tid) {
	Fixture f;
	f.sender.ret = -1;
	CHECK(f.request(kA) == 0);
	CHECK(f.sender.calls == 1);
	CHECK(!TidTable::find(f.sender.lastTid).has_value());
	CHECK(f.ledger.txCount() == 0);
	CHECK(f.timers.activeCount() == 0);
	CHECK(f.tidsRestored());
}

TEST(no_await_reply_erases_tid_returns_tid) {
	Fixture f;
	uint64_t tid = f.request(kA, false);
	CHECK(tid != 0);
	CHECK(f.sender.calls == 1);
	CHECK(f.sender.lastTid == tid);
	CHECK(!TidTable::find(tid).has_value());
	CHECK(f.ledger.txCount() == 0);
	CHECK(f.timers.activeCount() == 0);
	CHECK(f.tidsRestored());
}

TEST(tid_visible_in_table_during_send) {
	Fixture f;
	uint64_t tid = f.request(kA);
	REQUIRE(tid != 0);
	CHECK(f.sender.lastTid == tid);
	CHECK(f.sender.tidInTable);
	CHECK(f.sender.ownerInTable.worker == 5);
	CHECK(f.sender.ownerInTable.id == kA);
	CHECK(f.sender.lastPeer->sameAddress(*f.peer));
	CHECK(f.ledger.matchReply(tid, kA));
	CHECK(f.tidsRestored());
}

TEST(table_full_returns_zero_without_send) {
	Fixture f;
	{
		FullTable full;
		REQUIRE(TidTable::size() == TidTable::kMaxPendingTx);
		CHECK(f.request(kA) == 0);
		CHECK(f.sender.calls == 0);
		CHECK(f.ledger.txCount() == 0);
		CHECK(f.timers.activeCount() == 0);
	}
	CHECK(f.tidsRestored());
}

TEST(job_ids_nonzero_and_increasing) {
	Fixture f;
	uint64_t prev = 0;
	for (int i = 0; i < 100; i++) {
		uint64_t id = f.ledger.newJobId();
		CHECK(id > prev);                        // so never 0 and never repeated
		prev = id;
	}
}

TEST(job_arm_then_result_once) {
	Fixture f;
	uint64_t id = f.job(kA);
	CHECK(f.ledger.jobCount() == 1);
	CHECK(f.timers.activeCount() == 1);
	CHECK(f.ledger.matchJobResult(id, kA));
	CHECK(!f.ledger.matchJobResult(id, kA));
	CHECK(f.ledger.jobCount() == 0);
	CHECK(f.ledger.jobCountOf(kA) == 0);
	CHECK(f.timers.activeCount() == 0);
}

TEST(match_job_wrong_command_keeps_job) {
	Fixture f;
	uint64_t id = f.job(kA);
	CHECK(!f.ledger.matchJobResult(id, kB));
	CHECK(!f.ledger.matchJobTimeout(id, kB));
	CHECK(f.ledger.jobCount() == 1);
	CHECK(f.timers.activeCount() == 1);
	CHECK(f.ledger.matchJobResult(id, kA));
}

TEST(job_timeout_after_result_false) {
	Fixture f;
	uint64_t id = f.job(kA);
	CHECK(f.ledger.matchJobResult(id, kA));
	CHECK(!f.ledger.matchJobTimeout(id, kA));
}

TEST(job_timeout_wins_then_result_false) {
	Fixture f;
	uint64_t id = f.job(kA);
	auto fired = f.fireAll();
	REQUIRE(fired.size() == 1);
	CHECK(fired[0].kind == CCWorker::TimerKind::JobTimeout);
	CHECK(fired[0].arg == id);
	CHECK(f.ledger.matchJobTimeout(id, kA));
	CHECK(!f.ledger.matchJobResult(id, kA));
	CHECK(f.ledger.jobCount() == 0);
}

TEST(unarmed_job_is_not_matched) {
	Fixture f;
	uint64_t id = f.ledger.newJobId();           // the pool refused the job: armJob() never called
	CHECK(!f.ledger.matchJobResult(id, kA));
	CHECK(f.ledger.jobCount() == 0);
	CHECK(f.timers.activeCount() == 0);
}

TEST(reentrant_send_after_match) {
	Fixture f;
	uint64_t first = f.request(kA);
	REQUIRE(first != 0);
	REQUIRE(f.ledger.matchReply(first, kA));
	uint64_t second = f.request(kA);             // what onMessage may do right after the match
	CHECK(second != 0);
	CHECK(second != first);
	CHECK(f.ledger.txCount() == 1);
	CHECK(f.ledger.matchReply(second, kA));
	CHECK(f.tidsRestored());
}

TEST(send_reply_sets_tid_and_sends) {
	Fixture f;
	const uint64_t tid = 0x1122334455667788ull;
	CCMessage::IIPBaseMessage rsp;
	rsp.setMsgID(MSG_SAMPLE_REPLY_ID);
	CHECK(f.ledger.sendReply(f.sender, rsp, *f.peer, tid));
	CHECK(rsp.getTID() == tid);
	CHECK(f.sender.calls == 1);
	CHECK(f.sender.lastTid == tid);
	CHECK(f.sender.lastPeer->sameAddress(*f.peer));
	CHECK(f.tidsRestored());

	f.sender.ret = -1;
	CHECK(!f.ledger.sendReply(f.sender, rsp, *f.peer, tid));
	CHECK(f.sender.calls == 2);
	CHECK(f.ledger.txCount() == 0);
	CHECK(f.tidsRestored());
}

// X8: send() throws after the tid was inserted. The exception must still reach the caller and
// the tid must not stay in TidTable (nor in the ledger).
TEST(send_request_send_throws_erases_tid_and_rethrows) {
	struct ThrowingSender : CCWorker::ISender {
		uint64_t tid = 0;
		bool     inTable = false;
		int send(const CCPeer::IPeer&, const CCMessage::IIPBaseMessage& msg) override {
			tid = msg.getTID();
			inTable = TidTable::find(tid).has_value();
			throw std::runtime_error("send failed");
		}
	};
	Fixture f;
	ThrowingSender thrower;
	bool caught = false;
	try {
		CCMessage::IIPBaseMessage req;
		req.setMsgID(MSG_SAMPLE_ID);
		f.ledger.sendRequest(kA, thrower, req, *f.peer, kLongMs, true);
	} catch (const std::runtime_error&) {
		caught = true;
	}
	CHECK(caught);
	CHECK(thrower.tid != 0);
	CHECK(thrower.inTable);                      // it was inserted before send
	CHECK(!TidTable::find(thrower.tid).has_value());
	CHECK(f.ledger.txCount() == 0);
	CHECK(f.timers.activeCount() == 0);
	CHECK(f.tidsRestored());
}
