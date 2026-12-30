#include "testlib.h"
#include "test_helpers.h"

#include <atomic>
#include <chrono>
#include <memory>
#include <mutex>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>

#include "worker/TidTable.h"

// Blocking jobs on the worker (runBlocking / onJobResult / onJobTimeout).
// The same-turn test uses the step-3 pattern: the batch of the turn after onStart is
// [blocker, job result]. The blocker sleeps past the job deadline and the result, still in
// that batch, is dispatched before dispatchTimers.

namespace {
using Gate = std::shared_ptr<std::atomic<int>>;

Gate makeGate() { return std::make_shared<std::atomic<int>>(0); }

// Bounded wait used inside jobs, so a failed test never leaves Shutdown() waiting forever.
void waitGate(const Gate& gate, int ms = 3000) {
    auto end = std::chrono::steady_clock::now() + std::chrono::milliseconds(ms);
    while (gate->load() == 0 && std::chrono::steady_clock::now() < end)
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
}

std::vector<char> copyOrder(Probe& probe) {
    std::lock_guard<std::mutex> g(probe.mtx);
    return probe.order;
}

CCWorker::WorkerConfig poolConfig(size_t threads, size_t limit) {
    CCWorker::WorkerConfig cfg;
    cfg.numberWorker = 1;
    cfg.blockingThreads = threads;
    cfg.blockingQueueLimit = limit;
    return cfg;
}
}

TEST(job_result_delivered_once_on_worker_thread) {
    auto probe = std::make_shared<Probe>();
    std::atomic<uint64_t> jobId{0};
    std::atomic<int> value{-1};
    probe->startHook = [&](CCWorker::Context& ctx, const CCMessage::IMessage*) {
        jobId = ctx.runBlocking([] { return std::make_unique<IntResult>(42); }, 1000);
        return CMD_CONTINUE;
    };
    probe->jobHook = [&](CCWorker::Context&, uint64_t, std::unique_ptr<CCWorker::JobResult> r) {
        auto* ir = dynamic_cast<IntResult*>(r.get());
        value = ir ? ir->v : -2;
        return CMD_CONTINUE;
    };
    WorkerSession session(1);
    CCWorker::WorkerManagement::create<ProbeCmd>(nullptr, probe, CMD_CONTINUE, CMD_CONTINUE);
    REQUIRE(waitUntil([&] { return probe->jobResults.load() == 1; }, 2000));
    std::this_thread::sleep_for(std::chrono::milliseconds(1200));
    CHECK(probe->jobResults.load() == 1);
    CHECK(probe->jobTimeouts.load() == 0);
    CHECK(value.load() == 42);
    CHECK(jobId.load() != 0);
    std::lock_guard<std::mutex> g(probe->mtx);
    REQUIRE(probe->jobIds.size() == 1);
    CHECK(probe->jobIds[0] == jobId.load());
    REQUIRE(probe->startTids.size() == 1);
    REQUIRE(probe->callbackTids.size() == 2);
    CHECK(probe->callbackTids[1] == probe->startTids[0]);
}

TEST(job_runs_off_worker_thread) {
    auto probe = std::make_shared<Probe>();
    struct Seen {
        std::mutex mtx;
        std::thread::id id;
    };
    auto seen = std::make_shared<Seen>();
    probe->startHook = [seen](CCWorker::Context& ctx, const CCMessage::IMessage*) {
        ctx.runBlocking([seen]() -> std::unique_ptr<CCWorker::JobResult> {
            std::lock_guard<std::mutex> g(seen->mtx);
            seen->id = std::this_thread::get_id();
            return nullptr;
        }, 1000);
        return CMD_CONTINUE;
    };
    WorkerSession session(1);
    CCWorker::WorkerManagement::create<ProbeCmd>(nullptr, probe, CMD_CONTINUE, CMD_CONTINUE);
    REQUIRE(waitUntil([&] { return probe->jobResults.load() == 1; }, 2000));
    std::lock_guard<std::mutex> g1(seen->mtx);
    std::lock_guard<std::mutex> g2(probe->mtx);
    REQUIRE(probe->startTids.size() == 1);
    CHECK(seen->id != std::thread::id());
    CHECK(seen->id != probe->startTids[0]);
    CHECK(seen->id != std::this_thread::get_id());
}

TEST(slow_job_times_out_then_result_dropped) {
    auto probe = std::make_shared<Probe>();
    auto finished = makeGate();
    auto release = makeGate();   // the job ends only after its timeout was seen
    std::atomic<uint64_t> jobId{0};
    probe->startHook = [&, finished, release](CCWorker::Context& ctx, const CCMessage::IMessage*) {
        jobId = ctx.runBlocking([finished, release] {
            auto limit = std::chrono::steady_clock::now() + std::chrono::seconds(5);
            while (release->load() == 0 && std::chrono::steady_clock::now() < limit)
                std::this_thread::sleep_for(std::chrono::milliseconds(1));
            auto r = std::make_unique<IntResult>(1);
            *finished = 1;
            return r;
        }, 30);
        ctx.startTimer(400);
        return CMD_CONTINUE;
    };
    probe->jobTimeoutHook = [](CCWorker::Context&, uint64_t) { return CMD_CONTINUE; };
    int before = IntResult::destroyed.load();
    WorkerSession session(1);
    CCWorker::WorkerManagement::create<ProbeCmd>(nullptr, probe, CMD_CONTINUE, CMD_CONTINUE);
    REQUIRE(waitUntil([&] { return probe->jobTimeouts.load() == 1; }, 2000));
    CHECK(finished->load() == 0);   // timed out while still running
    *release = 1;
    REQUIRE(waitUntil([&] { return IntResult::destroyed.load() > before; }, 2000));
    REQUIRE(waitUntil([&] { return probe->timeouts.load() == 1; }, 2000));   // the 400 ms timer
    CHECK(probe->jobResults.load() == 0);
    CHECK(probe->jobTimeouts.load() == 1);
    CHECK(probe->destroyed.load() == 0);
    std::lock_guard<std::mutex> g(probe->mtx);
    REQUIRE(probe->jobTimeoutIds.size() == 1);
    CHECK(probe->jobTimeoutIds[0] == jobId.load());
}

TEST(result_and_timeout_same_turn_result_wins) {
    auto probe = std::make_shared<Probe>();
    std::atomic<int> phase{0};
    std::atomic<int> seen{0};
    auto gate = makeGate();
    // The job will be the only owner of the token: it expires when the job is destroyed.
    auto slot = std::make_shared<std::shared_ptr<int>>(std::make_shared<int>(0));
    std::weak_ptr<int> jobGone = *slot;
    probe->startHook = [&, gate, slot](CCWorker::Context& ctx, const CCMessage::IMessage*) {
        ctx.runBlocking([gate, token = std::move(*slot)] {
            waitGate(gate);
            (void)token;
            return std::make_unique<IntResult>(7);
        }, 100);
        phase = 1;
        while (phase.load() == 1)
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        return CMD_CONTINUE;
    };
    probe->msgHook = [&](CCWorker::Context&, const CCMessage::IMessage&) {
        if (seen.fetch_add(1) == 0)
            std::this_thread::sleep_for(std::chrono::milliseconds(250));   // past the job deadline
        return CMD_CONTINUE;
    };
    probe->jobHook = [](CCWorker::Context&, uint64_t, std::unique_ptr<CCWorker::JobResult>) {
        return CMD_CONTINUE;
    };
    WorkerSession session(1);
    auto ref = CCWorker::WorkerManagement::create<ProbeCmd>(nullptr, probe, CMD_CONTINUE, CMD_CONTINUE);
    REQUIRE(waitUntil([&] { return phase.load() == 1; }, 2000));
    REQUIRE(CCWorker::WorkerManagement::sendMessage(ref, std::make_unique<TestMsg>(1)));   // blocker first
    *gate = 1;
    // The job (and its captures) is destroyed only after deliverJobResult returned:
    // the result is queued behind the blocker.
    REQUIRE(waitUntil([&] { return jobGone.expired(); }, 2000));
    phase = 2;
    REQUIRE(waitUntil([&] { return probe->jobResults.load() == 1; }, 2000));
    std::this_thread::sleep_for(std::chrono::milliseconds(150));
    CHECK(probe->jobTimeouts.load() == 0);
    std::vector<char> order = copyOrder(*probe);
    REQUIRE(order.size() == 3);
    CHECK(order[0] == 'S');
    CHECK(order[1] == 'M');
    CHECK(order[2] == 'J');
}

TEST(job_exception_becomes_JobError) {
    auto probe = std::make_shared<Probe>();
    std::mutex mtx;
    std::string what;
    std::atomic<int> second{-1};
    std::atomic<int> calls{0};
    probe->startHook = [](CCWorker::Context& ctx, const CCMessage::IMessage*) {
        ctx.runBlocking([]() -> std::unique_ptr<CCWorker::JobResult> {
            throw std::runtime_error("x");
        }, 1000);
        return CMD_CONTINUE;
    };
    probe->jobHook = [&](CCWorker::Context& ctx, uint64_t, std::unique_ptr<CCWorker::JobResult> r) {
        if (calls.fetch_add(1) == 0) {
            auto* e = dynamic_cast<CCWorker::JobError*>(r.get());
            {
                std::lock_guard<std::mutex> g(mtx);
                what = e ? e->what : std::string("<not a JobError>");
            }
            ctx.runBlocking([] { return std::make_unique<IntResult>(5); }, 1000);
            return CMD_CONTINUE;
        }
        auto* ir = dynamic_cast<IntResult*>(r.get());
        second = ir ? ir->v : -2;
        return CMD_STOP;
    };
    WorkerSession session(poolConfig(1, 100));   // one pool thread: it must survive the throw
    CCWorker::WorkerManagement::create<ProbeCmd>(nullptr, probe, CMD_CONTINUE, CMD_CONTINUE);
    REQUIRE(waitUntil([&] { return probe->destroyed.load() == 1; }, 2000));
    CHECK(second.load() == 5);
    CHECK(probe->jobTimeouts.load() == 0);
    std::lock_guard<std::mutex> g(mtx);
    CHECK(what == "x");
}

TEST(null_result_is_delivered_as_null) {
    auto probe = std::make_shared<Probe>();
    std::atomic<int> isNull{-1};
    probe->startHook = [](CCWorker::Context& ctx, const CCMessage::IMessage*) {
        ctx.runBlocking([]() -> std::unique_ptr<CCWorker::JobResult> { return nullptr; }, 1000);
        return CMD_CONTINUE;
    };
    probe->jobHook = [&](CCWorker::Context&, uint64_t, std::unique_ptr<CCWorker::JobResult> r) {
        isNull = r == nullptr ? 1 : 0;
        return CMD_STOP;
    };
    WorkerSession session(1);
    CCWorker::WorkerManagement::create<ProbeCmd>(nullptr, probe, CMD_CONTINUE, CMD_CONTINUE);
    REQUIRE(waitUntil([&] { return probe->destroyed.load() == 1; }, 2000));
    CHECK(probe->jobResults.load() == 1);
    CHECK(isNull.load() == 1);
}

TEST(stop_command_with_running_job_drops_result) {
    auto probe = std::make_shared<Probe>();
    auto gate = makeGate();
    auto entered = makeGate();
    std::atomic<uint64_t> jobId{0};
    probe->startHook = [&, gate, entered](CCWorker::Context& ctx, const CCMessage::IMessage*) {
        jobId = ctx.runBlocking([gate, entered] {
            *entered = 1;
            waitGate(gate);
            return std::make_unique<IntResult>(1);
        }, 300);
        return CMD_CONTINUE;
    };
    probe->msgHook = [](CCWorker::Context&, const CCMessage::IMessage&) {
        return CMD_STOP;
    };
    WorkerSession session(1);
    auto ref = CCWorker::WorkerManagement::create<ProbeCmd>(nullptr, probe, CMD_CONTINUE, CMD_CONTINUE);
    REQUIRE(waitUntil([&] { return jobId.load() != 0 && entered->load() == 1; }, 2000));
    REQUIRE(CCWorker::WorkerManagement::sendMessage(ref, std::make_unique<TestMsg>(1)));
    REQUIRE(waitUntil([&] { return probe->destroyed.load() == 1; }, 2000));
    int before = IntResult::destroyed.load();
    *gate = 1;
    REQUIRE(waitUntil([&] { return IntResult::destroyed.load() > before; }, 2000));
    std::this_thread::sleep_for(std::chrono::milliseconds(400));   // past the job timeout
    CHECK(probe->jobResults.load() == 0);
    CHECK(probe->jobTimeouts.load() == 0);
}

TEST(cancelTimer_cannot_cancel_job_timeout) {
    auto probe = std::make_shared<Probe>();
    auto gate = makeGate();
    std::atomic<uint64_t> jobId{0};
    probe->startHook = [&, gate](CCWorker::Context& ctx, const CCMessage::IMessage*) {
        jobId = ctx.runBlocking([gate] {
            waitGate(gate);
            return std::make_unique<IntResult>(1);
        }, 50);
        for (uint64_t i = 1; i <= 20; i++) ctx.cancelTimer(i);
        return CMD_CONTINUE;
    };
    WorkerSession session(1);
    CCWorker::WorkerManagement::create<ProbeCmd>(nullptr, probe, CMD_CONTINUE, CMD_CONTINUE);
    REQUIRE(waitUntil([&] { return probe->jobTimeouts.load() == 1; }, 2000));
    *gate = 1;
    {
        std::lock_guard<std::mutex> g(probe->mtx);
        REQUIRE(probe->jobTimeoutIds.size() == 1);
        CHECK(probe->jobTimeoutIds[0] == jobId.load());
    }
    std::this_thread::sleep_for(std::chrono::milliseconds(50));
    CHECK(probe->jobResults.load() == 0);
}

TEST(runBlocking_rejects_off_thread_null_fn_and_no_pool) {
    auto fn = [] { return std::make_unique<IntResult>(1); };
    {
        auto probe = std::make_shared<Probe>();
        auto offThread = std::make_shared<std::atomic<uint64_t>>(1);
        auto nullFn = std::make_shared<std::atomic<uint64_t>>(1);
        probe->startHook = [=](CCWorker::Context& ctx, const CCMessage::IMessage*) {
            std::thread th([&] { *offThread = ctx.runBlocking(fn, 1000); });
            th.join();
            *nullFn = ctx.runBlocking(CCWorker::BlockingFn(), 1000);
            return CMD_STOP;
        };
        WorkerSession session(1);
        CCWorker::WorkerManagement::create<ProbeCmd>(nullptr, probe, CMD_CONTINUE, CMD_CONTINUE);
        REQUIRE(waitUntil([&] { return probe->destroyed.load() == 1; }, 2000));
        CHECK(offThread->load() == 0);
        CHECK(nullFn->load() == 0);
        CHECK(probe->jobResults.load() == 0);
    }
    {
        auto probe = std::make_shared<Probe>();
        auto noPool = std::make_shared<std::atomic<uint64_t>>(1);
        probe->startHook = [=](CCWorker::Context& ctx, const CCMessage::IMessage*) {
            *noPool = ctx.runBlocking(fn, 1000);
            return CMD_STOP;
        };
        WorkerSession session(poolConfig(0, 10));
        CCWorker::WorkerManagement::create<ProbeCmd>(nullptr, probe, CMD_CONTINUE, CMD_CONTINUE);
        REQUIRE(waitUntil([&] { return probe->destroyed.load() == 1; }, 2000));
        CHECK(noPool->load() == 0);
    }
}

TEST(runBlocking_pool_full_returns_zero) {
    auto probe = std::make_shared<Probe>();
    auto gate = makeGate();
    auto entered = makeGate();
    std::atomic<uint64_t> j1{0}, j2{0}, j3{1};
    std::atomic<int> armed{0};
    probe->startHook = [&, gate, entered](CCWorker::Context& ctx, const CCMessage::IMessage*) {
        j1 = ctx.runBlocking([gate, entered] {
            *entered = 1;
            waitGate(gate);
            return std::make_unique<IntResult>(1);
        }, 50);
        waitGate(entered, 2000);   // job 1 has left the queue
        j2 = ctx.runBlocking([gate] {
            waitGate(gate);
            return std::make_unique<IntResult>(2);
        }, 50);
        j3 = ctx.runBlocking([] { return std::make_unique<IntResult>(3); }, 50);
        armed = 1;
        return CMD_CONTINUE;
    };
    WorkerSession session(poolConfig(1, 1));
    CCWorker::WorkerManagement::create<ProbeCmd>(nullptr, probe, CMD_CONTINUE, CMD_CONTINUE);
    REQUIRE(waitUntil([&] { return armed.load() == 1; }, 3000));
    CHECK(j1.load() != 0);
    CHECK(j2.load() != 0);
    CHECK(j3.load() == 0);
    REQUIRE(waitUntil([&] { return probe->jobTimeouts.load() == 2; }, 2000));
    std::this_thread::sleep_for(std::chrono::milliseconds(100));
    CHECK(probe->jobTimeouts.load() == 2);   // no timer was armed for the rejected job
    {
        std::lock_guard<std::mutex> g(probe->mtx);
        REQUIRE(probe->jobTimeoutIds.size() == 2);
        CHECK((probe->jobTimeoutIds[0] == j1.load() && probe->jobTimeoutIds[1] == j2.load()) ||
              (probe->jobTimeoutIds[0] == j2.load() && probe->jobTimeoutIds[1] == j1.load()));
    }
    *gate = 1;
    std::this_thread::sleep_for(std::chrono::milliseconds(50));
    CHECK(probe->jobResults.load() == 0);
}

TEST(post_rejects_job_result_event) {
    auto probe = std::make_shared<Probe>();
    WorkerSession session(1);
    auto ref = CCWorker::WorkerManagement::create<ProbeCmd>(nullptr, probe, CMD_CONTINUE, CMD_CONTINUE);
    REQUIRE(waitUntil([&] { return probe->started.load() == 1; }, 2000));
    int before = IntResult::destroyed.load();
    CCWorker::Event ev;
    ev.type = CCWorker::EventType::JobResult;
    ev.jobId = 1;
    ev.result = std::make_unique<IntResult>(1);
    CHECK(CCWorker::WorkerManagement::post(ref, std::move(ev)) == false);
    CHECK(IntResult::destroyed.load() == before + 1);
    CHECK(CCWorker::WorkerManagement::deliverJobResult(CCCommand::CommandRef{}, 1, nullptr) == false);
    std::this_thread::sleep_for(std::chrono::milliseconds(30));
    CHECK(probe->jobResults.load() == 0);
}

TEST(shutdown_waits_running_job_and_drops_queued) {
    auto probe = std::make_shared<Probe>();
    auto aStarted = makeGate();
    auto aDone = makeGate();
    auto bRan = makeGate();
    probe->startHook = [=](CCWorker::Context& ctx, const CCMessage::IMessage*) {
        ctx.runBlocking([aStarted, aDone] {
            *aStarted = 1;
            std::this_thread::sleep_for(std::chrono::milliseconds(100));
            *aDone = 1;
            return std::make_unique<IntResult>(1);
        }, 5000);
        ctx.runBlocking([bRan] {
            *bRan = 1;
            return std::make_unique<IntResult>(2);
        }, 5000);
        return CMD_CONTINUE;
    };
    WorkerSession session(poolConfig(1, 10));
    CCWorker::WorkerManagement::create<ProbeCmd>(nullptr, probe, CMD_CONTINUE, CMD_CONTINUE);
    REQUIRE(waitUntil([&] { return aStarted->load() == 1; }, 2000));
    CCWorker::WorkerManagement::Shutdown();
    CHECK(aDone->load() == 1);
    CHECK(bRan->load() == 0);
    CHECK(probe->destroyed.load() == 1);
    int results = probe->jobResults.load();
    int timeouts = probe->jobTimeouts.load();
    std::this_thread::sleep_for(std::chrono::milliseconds(50));
    CHECK(results == 0);
    CHECK(timeouts == 0);
    CHECK(probe->jobResults.load() == results);
    CHECK(probe->jobTimeouts.load() == timeouts);
}

TEST(shutdown_from_pool_thread_is_rejected) {
    auto probe = std::make_shared<Probe>();
    auto returned = makeGate();
    probe->startHook = [returned](CCWorker::Context& ctx, const CCMessage::IMessage*) {
        ctx.runBlocking([returned] {
            CCWorker::WorkerManagement::Shutdown();   // rejected: logs an error, returns at once
            *returned = 1;
            return std::make_unique<IntResult>(1);
        }, 2000);
        return CMD_CONTINUE;
    };
    WorkerSession session(1);
    CCWorker::WorkerManagement::create<ProbeCmd>(nullptr, probe, CMD_CONTINUE, CMD_CONTINUE);
    REQUIRE(waitUntil([&] { return probe->jobResults.load() == 1; }, 2000));
    CHECK(returned->load() == 1);
    // Still running: a new command is accepted and started.
    auto probe2 = std::make_shared<Probe>();
    auto ref = CCWorker::WorkerManagement::create<ProbeCmd>(nullptr, probe2, CMD_CONTINUE, CMD_CONTINUE);
    CHECK(ref.valid());
    REQUIRE(waitUntil([&] { return probe2->started.load() == 1; }, 2000));
    CCWorker::WorkerManagement::Shutdown();
    CHECK(probe->destroyed.load() == 1);
    CHECK(probe2->destroyed.load() == 1);
}

TEST(job_ids_are_per_worker_and_nonzero) {
    auto probe = std::make_shared<Probe>();
    std::atomic<uint64_t> a{0}, b{0}, c{0};
    probe->startHook = [&](CCWorker::Context& ctx, const CCMessage::IMessage*) {
        auto fn = []() -> std::unique_ptr<CCWorker::JobResult> { return nullptr; };
        a = ctx.runBlocking(fn, 1000);
        b = ctx.runBlocking(fn, 1000);
        c = ctx.runBlocking(fn, 1000);
        return CMD_CONTINUE;
    };
    WorkerSession session(1);
    CCWorker::WorkerManagement::create<ProbeCmd>(nullptr, probe, CMD_CONTINUE, CMD_CONTINUE);
    REQUIRE(waitUntil([&] { return probe->jobResults.load() == 3; }, 2000));
    CHECK(a.load() == 1);
    CHECK(b.load() == 2);
    CHECK(c.load() == 3);
}

// Regression (ledger split, step 1): a command that holds both a pending request and a
// running job and then stops must have both entries cleaned, with no late callbacks.
TEST(stop_command_with_tx_and_job_cleans_both) {
    auto probe = std::make_shared<Probe>();
    auto gate = makeGate();
    auto entered = makeGate();
    std::atomic<uint64_t> jobId{0};
    std::atomic<uint64_t> tid{0};
    probe->startHook = [&, gate, entered](CCWorker::Context& ctx, const CCMessage::IMessage*) {
        tid = ctx.sendRequest(std::make_unique<TestIpMsg>(0x1002), testPeer(), 1000);
        jobId = ctx.runBlocking([gate, entered] {
            *entered = 1;
            waitGate(gate);
            return std::make_unique<IntResult>(1);
        }, 1200);
        return CMD_CONTINUE;
    };
    probe->msgHook = [](CCWorker::Context&, const CCMessage::IMessage&) {
        return CMD_STOP;
    };
    auto sender = std::make_shared<FakeSender>();
    SenderScope scope(sender);
    WorkerSession session(1);
    auto ref = CCWorker::WorkerManagement::create<ProbeCmd>(nullptr, probe, CMD_CONTINUE, CMD_CONTINUE);
    REQUIRE(waitUntil([&] { return tid.load() != 0 && jobId.load() != 0 && entered->load() == 1; }, 2000));
    REQUIRE(CCWorker::TidTable::find(tid.load()).has_value());
    REQUIRE(CCWorker::WorkerManagement::sendMessage(ref, std::make_unique<TestMsg>(1)));
    REQUIRE(waitUntil([&] { return probe->destroyed.load() == 1; }, 2000));
    CHECK(!CCWorker::TidTable::find(tid.load()).has_value());
    int before = IntResult::destroyed.load();
    *gate = 1;
    REQUIRE(waitUntil([&] { return IntResult::destroyed.load() > before; }, 2000));
    std::this_thread::sleep_for(std::chrono::milliseconds(1400));   // past both timeouts
    CHECK(probe->replyTimeouts.load() == 0);
    CHECK(probe->jobTimeouts.load() == 0);
    CHECK(probe->jobResults.load() == 0);
}
