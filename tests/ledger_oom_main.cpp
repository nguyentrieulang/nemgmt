// Allocation-failure injection for the worker ledger (X11 / R4).
//
// Own binary (run_ledger_oom): it replaces the global operator new/delete, so it must not share
// a process with run_tests / run_tests_asan / run_tests_tsan. The file name deliberately does
// not match *_test.cpp, so the Makefile wildcard does not pull it into those binaries.
//
// Each group sweeps N = 0, 1, 2, ... : "the N-th allocation inside the call under test throws
// std::bad_alloc". The sweep stops at the first N for which the call succeeds (the call needs
// fewer than N allocations). After EVERY injected failure the observable state must be exactly
// what it was before the call. N is never hard-coded; only the sweep is.
//
//   TxLedger::sendRequest (awaitReply = true)  - X9, fixed
//   TxLedger::armJob                           - R6, fixed
//   TimerHeap::add                             - R5, fixed
// Each call is swept twice: on an empty container, and on a container that already holds one
// element of the same kCmd (which a rollback must neither remove nor corrupt). All six groups are
// expected green. A sweep that never managed to inject a failure is itself red (no false green).
//
// X13 (stop path): a different contract, "must NOT throw". The stop path (Worker::stopCommand)
// runs outside Worker::guarded, so it has to survive any allocation failure and still clean the
// stopping command completely while leaving other commands' state intact:
//   TimerHeap::cancelAll, TimerHeap::cancel (compactIfNeeded), TxLedger::commandStopped
// These sweeps are red on a throw, on leftover state of the stopped command, and on lost state of
// another command (a timer that no longer fires). A call that never allocates is fine (zero
// injected failures is reported, not red). The cancel/cancelAll groups also check the heap: it
// never loses a live timer, never grows, and compaction (the only allocation) really runs.
//
// X14 (worker thread): the worker loop allocates outside Worker::guarded, where a bad_alloc used
// to end in std::terminate (the whole process). These groups run a REAL worker, one child process
// per N (fork() while this binary is still single-threaded; the parent waits, with a timeout):
// red = the child aborted (SIGABRT), hung, or broke an expectation. The injector is thread_local:
// only the thread that called arm() (the worker thread, from inside a command) is counted.
//   A4  Worker::dispatchStart  mCmds.try_emplace after the factory ran: the command is dropped, the
//       load is returned, no onStart, the worker lives on
//   A5  TimerHeap::collectExpired / Worker::dispatchTimers (mFired): every due timer fires
//       exactly once, none is lost, no abort
//   A3  Worker::shutdownCommands (id list): every live command gets onShutdown exactly once, no abort
//   A2  the stop path with NO live command: the code allocates nothing there any more (the queue
//       leftovers reuse a member deque, ids.reserve(0) is free), so the group arms N=0 and demands
//       zero injected failures and a clean exit. A new allocation on that path turns it red
//   Worker::stopCommand with an allocation failure injected right before CMD_STOP
#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <functional>
#include <memory>
#include <mutex>
#include <new>
#include <string>
#include <thread>
#include <vector>

#include <sys/types.h>
#include <sys/wait.h>
#include <csignal>
#include <cerrno>
#include <fcntl.h>
#include <sys/resource.h>
#include <unistd.h>

#include "command/ICommand.h"
#include "message/IMessage.h"
#include "messaging/MessageRouter.h"
#include "worker/Context.h"
#include "worker/ISender.h"
#include "worker/TidTable.h"
#include "worker/TimerHeap.h"
#include "worker/TxLedger.h"
#include "worker/worker.h"

// ---- allocation counter -------------------------------------------------------------------

namespace {
	std::atomic<long> gFailAt{-1};     // < 0: disarmed. Otherwise: fail the allocation with this index.
	std::atomic<long> gCount{0};       // allocations seen since arm()
	std::atomic<long> gFired{0};       // injected failures since arm() (0 or 1)
	// Only the thread that called arm() is counted and can be failed: the worker groups arm on the
	// worker thread and must not be disturbed by (or disturb) the test's main thread.
	thread_local bool tArmed = false;

	void arm(long n)  { gCount = 0; gFired = 0; tArmed = true; gFailAt = n; }
	void disarm()     { gFailAt = -1; tArmed = false; }

	// true when this very allocation must fail. Fires once, then disarms itself, so the rollback
	// path and the test's own checks are never hit by a second failure.
	bool shouldFail() {
		if (!tArmed) return false;
		long at = gFailAt.load();
		if (at < 0) return false;
		if (gCount.fetch_add(1) == at) {
			gFailAt = -1;
			gFired.fetch_add(1);
			return true;
		}
		return false;
	}

	void* rawAlloc(size_t n) {
		void* p = std::malloc(n ? n : 1);
		return p;
	}
	void* rawAllocAligned(size_t n, size_t align) {
		if (align < sizeof(void*)) align = sizeof(void*);
		size_t rounded = ((n ? n : 1) + align - 1) / align * align;
		return std::aligned_alloc(align, rounded);
	}
}

void* operator new(size_t n) {
	if (shouldFail()) throw std::bad_alloc();
	void* p = rawAlloc(n);
	if (!p) throw std::bad_alloc();
	return p;
}
void* operator new[](size_t n) {
	if (shouldFail()) throw std::bad_alloc();
	void* p = rawAlloc(n);
	if (!p) throw std::bad_alloc();
	return p;
}
void* operator new(size_t n, const std::nothrow_t&) noexcept {
	if (shouldFail()) return nullptr;
	return rawAlloc(n);
}
void* operator new[](size_t n, const std::nothrow_t&) noexcept {
	if (shouldFail()) return nullptr;
	return rawAlloc(n);
}
void* operator new(size_t n, std::align_val_t a) {
	if (shouldFail()) throw std::bad_alloc();
	void* p = rawAllocAligned(n, static_cast<size_t>(a));
	if (!p) throw std::bad_alloc();
	return p;
}
void* operator new[](size_t n, std::align_val_t a) {
	if (shouldFail()) throw std::bad_alloc();
	void* p = rawAllocAligned(n, static_cast<size_t>(a));
	if (!p) throw std::bad_alloc();
	return p;
}
void* operator new(size_t n, std::align_val_t a, const std::nothrow_t&) noexcept {
	if (shouldFail()) return nullptr;
	return rawAllocAligned(n, static_cast<size_t>(a));
}
void* operator new[](size_t n, std::align_val_t a, const std::nothrow_t&) noexcept {
	if (shouldFail()) return nullptr;
	return rawAllocAligned(n, static_cast<size_t>(a));
}

void operator delete(void* p) noexcept                                       { std::free(p); }
void operator delete[](void* p) noexcept                                     { std::free(p); }
void operator delete(void* p, size_t) noexcept                               { std::free(p); }
void operator delete[](void* p, size_t) noexcept                             { std::free(p); }
void operator delete(void* p, const std::nothrow_t&) noexcept                { std::free(p); }
void operator delete[](void* p, const std::nothrow_t&) noexcept              { std::free(p); }
void operator delete(void* p, std::align_val_t) noexcept                     { std::free(p); }
void operator delete[](void* p, std::align_val_t) noexcept                   { std::free(p); }
void operator delete(void* p, size_t, std::align_val_t) noexcept             { std::free(p); }
void operator delete[](void* p, size_t, std::align_val_t) noexcept           { std::free(p); }
void operator delete(void* p, std::align_val_t, const std::nothrow_t&) noexcept   { std::free(p); }
void operator delete[](void* p, std::align_val_t, const std::nothrow_t&) noexcept { std::free(p); }

// ---- tiny check harness (output only; a failed check never aborts the sweep) --------------

namespace {
	constexpr CCCommand::CmdId kCmd = 11;
	constexpr uint64_t         kLongMs = 3600 * 1000;
	constexpr long             kMaxN = 200;      // sweep bound: far above any real allocation count

	struct Group {
		const char*  name;
		int          checks = 0;
		int          failed = 0;
		std::vector<std::string> failures;
		long         firstRedN = -1;
		long         lastN = -1;       // N at which the call finally succeeded (-1: never)
		long         throwsSeen = 0;

		void check(bool ok, long n, const char* what) {
			++checks;
			if (ok) return;
			++failed;
			if (firstRedN < 0) firstRedN = n;
			failures.push_back("N=" + std::to_string(n) + ": " + what);
		}
	};

	struct FakeSender : CCWorker::ISender {
		int send(const CCPeer::IPeer&, const CCMessage::IIPBaseMessage&) override { return 0; }
	};

	// What the container held before the call under test (the seeded element, if any), all of kCmd.
	struct Base { size_t tx = 0; size_t jobs = 0; size_t timers = 0; };

	// State after a failed call must be the state before it.
	void expectPristine(Group& g, long n, CCWorker::TimerHeap& timers, CCWorker::TxLedger& ledger,
	                    size_t tidsBefore, const Base& b) {
		CCWorker::TimerHeap::Clock::time_point dl;
		g.check(CCWorker::TidTable::size() == tidsBefore, n, "TidTable::size() changed (leaked or lost tid)");
		g.check(ledger.txCount() == b.tx, n, "txCount() changed");
		g.check(ledger.txCountOf(kCmd) == b.tx, n, "txCountOf(cmd) changed");
		g.check(ledger.jobCount() == b.jobs, n, "jobCount() changed");
		g.check(ledger.jobCountOf(kCmd) == b.jobs, n, "jobCountOf(cmd) changed");
		g.check(timers.activeCount() == b.timers, n, "timers.activeCount() changed (timer left or lost)");
		g.check(timers.nextDeadline(dl) == (b.timers > 0), n, "timers.nextDeadline() disagrees with activeCount()");
	}

	// Cleaning the command up must bring everything back to empty: a rollback that removed or
	// corrupted the command's set would leave entries behind (or crash here).
	void expectCleanable(Group& g, long n, CCWorker::TimerHeap& timers, CCWorker::TxLedger& ledger,
	                     size_t tidsBase) {
		ledger.commandStopped(kCmd);
		timers.cancelAll(kCmd);
		CCWorker::TimerHeap::Clock::time_point dl;
		g.check(ledger.txCount() == 0 && ledger.txCountOf(kCmd) == 0, n, "cleanup: tx left behind");
		g.check(ledger.jobCount() == 0 && ledger.jobCountOf(kCmd) == 0, n, "cleanup: job left behind");
		g.check(timers.activeCount() == 0 && !timers.nextDeadline(dl), n, "cleanup: timer left behind");
		g.check(CCWorker::TidTable::size() == tidsBase, n, "cleanup: tid left behind");
	}
}


namespace {
	// Arms the injector for the scope of the one call under test only.
	struct ArmGuard {
		explicit ArmGuard(long n) { arm(n); }
		~ArmGuard() { disarm(); }
	};

	// Runs seed(timers, ledger) (un-armed; may do nothing), then body(n, timers, ledger) for
	// N = 0, 1, 2, ...: body prepares, arms for exactly one call (ArmGuard) and makes it. A fresh
	// timer heap and ledger per N, so one red N cannot hide or cause another. Stops at the first N
	// for which the call does not throw. Red if no failure was ever injected.
	template <typename Seed, typename Body, typename OnSuccess>
	void sweep(Group& g, const Base& base, Seed seed, Body body, OnSuccess onSuccess) {
		for (long n = 0; n <= kMaxN; ++n) {
			const size_t tidsBase = CCWorker::TidTable::size();
			CCWorker::TimerHeap timers;
			CCWorker::TxLedger  ledger(5, timers);
			seed(timers, ledger);
			const size_t tidsBefore = CCWorker::TidTable::size();
			bool threw = false;
			bool otherEx = false;
			try {
				body(n, timers, ledger);
			} catch (const std::bad_alloc&) {
				threw = true;
			} catch (...) {
				otherEx = true;
			}
			disarm();
			g.check(!otherEx, n, "unexpected non-bad_alloc exception");
			if (threw) {
				++g.throwsSeen;
				expectPristine(g, n, timers, ledger, tidsBefore, base);
			} else {
				g.lastN = n;
				onSuccess(g, n, timers, ledger, tidsBefore);
			}
			if (base.tx + base.jobs + base.timers > 0)
				expectCleanable(g, n, timers, ledger, tidsBase);
			ledger.clearAll();               // do not let a red N leak tids into the next N
			if (!threw) {
				g.check(g.throwsSeen >= 1, n, "no allocation failure was ever injected (sweep proves nothing)");
				return;
			}
		}
		g.check(false, kMaxN, "call never succeeded within the sweep bound");
	}

	// X9 (fixed): TxLedger::sendRequest(awaitReply = true) with a sender that succeeds.
	// seeded: one tx of the same kCmd is already pending.
	void groupSendRequest(Group& g, bool seeded) {
		FakeSender sender;
		const CCPeer::PeerPtr peer = CCMessaging::MessageRouter::udpPeer(1, "127.0.0.1", 77);
		Base base;
		if (seeded) { base.tx = 1; base.timers = 1; }
		sweep(g, base,
			[&](CCWorker::TimerHeap&, CCWorker::TxLedger& ledger) {
				if (!seeded) return;
				CCMessage::IIPBaseMessage req;
				ledger.sendRequest(kCmd, sender, req, *peer, kLongMs, true);
			},
			[&](long n, CCWorker::TimerHeap&, CCWorker::TxLedger& ledger) {
				CCMessage::IIPBaseMessage req;
				ArmGuard guard(n);
				ledger.sendRequest(kCmd, sender, req, *peer, kLongMs, true);
			},
			[base](Group& gr, long n, CCWorker::TimerHeap& timers, CCWorker::TxLedger& ledger, size_t before) {
				CCWorker::TimerHeap::Clock::time_point dl;
				gr.check(ledger.txCount() == base.tx + 1 && ledger.txCountOf(kCmd) == base.tx + 1, n, "success: tx not recorded");
				gr.check(timers.activeCount() == base.timers + 1 && timers.nextDeadline(dl), n, "success: no ReplyTimeout timer");
				gr.check(CCWorker::TidTable::size() == before + 1, n, "success: tid not booked");
			});
	}

	// R6 (fixed): TxLedger::armJob. The timer is added first; mJobs / mJobsByCmd may then throw.
	// seeded: one armed job of the same kCmd already exists.
	void groupArmJob(Group& g, bool seeded) {
		Base base;
		if (seeded) { base.jobs = 1; base.timers = 1; }
		sweep(g, base,
			[&](CCWorker::TimerHeap&, CCWorker::TxLedger& ledger) {
				if (!seeded) return;
				ledger.armJob(kCmd, ledger.newJobId(), kLongMs);
			},
			[&](long n, CCWorker::TimerHeap&, CCWorker::TxLedger& ledger) {
				uint64_t jobId = ledger.newJobId();
				ArmGuard guard(n);
				ledger.armJob(kCmd, jobId, kLongMs);
			},
			[base](Group& gr, long n, CCWorker::TimerHeap& timers, CCWorker::TxLedger& ledger, size_t) {
				CCWorker::TimerHeap::Clock::time_point dl;
				gr.check(ledger.jobCount() == base.jobs + 1 && ledger.jobCountOf(kCmd) == base.jobs + 1, n, "success: job not recorded");
				gr.check(timers.activeCount() == base.timers + 1 && timers.nextDeadline(dl), n, "success: no JobTimeout timer");
			});
	}

	// R5 (fixed): TimerHeap::add. mActive[id], mByCmd[cmd].insert and the heap push may each throw;
	// add() rolls back with unregister() on any of them.
	// seeded: one timer of the same kCmd is already active.
	void groupTimerAdd(Group& g, bool seeded) {
		Base base;
		if (seeded) base.timers = 1;
		sweep(g, base,
			[&](CCWorker::TimerHeap& timers, CCWorker::TxLedger&) {
				if (!seeded) return;
				timers.add(kCmd, CCWorker::TimerHeap::Clock::now(), kLongMs);
			},
			[&](long n, CCWorker::TimerHeap& timers, CCWorker::TxLedger&) {
				CCWorker::TimerHeap::Clock::time_point now = CCWorker::TimerHeap::Clock::now();
				ArmGuard guard(n);
				timers.add(kCmd, now, kLongMs);
			},
			[base](Group& gr, long n, CCWorker::TimerHeap& timers, CCWorker::TxLedger&, size_t) {
				CCWorker::TimerHeap::Clock::time_point dl;
				gr.check(timers.activeCount() == base.timers + 1 && timers.nextDeadline(dl), n, "success: timer not active");
				timers.cancelAll(kCmd);      // mActive and mByCmd must agree: nothing may remain
				gr.check(timers.activeCount() == 0, n, "success: cancelAll left a timer (mActive/mByCmd disagree)");
			});
	}

	// ---- X13: stop path must not throw ---------------------------------------------------------

	constexpr CCCommand::CmdId kOther = 22;      // a command that must be left untouched
	constexpr CCCommand::CmdId kStale = 33;      // only used to fill the heap with dead entries
	constexpr size_t           kStaleEntries = 1100;   // > 2 * active + TimerHeap::kCompactSlack

	struct StopCtx {
		CCWorker::TimerHeap::Clock::time_point now;
		std::vector<uint64_t> otherIds;          // timers of kOther (must survive)
		std::vector<uint64_t> mineIds;           // timers of kCmd (the one(s) being stopped/cancelled)
		bool     ret = false;                    // return value of cancel()
		size_t   tidsBefore = 0;                 // TidTable::size() after seeding
		uint64_t otherTid = 0;
		uint64_t otherJob = 0;
		size_t   heapBefore = 0;                 // TimerHeap::heapSize() before the call (X13 groups)
	};

	// Runs setup(timers, ledger, ctx) un-armed, then call(timers, ledger, ctx) armed for exactly
	// that call, for N = 0, 1, 2, ... A fresh heap and ledger per N. Red on any exception from the
	// call. Then check(g, n, timers, ledger, ctx) runs un-armed on the resulting state (also after
	// a throw, so a half-done cleanup is reported too). Stops at the first N where no failure was
	// injected any more (the call needs fewer than N allocations).
	template <typename Setup, typename Call, typename Check>
	void sweepNoThrow(Group& g, Setup setup, Call call, Check check) {
		for (long n = 0; n <= kMaxN; ++n) {
			const size_t tidsBase = CCWorker::TidTable::size();
			CCWorker::TimerHeap timers;
			CCWorker::TxLedger  ledger(5, timers);
			StopCtx ctx;
			setup(timers, ledger, ctx);
			bool threw = false;
			bool otherEx = false;
			bool injected = false;
			arm(n);
			try {
				call(timers, ledger, ctx);
			} catch (const std::bad_alloc&) {
				threw = true;
			} catch (...) {
				otherEx = true;
			}
			injected = gFailAt.load() < 0;       // fired (shouldFail() disarms itself)
			disarm();
			if (injected) ++g.throwsSeen;
			g.check(!threw, n, "stop-path call threw std::bad_alloc (must not throw)");
			g.check(!otherEx, n, "stop-path call threw a non-bad_alloc exception");
			check(g, n, timers, ledger, ctx);
			ledger.clearAll();
			g.check(CCWorker::TidTable::size() == tidsBase, n, "tid left behind after clearAll");
			if (!injected) { g.lastN = n; return; }
		}
		g.check(false, kMaxN, "call never succeeded within the sweep bound");
	}

	// A heap full of dead entries (taken, never popped), plus 3 live timers of kOther and 3 of kCmd
	// interleaved by deadline. Dead entries make heapSize() exceed 2 * active + kCompactSlack, so the
	// cancel/cancelAll that follows really runs compactIfNeeded().
	void seedHeap(CCWorker::TimerHeap& timers, StopCtx& ctx) {
		ctx.now = CCWorker::TimerHeap::Clock::now();
		std::vector<uint64_t> stale;
		for (size_t i = 0; i < kStaleEntries; ++i)
			stale.push_back(timers.add(kStale, ctx.now, 5000 + i));
		for (uint64_t id : stale) timers.take(id);
		for (int i = 0; i < 3; ++i) {
			ctx.otherIds.push_back(timers.add(kOther, ctx.now, 1000 * (i + 1)));
			ctx.mineIds.push_back(timers.add(kCmd, ctx.now, 1500 + 1000 * i));
		}
		ctx.heapBefore = timers.heapSize();
	}

	// S13-1: the heap stays consistent with the registry. It always holds at least one entry per
	// active timer, never grows, and (when nothing was injected) compaction really ran: this is the
	// guard against a sweep that never reaches compactIfNeeded(). expectFires() then proves no live
	// timer is missing from it.
	void expectHeapSane(Group& g, long n, CCWorker::TimerHeap& timers, const StopCtx& ctx, const char* what) {
		const bool injected = gFired.load() > 0;
		g.check(ctx.heapBefore > 2 * timers.activeCount() + CCWorker::TimerHeap::kCompactSlack, n,
		        "setup: the heap is not over the compaction threshold, the sweep does not reach compactIfNeeded()");
		g.check(timers.heapSize() >= timers.activeCount(), n, what);
		g.check(timers.heapSize() <= ctx.heapBefore, n, "heap grew during cancel/cancelAll");
		if (!injected)
			g.check(timers.heapSize() < ctx.heapBefore, n, "no allocation failed, yet compaction did not shrink the heap");
	}

	// The timers that must still fire, in the heap: lose one and collectExpired() misses it.
	void expectFires(Group& g, long n, CCWorker::TimerHeap& timers, std::vector<uint64_t> want, const char* what) {
		CCWorker::TimerHeap::Clock::time_point dl;
		std::vector<CCWorker::TimerHeap::Fired> fired;
		timers.collectExpired(CCWorker::TimerHeap::Clock::now() + std::chrono::hours(2), fired);
		std::vector<uint64_t> got;
		for (const auto& f : fired) got.push_back(f.timerId);
		std::sort(want.begin(), want.end());
		std::sort(got.begin(), got.end());
		g.check(got == want, n, what);
		(void)dl;
	}

	// X13: TimerHeap::cancelAll(kCmd) with compaction due. kOther's timers must survive.
	void groupCancelAllNoThrow(Group& g) {
		sweepNoThrow(g,
			[&](CCWorker::TimerHeap& timers, CCWorker::TxLedger&, StopCtx& ctx) { seedHeap(timers, ctx); },
			[&](CCWorker::TimerHeap& timers, CCWorker::TxLedger&, StopCtx&) { timers.cancelAll(kCmd); },
			[&](Group& gr, long n, CCWorker::TimerHeap& timers, CCWorker::TxLedger&, StopCtx& ctx) {
				CCWorker::TimerHeap::Clock::time_point dl;
				expectHeapSane(gr, n, timers, ctx, "cancelAll: heap holds fewer entries than active timers (live timer dropped)");
				gr.check(timers.activeCount() == 3, n, "cancelAll: kCmd timers not all unregistered, or kOther lost");
				gr.check(timers.nextDeadline(dl) && dl == ctx.now + std::chrono::milliseconds(1000), n,
				         "cancelAll: earliest kOther deadline lost from the heap");
				expectFires(gr, n, timers, ctx.otherIds, "cancelAll: kOther timers no longer fire (heap lost entries)");
			});
	}

	// X13: TimerHeap::cancel(kCmd, id) of one User timer with compaction due.
	void groupCancelNoThrow(Group& g) {
		sweepNoThrow(g,
			[&](CCWorker::TimerHeap& timers, CCWorker::TxLedger&, StopCtx& ctx) { seedHeap(timers, ctx); },
			[&](CCWorker::TimerHeap& timers, CCWorker::TxLedger&, StopCtx& ctx) {
				ctx.ret = timers.cancel(kCmd, ctx.mineIds[0]);
			},
			[&](Group& gr, long n, CCWorker::TimerHeap& timers, CCWorker::TxLedger&, StopCtx& ctx) {
				expectHeapSane(gr, n, timers, ctx, "cancel: heap holds fewer entries than active timers (live timer dropped)");
				gr.check(timers.activeCount() == 5, n, "cancel: wrong number of active timers (target not unregistered, or others lost)");
				std::vector<uint64_t> want = ctx.otherIds;
				want.push_back(ctx.mineIds[1]);
				want.push_back(ctx.mineIds[2]);
				expectFires(gr, n, timers, want, "cancel: surviving timers no longer fire (heap lost entries)");
			});
	}

	// X13: TxLedger::commandStopped(kCmd) with 3 tx + 2 jobs of kCmd, 1 tx + 1 job of kOther.
	// Contract: called after timers.cancelAll(kCmd) (done here, un-armed).
	void groupCommandStoppedNoThrow(Group& g) {
		FakeSender sender;
		const CCPeer::PeerPtr peer = CCMessaging::MessageRouter::udpPeer(1, "127.0.0.1", 77);
		sweepNoThrow(g,
			[&](CCWorker::TimerHeap& timers, CCWorker::TxLedger& ledger, StopCtx& ctx) {
				for (int i = 0; i < 3; ++i) {
					CCMessage::IIPBaseMessage req;
					ledger.sendRequest(kCmd, sender, req, *peer, kLongMs, true);
				}
				for (int i = 0; i < 2; ++i) ledger.armJob(kCmd, ledger.newJobId(), kLongMs);
				CCMessage::IIPBaseMessage req;
				ctx.otherTid = ledger.sendRequest(kOther, sender, req, *peer, kLongMs, true);
				ctx.otherJob = ledger.newJobId();
				ledger.armJob(kOther, ctx.otherJob, kLongMs);
				timers.cancelAll(kCmd);
				ctx.tidsBefore = CCWorker::TidTable::size();
			},
			[&](CCWorker::TimerHeap&, CCWorker::TxLedger& ledger, StopCtx&) { ledger.commandStopped(kCmd); },
			[&](Group& gr, long n, CCWorker::TimerHeap& timers, CCWorker::TxLedger& ledger, StopCtx& ctx) {
				gr.check(ledger.txCountOf(kCmd) == 0, n, "commandStopped: tx of the stopped command left behind");
				gr.check(ledger.jobCountOf(kCmd) == 0, n, "commandStopped: job of the stopped command left behind");
				gr.check(CCWorker::TidTable::size() == ctx.tidsBefore - 3, n, "commandStopped: tid of the stopped command left behind");
				gr.check(ledger.txCount() == 1 && ledger.jobCount() == 1, n, "commandStopped: other command's tx/job lost");
				gr.check(timers.activeCount() == 2, n, "commandStopped: other command's timers lost");
				gr.check(ledger.matchReply(ctx.otherTid, kOther), n, "commandStopped: other command's tx no longer matches");
				gr.check(ledger.matchJobResult(ctx.otherJob, kOther), n, "commandStopped: other command's job no longer matches");
			});
	}

	// ---- X14: the worker thread must survive allocation failures --------------------------------

	constexpr int      kChildOk = 0;               // the scenario held (a failure was injected)
	constexpr int      kChildRed = 1;              // an expectation failed
	constexpr int      kChildNoInjection = 3;      // the scenario ran through: fewer than N allocations
	constexpr unsigned kChildTimeoutSec = 60;      // SIGALRM kills a hung child: red, never a hung suite
	constexpr long     kMaxChildN = 40;
	constexpr int      kMaxCmds = 4;

	int              gChildFd = -1;                // child side: where failed expectations are written
	std::atomic<int> gChildBad{0};

	void childNote(const std::string& what) {
		gChildBad.fetch_add(1);
		std::string line = what + "\n";
		if (gChildFd >= 0) {
			ssize_t r = write(gChildFd, line.data(), line.size());
			(void)r;
		}
	}
	void childCheck(bool ok, const char* what) { if (!ok) childNote(what); }

	// Poll with a generous limit (WSL can be slow); never a short fixed sleep.
	bool waitFor(const std::function<bool()>& pred, int ms = 10000) {
		const auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(ms);
		while (!pred()) {
			if (std::chrono::steady_clock::now() >= deadline) return false;
			std::this_thread::sleep_for(std::chrono::milliseconds(1));
		}
		return true;
	}

	// Runs body() in a forked child and maps how it ended onto g. Returns the child's exit code
	// (kChildOk / kChildRed / kChildNoInjection), or kChildRed when it died or timed out.
	// Called only while this process is still single-threaded.
	int runChild(Group& g, long n, const std::function<int()>& body) {
		std::fflush(stdout);
		std::fflush(stderr);
		int fds[2];
		if (pipe(fds) != 0) { g.check(false, n, "pipe() failed"); return kChildRed; }
		pid_t pid = fork();
		if (pid < 0) {
			close(fds[0]); close(fds[1]);
			g.check(false, n, "fork() failed");
			return kChildRed;
		}
		if (pid == 0) {
			close(fds[0]);
			gChildFd = fds[1];
			int devnull = open("/dev/null", O_WRONLY);
			if (devnull >= 0) { dup2(devnull, STDOUT_FILENO); dup2(devnull, STDERR_FILENO); }
			struct rlimit noCore = {0, 0};
			setrlimit(RLIMIT_CORE, &noCore);
			alarm(kChildTimeoutSec);
			int rc = kChildRed;
			try {
				rc = body();
			} catch (...) {
				childNote("uncaught exception in the scenario");
				rc = kChildRed;
			}
			_exit(rc);
		}
		close(fds[1]);
		std::string out;
		char buf[512];
		for (;;) {
			ssize_t r = read(fds[0], buf, sizeof buf);
			if (r > 0) { out.append(buf, static_cast<size_t>(r)); continue; }
			if (r < 0 && errno == EINTR) continue;
			break;
		}
		close(fds[0]);
		int status = 0;
		while (waitpid(pid, &status, 0) < 0 && errno == EINTR) {}
		if (WIFSIGNALED(status)) {
			int sig = WTERMSIG(status);
			if (sig == SIGABRT)
				g.check(false, n, "process aborted (SIGABRT): an exception left the worker thread -> std::terminate");
			else if (sig == SIGALRM)
				g.check(false, n, "scenario hung (killed by the child timeout)");
			else
				g.check(false, n, ("process killed by signal " + std::to_string(sig)).c_str());
			return kChildRed;
		}
		int code = WIFEXITED(status) ? WEXITSTATUS(status) : kChildRed;
		if (code == kChildRed) {
			size_t pos = 0;
			bool any = false;
			while (pos < out.size()) {
				size_t nl = out.find('\n', pos);
				if (nl == std::string::npos) nl = out.size();
				if (nl > pos) { g.check(false, n, out.substr(pos, nl - pos).c_str()); any = true; }
				pos = nl + 1;
			}
			if (!any) g.check(false, n, "scenario reported red");
			return kChildRed;
		}
		g.check(true, n, "");
		return code;
	}

	// N = 0, 1, 2, ...: one child per N, until a child runs through without an injected failure.
	void sweepChild(Group& g, bool requireInjection, const std::function<int(long)>& body) {
		for (long n = 0; n <= kMaxChildN; ++n) {
			int rc = runChild(g, n, [&] { return body(n); });
			if (rc == kChildNoInjection) {
				g.lastN = n;
				if (requireInjection)
					g.check(g.throwsSeen >= 1, n, "no allocation failure was ever injected (sweep proves nothing)");
				return;
			}
			++g.throwsSeen;
		}
		g.check(false, kMaxChildN, "the scenario never ran through without an injected failure within the sweep bound");
	}

	// ---- child-side world: one command class driven by hooks, counters, a real worker ------------

	std::atomic<int> gMsgDestroyed{0};
	std::atomic<int> gIpDestroyed{0};
	std::atomic<int> gResDestroyed{0};

	struct OomMsg : CCMessage::IMessage {
		~OomMsg() override { gMsgDestroyed++; }
	};
	struct OomIp : CCMessage::IIPBaseMessage {
		explicit OomIp(uint16_t id, uint64_t tid = 0) {
			setMsgID(id);
			setTID(tid);
		}
		~OomIp() override { gIpDestroyed++; }
	};
	struct OomResult : CCWorker::JobResult {
		~OomResult() override { gResDestroyed++; }
	};

	struct CmdLog {
		std::atomic<int> ctors{0}, dtors{0}, starts{0}, msgs{0}, timeouts{0}, replyTimeouts{0};
		std::atomic<int> jobResults{0}, jobTimeouts{0};
		std::atomic<int> shutdownsOf[kMaxCmds] = {};
		std::function<void(int)>                         ctorHook;
		std::function<int(CCWorker::Context&, int)>      start;
		std::function<int(CCWorker::Context&, int)>      msg;
		std::function<void(CCWorker::Context&, uint64_t)> timeout;
		std::function<void(CCWorker::Context&, uint64_t)> replyTimeout;
		std::mutex                                       mtx;
		std::vector<uint64_t>                            userFired, replyFired;
	};
	CmdLog L;       // only touched inside a child process

	class ScriptCmd : public CCCommand::ICommand {
		public:
			explicit ScriptCmd(int idx) : mIdx(idx) {
				L.ctors++;
				if (L.ctorHook) L.ctorHook(mIdx);      // last thing the constructor does
			}
			~ScriptCmd() override { L.dtors++; }
			int onStart(CCWorker::Context& ctx, const CCMessage::IMessage*) override {
				L.starts++;
				return L.start ? L.start(ctx, mIdx) : CMD_CONTINUE;
			}
			int onMessage(CCWorker::Context& ctx, const CCMessage::IMessage&) override {
				L.msgs++;
				return L.msg ? L.msg(ctx, mIdx) : CMD_CONTINUE;
			}
			int onTimeout(CCWorker::Context& ctx, uint64_t id) override {
				if (L.timeout) L.timeout(ctx, id);
				L.timeouts++;
				return CMD_CONTINUE;
			}
			int onReplyTimeout(CCWorker::Context& ctx, uint64_t tid) override {
				if (L.replyTimeout) L.replyTimeout(ctx, tid);
				L.replyTimeouts++;
				return CMD_CONTINUE;
			}
			int onJobResult(CCWorker::Context&, uint64_t, std::unique_ptr<CCWorker::JobResult>) override {
				L.jobResults++;
				return CMD_CONTINUE;
			}
			int onJobTimeout(CCWorker::Context&, uint64_t) override {
				L.jobTimeouts++;
				return CMD_CONTINUE;
			}
			void onShutdown(CCWorker::Context&) override {
				if (mIdx >= 0 && mIdx < kMaxCmds) L.shutdownsOf[mIdx]++;
			}
		private:
			int mIdx;
	};

	void startWorkers(bool pool) {
		CCWorker::WorkerConfig cfg;
		cfg.numberWorker       = 1;
		cfg.blockingThreads    = pool ? 1 : 0;
		cfg.monitorIntervalMs  = 0;
		cfg.statsLogIntervalMs = 0;
		CCWorker::WorkerManagement::Init(cfg);
		CCWorker::WorkerManagement::SetSender(std::make_shared<FakeSender>());
	}
	size_t workerLive() {
		auto stats = CCWorker::WorkerManagement::getStats();
		return stats.empty() ? 0 : stats[0].liveCommands;
	}
	CCCommand::CommandRef makeCmd(int idx) {
		CCCommand::CommandRef r = CCWorker::WorkerManagement::create<ScriptCmd>(nullptr, idx);
		childCheck(r.valid(), "create() returned an invalid ref");
		return r;
	}
	int finish(bool fired) {
		if (gChildBad.load() > 0) return kChildRed;
		return fired ? kChildOk : kChildNoInjection;
	}

	// A4: the constructor (it runs on the worker thread, right before mCmds.try_emplace) arms the
	// injector as its last step. Whichever allocation fails first (the map node, a rehash), the
	// command must be dropped like a failing factory: no onStart, the load returned, the worker
	// alive for the next command.
	int bodyStartEmplace(long n) {
		startWorkers(false);
		L.ctorHook = [n](int idx) { if (idx == 0) arm(n); };
		L.start = [](CCWorker::Context&, int idx) { if (idx == 0) disarm(); return CMD_CONTINUE; };
		makeCmd(0);
		childCheck(waitFor([&] { return L.ctors == 1 && (L.starts == 1 || workerLive() == 0); }),
		           "the Start event never settled (load not returned, or onStart never ran)");
		const bool fired = gFired.load() > 0;
		if (fired) {
			childCheck(L.starts == 0, "onStart ran although the command was dropped");
			childCheck(waitFor([&] { return L.dtors == 1; }), "the dropped command was not destroyed");
			childCheck(waitFor([&] { return workerLive() == 0; }), "load not returned after the failed try_emplace");
		} else {
			childCheck(L.starts == 1, "no failure injected, yet onStart did not run");
		}
		const int startsBefore = L.starts.load();
		makeCmd(1);
		childCheck(waitFor([&] { return L.starts == startsBefore + 1; }),
		           "a command created after the failure never started (worker dead or stuck)");
		childCheck(workerLive() == static_cast<size_t>(fired ? 1 : 2), "wrong load after the second command");
		CCWorker::WorkerManagement::Shutdown();
		childCheck(L.dtors == L.ctors, "a command was not destroyed at Shutdown");
		return finish(fired);
	}

	// A5: 3 User timers and 2 ReplyTimeouts, all 0 ms, set in onStart; the injector is armed at
	// the end of onStart. The worker's fired list is still empty (capacity 0), so collectExpired
	// has to allocate (1, 2, 4, 8 entries): the N-th allocation fails in the middle of the
	// collection. Every timer must still fire exactly once (the rest on a later turn).
	uint64_t         gUserIds[3];
	uint64_t         gTids[2];
	CCPeer::PeerPtr  gPeer;   // built by a body before the injector can be armed
	std::atomic<int> gSetupDone{0};

	int bodyTimers(long n) {
		startWorkers(false);
		L.userFired.reserve(64);
		L.replyFired.reserve(64);
		gPeer = CCMessaging::MessageRouter::udpPeer(1, "127.0.0.1", 77);
		L.start = [n](CCWorker::Context& ctx, int idx) {
			if (idx != 0) return static_cast<int>(CMD_CONTINUE);      // the second command only proves liveness
			for (int i = 0; i < 3; ++i) gUserIds[i] = ctx.startTimer(0);
			for (int i = 0; i < 2; ++i)
				gTids[i] = ctx.sendRequest(std::make_unique<OomIp>(0x1002), gPeer, 0);
			gSetupDone = 1;
			arm(n);                                       // the next allocations are the worker loop's own
			return static_cast<int>(CMD_CONTINUE);
		};
		L.timeout = [](CCWorker::Context&, uint64_t id) {
			disarm();
			std::lock_guard<std::mutex> g(L.mtx);
			L.userFired.push_back(id);
		};
		L.replyTimeout = [](CCWorker::Context&, uint64_t tid) {
			disarm();
			std::lock_guard<std::mutex> g(L.mtx);
			L.replyFired.push_back(tid);
		};
		makeCmd(0);
		childCheck(waitFor([&] { return gSetupDone == 1; }), "onStart never ran");
		childCheck(gTids[0] != 0 && gTids[1] != 0 && gUserIds[0] != 0, "setup: a timer or request was refused");
		childCheck(waitFor([&] {
			std::lock_guard<std::mutex> g(L.mtx);
			return L.userFired.size() >= 3 && L.replyFired.size() >= 2;
		}), "a due timer never fired (lost from the heap?)");
		// A turn of the worker after that: a second command's Start. Anything still pending (a
		// duplicate, a late straggler) would have shown up by now: events come before timers.
		makeCmd(1);
		childCheck(waitFor([&] { return L.starts == 2; }), "the worker stopped serving events");
		{
			std::lock_guard<std::mutex> g(L.mtx);
			std::vector<uint64_t> wantUser(gUserIds, gUserIds + 3), wantReply(gTids, gTids + 2);
			std::vector<uint64_t> gotUser = L.userFired, gotReply = L.replyFired;
			std::sort(wantUser.begin(), wantUser.end());
			std::sort(wantReply.begin(), wantReply.end());
			std::sort(gotUser.begin(), gotUser.end());
			std::sort(gotReply.begin(), gotReply.end());
			childCheck(gotUser == wantUser, "User timers did not fire exactly once each");
			childCheck(gotReply == wantReply, "ReplyTimeouts did not fire exactly once each");
		}
		auto stats = CCWorker::WorkerManagement::getStats();
		childCheck(!stats.empty() && stats[0].timersFired == 5, "timersFired != 5");
		const bool fired = gFired.load() > 0;
		CCWorker::WorkerManagement::Shutdown();
		return finish(fired);
	}

	// A3 / A2: the injector is armed on the worker thread by the last callback before Shutdown().
	// stopFirst = false: three live commands, so Shutdown() builds the id list (A3) and then the
	// queue leftovers. stopFirst = true: the only command stops in that same callback, so Shutdown()
	// finds none alive: nothing may allocate on the worker thread any more (A2): zero injections.
	std::atomic<int> gArmedFlag{0};

	int bodyShutdown(long n, int nCmds, bool stopFirst) {
		startWorkers(false);
		L.msg = [n, stopFirst](CCWorker::Context&, int idx) {
			if (idx != 0) return static_cast<int>(CMD_CONTINUE);
			arm(n);
			gArmedFlag = 1;
			return static_cast<int>(stopFirst ? CMD_STOP : CMD_CONTINUE);
		};
		std::vector<CCCommand::CommandRef> refs;
		for (int i = 0; i < nCmds; ++i) refs.push_back(makeCmd(i));
		childCheck(waitFor([&] { return L.starts == nCmds; }), "the commands never started");
		childCheck(CCWorker::WorkerManagement::sendMessage(refs[0], std::make_unique<OomMsg>()),
		           "sendMessage failed");
		childCheck(waitFor([&] { return gArmedFlag == 1; }), "the arming callback never ran");
		if (stopFirst) {
			// subLoad() runs before the destructor in stopCommand: wait for each, never infer one from the other.
			childCheck(waitFor([&] { return L.dtors == 1; }), "the stopped command was not destroyed");
			childCheck(waitFor([&] { return workerLive() == 0; }), "load not returned after the stop");
		}
		CCWorker::WorkerManagement::Shutdown();
		const bool fired = gFired.load() > 0;
		for (int i = 0; i < nCmds; ++i) {
			const int want = (stopFirst && i == 0) ? 0 : 1;
			childCheck(L.shutdownsOf[i] == want,
			           want ? "a live command did not get onShutdown exactly once"
			                : "a stopped command got onShutdown");
		}
		childCheck(L.dtors == nCmds, "a command was not destroyed");
		if (stopFirst)
			childCheck(!fired, "the stop path with no live command allocated on the worker thread (it must not)");
		return finish(fired);
	}

	// Worker::stopCommand with the injector armed right before the callback returns CMD_STOP.
	// The command owns a User timer, a pending request (tid) and a pending job (pool, gated).
	// Contract: everything of it is gone afterwards, late events never reach it, the destructor ran
	// once. (stopCommand's own cleanup is not expected to allocate, so zero injected failures can
	// happen: reported, not red. Without injection this is the same check as the unit test.)
	std::atomic<uint64_t> gStopTid{0};
	std::atomic<bool>     gGateOpen{false};
	std::atomic<int>      gJobsRun{0};

	std::unique_ptr<CCWorker::JobResult> gatedJob() {
		gJobsRun++;
		for (int i = 0; i < 20000 && !gGateOpen.load(); ++i)
			std::this_thread::sleep_for(std::chrono::milliseconds(1));
		return std::make_unique<OomResult>();
	}

	int bodyStopCommand(long n) {
		startWorkers(true);
		const size_t tidsBase = CCWorker::TidTable::size();
		std::atomic<int> setupDone{0};
		gPeer = CCMessaging::MessageRouter::udpPeer(1, "127.0.0.1", 77);
		L.start = [&setupDone](CCWorker::Context& ctx, int) {
			ctx.startTimer(kLongMs);
			gStopTid = ctx.sendRequest(std::make_unique<OomIp>(0x1002), gPeer, kLongMs);
			ctx.runBlocking(gatedJob, kLongMs);
			setupDone = 1;
			return CMD_CONTINUE;
		};
		L.msg = [n](CCWorker::Context&, int) {
			arm(n);
			return static_cast<int>(CMD_STOP);
		};
		CCCommand::CommandRef ref = makeCmd(0);
		childCheck(waitFor([&] { return setupDone == 1 && gJobsRun == 1; }), "the command never set up");
		childCheck(gStopTid != 0, "setup: the request was refused");
		childCheck(CCWorker::TidTable::size() == tidsBase + 1, "setup: tid not booked");
		childCheck(CCWorker::WorkerManagement::sendMessage(ref, std::make_unique<OomMsg>()), "sendMessage failed");
		childCheck(waitFor([&] { return L.dtors == 1; }), "the stopped command was not destroyed");
		childCheck(waitFor([&] { return workerLive() == 0; }), "load not returned after the stop");
		const bool fired = gFired.load() > 0;
		disarm();          // stopCommand is done; a still armed injector must not land in the shutdown path (A2/A3)
		childCheck(CCWorker::TidTable::size() == tidsBase, "the stopped command's tid is still in TidTable");
		childCheck(!CCWorker::TidTable::find(gStopTid.load()).has_value(), "TidTable still finds the tid");
		const int ipBefore = gIpDestroyed.load();
		CCWorker::WorkerManagement::deliverReply(ref, gStopTid.load(),
		                                         std::make_unique<OomIp>(0x2002, gStopTid.load()));
		childCheck(waitFor([&] { return gIpDestroyed == ipBefore + 1; }), "the late reply was not dropped and freed");
		gGateOpen = true;
		childCheck(waitFor([&] { return gResDestroyed == 1; }), "the late job result was not dropped and freed");
		childCheck(L.msgs == 1 && L.jobResults == 0 && L.jobTimeouts == 0 && L.timeouts == 0 && L.replyTimeouts == 0,
		           "a late event reached the stopped command");
		gGateOpen = true;
		CCWorker::WorkerManagement::Shutdown();
		childCheck(L.dtors == 1, "the command was destroyed more than once, or not at all");
		childCheck(L.shutdownsOf[0] == 0, "the stopped command got onShutdown");
		childCheck(CCWorker::TidTable::size() == tidsBase, "TidTable not back to its base after Shutdown");
		return finish(fired);
	}

	void groupStartEmplace(Group& g) {
		sweepChild(g, true, [](long n) { return bodyStartEmplace(n); });
	}
	void groupCollectExpired(Group& g) {
		sweepChild(g, true, [](long n) { return bodyTimers(n); });
	}
	void groupShutdownLive(Group& g) {
		sweepChild(g, true, [](long n) { return bodyShutdown(n, 3, false); });
	}
	void groupShutdownNoLive(Group& g) {
		sweepChild(g, false, [](long n) { return bodyShutdown(n, 1, true); });   // N=0 injects nothing: sweep ends
	}
	void groupStopCommand(Group& g) {
		sweepChild(g, false, [](long n) { return bodyStopCommand(n); });
	}

	void report(const Group& g) {
		std::printf("[%s] %s: %d checks, %d failed; sweep: %ld injected failures, call succeeded at N=%ld",
		            g.failed ? "RED  " : "GREEN", g.name, g.checks, g.failed, g.throwsSeen, g.lastN);
		if (g.failed) std::printf("; first red N=%ld", g.firstRedN);
		std::printf("\n");
		size_t shown = 0;
		for (const auto& f : g.failures) {
			if (++shown > 25) { std::printf("    ... %zu more\n", g.failures.size() - 25); break; }
			std::printf("    %s\n", f.c_str());
		}
	}
}

int main() {
	const int kGroups = 14;
	Group gs[kGroups];
	gs[0].name = "sendRequest_awaitReply_alloc_failure_leaves_no_state (X9, empty ledger)";
	gs[1].name = "sendRequest_awaitReply_alloc_failure_keeps_existing_tx (X9, same-cmd tx already pending)";
	gs[2].name = "armJob_alloc_failure_leaves_no_state (R6, empty ledger)";
	gs[3].name = "armJob_alloc_failure_keeps_existing_job (R6, same-cmd job already armed)";
	gs[4].name = "timerHeap_add_alloc_failure_leaves_no_state (R5, empty heap)";
	gs[5].name = "timerHeap_add_alloc_failure_keeps_existing_timer (R5, same-cmd timer already active)";
	gs[6].name = "timerHeap_cancelAll_alloc_failure_does_not_throw_and_keeps_others (X13, compaction due)";
	gs[7].name = "timerHeap_cancel_alloc_failure_does_not_throw_and_keeps_others (X13, compaction due)";
	gs[8].name = "txLedger_commandStopped_alloc_failure_does_not_throw_and_cleans (X13)";
	gs[9].name = "worker_dispatchStart_emplace_alloc_failure_drops_command_and_worker_lives (X14 A4, child per N)";
	gs[10].name = "worker_collectExpired_alloc_failure_fires_every_timer_once (X14 A5, child per N)";
	gs[11].name = "worker_shutdown_alloc_failure_every_live_command_gets_onShutdown (X14 A3, child per N)";
	gs[12].name = "worker_shutdown_with_no_live_command_allocates_nothing_and_does_not_abort (X14 A2, child per N)";
	gs[13].name = "worker_stopCommand_alloc_failure_cleans_timer_tx_job (X14, child per N)";
	groupSendRequest(gs[0], false);
	groupSendRequest(gs[1], true);
	groupArmJob(gs[2], false);
	groupArmJob(gs[3], true);
	groupTimerAdd(gs[4], false);
	groupTimerAdd(gs[5], true);
	groupCancelAllNoThrow(gs[6]);
	groupCancelNoThrow(gs[7]);
	groupCommandStoppedNoThrow(gs[8]);
	// X14: real worker, one forked child per N. Run while this process is still single-threaded.
	groupStartEmplace(gs[9]);
	groupCollectExpired(gs[10]);
	groupShutdownLive(gs[11]);
	groupShutdownNoLive(gs[12]);
	groupStopCommand(gs[13]);
	int failedGroups = 0;
	for (const Group& g : gs) {
		report(g);
		if (g.failed) ++failedGroups;
	}
	std::printf("ledger_oom: %d group(s) passed, %d failed\n", kGroups - failedGroups, failedGroups);
	return failedGroups ? 1 : 0;
}
