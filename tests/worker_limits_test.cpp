#include "testlib.h"
#include "test_helpers.h"

#include <atomic>
#include <chrono>
#include <memory>
#include <thread>
#include <vector>

#include "worker/TidTable.h"

// Queue limit, drops and drop statistics (step 5).
// The queue is filled deterministically: a blocker command on worker 0 waits on a gate inside
// onMessage, so nothing is taken off the queue until the test opens the gate.

namespace {
using Gate = std::shared_ptr<std::atomic<int>>;

Gate makeGate() { return std::make_shared<std::atomic<int>>(0); }

// Bounded, so a failed test never leaves Shutdown() waiting forever.
void waitGate(const Gate& gate, int ms = 5000) {
    auto end = std::chrono::steady_clock::now() + std::chrono::milliseconds(ms);
    while (gate->load() == 0 && std::chrono::steady_clock::now() < end)
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
}

CCWorker::WorkerConfig limitConfig(size_t limit) {
    CCWorker::WorkerConfig cfg;
    cfg.numberWorker = 1;
    cfg.queueLimit = limit;
    return cfg;
}

// A command whose onMessage blocks on a gate for a TestMsg with payload 0.
// The destructor opens the gate: declare it after the WorkerSession.
struct Blocker {
    std::shared_ptr<Probe> probe = std::make_shared<Probe>();
    Gate gate = makeGate();
    Gate inside = makeGate();
    CCCommand::CommandRef ref;

    // true once the worker is stuck inside onMessage with an empty queue.
    bool start() {
        Gate g = gate;
        Gate in = inside;
        probe->msgHook = [g, in](CCWorker::Context&, const CCMessage::IMessage& msg) {
            const TestMsg* t = dynamic_cast<const TestMsg*>(&msg);
            if (t != nullptr && t->payload == 0) {
                in->store(1);
                waitGate(g);
            }
            return CMD_CONTINUE;
        };
        ref = CCWorker::WorkerManagement::create<ProbeCmd>(nullptr, probe, CMD_CONTINUE, CMD_CONTINUE);
        if (!ref.valid()) return false;
        if (!waitUntil([&] { return probe->started.load() == 1; }, 2000)) return false;
        if (!CCWorker::WorkerManagement::sendMessage(ref, std::make_unique<TestMsg>(0))) return false;
        return waitUntil([&] { return inside->load() == 1; }, 2000);
    }
    bool send(int payload) {
        return CCWorker::WorkerManagement::sendMessage(ref, std::make_unique<TestMsg>(payload));
    }
    void open() { gate->store(1); }
    ~Blocker() { open(); }
};
}

TEST(queue_limit_drops_and_counts_by_type) {
    auto cfg = limitConfig(5);
    cfg.dropWarnIntervalMs = 60000;
    WorkerSession session(cfg);
    Blocker blocker;
    REQUIRE(blocker.start());
    for (int i = 1; i <= 5; ++i) CHECK(blocker.send(i));
    int before = TestMsg::destroyed.load();
    for (int i = 6; i <= 8; ++i) CHECK(!blocker.send(i));
    CHECK(TestMsg::destroyed.load() == before + 3);   // dropped messages are freed at once
    auto other = std::make_shared<Probe>();
    auto ref = CCWorker::WorkerManagement::create<ProbeCmd>(nullptr, other, CMD_CONTINUE, CMD_CONTINUE);
    CHECK(!ref.valid());
    auto stats = CCWorker::WorkerManagement::getStats();
    REQUIRE(stats.size() == 1);
    CHECK(stats[0].index == 0);
    CHECK(stats[0].droppedMessage == 3);
    CHECK(stats[0].droppedStart == 1);
    CHECK(stats[0].droppedReply == 0);
    CHECK(stats[0].droppedJobResult == 0);
    CHECK(stats[0].queueHighWater == 5);
    CHECK(stats[0].queueLength == 5);
    CHECK(stats[0].dropWarnings == 1);
    CHECK(stats[0].lastDropUnixMs > 0);
    blocker.open();
    REQUIRE(waitUntil([&] { return blocker.probe->messages.load() == 6; }, 2000));
    CHECK(other->started.load() == 0);
}

TEST(drop_warning_is_rate_limited) {
    auto cfg = limitConfig(1);
    cfg.dropWarnIntervalMs = 100;
    WorkerSession session(cfg);
    Blocker blocker;
    REQUIRE(blocker.start());
    CHECK(blocker.send(1));
    for (int i = 0; i < 50; ++i) CHECK(!blocker.send(2));
    auto stats = CCWorker::WorkerManagement::getStats();
    REQUIRE(stats.size() == 1);
    CHECK(stats[0].droppedMessage == 50);
    CHECK(stats[0].dropWarnings == 1);
    std::this_thread::sleep_for(std::chrono::milliseconds(150));
    CHECK(!blocker.send(3));
    stats = CCWorker::WorkerManagement::getStats();
    REQUIRE(stats.size() == 1);
    CHECK(stats[0].dropWarnings == 2);
}

TEST(start_drop_counted_by_msg_id) {
    WorkerSession session(limitConfig(1));
    Blocker blocker;
    REQUIRE(blocker.start());
    CHECK(blocker.send(1));
    size_t liveBefore = CCWorker::WorkerManagement::getStats()[0].liveCommands;
    auto other = std::make_shared<Probe>();
    int before = TestIpMsg::destroyed.load();
    auto ref = CCWorker::WorkerManagement::create<ProbeCmd>(std::make_unique<TestIpMsg>(0x1005), other,
                                                            CMD_CONTINUE, CMD_CONTINUE);
    CHECK(!ref.valid());
    CHECK(TestIpMsg::destroyed.load() == before + 1);
    auto stats = CCWorker::WorkerManagement::getStats();
    REQUIRE(stats.size() == 1);
    CHECK(stats[0].droppedStart == 1);
    auto it = stats[0].droppedStartByMsgId.find(0x1005);
    REQUIRE(it != stats[0].droppedStartByMsgId.end());
    CHECK(it->second == 1);
    CHECK(stats[0].droppedStartByMsgId.size() == 1);
    CHECK(stats[0].liveCommands == liveBefore);
}

TEST(dropped_reply_becomes_reply_timeout) {
    auto probe = std::make_shared<Probe>();
    auto tid = std::make_shared<std::atomic<uint64_t>>(0);
    probe->startHook = [tid](CCWorker::Context& ctx, const CCMessage::IMessage*) {
        // Long enough that the blocker is up and the reply dropped before it fires (TSan).
        *tid = ctx.sendRequest(std::make_unique<TestIpMsg>(0x1002), testPeer(), 1000);
        return CMD_CONTINUE;
    };
    auto sender = std::make_shared<FakeSender>();
    SenderScope scope(sender);
    WorkerSession session(limitConfig(2));
    CCWorker::WorkerManagement::create<ProbeCmd>(nullptr, probe, CMD_CONTINUE, CMD_CONTINUE);
    REQUIRE(waitUntil([&] { return tid->load() != 0; }, 2000));
    Blocker blocker;
    REQUIRE(blocker.start());
    CHECK(blocker.send(1));
    CHECK(blocker.send(2));
    auto owner = CCWorker::TidTable::find(tid->load());
    REQUIRE(owner.has_value());
    CHECK(!CCWorker::WorkerManagement::deliverReply(
        *owner, tid->load(), std::make_unique<TestIpMsg>(0x2002, tid->load())));
    CHECK(CCWorker::WorkerManagement::getStats()[0].droppedReply == 1);
    blocker.open();
    REQUIRE(waitUntil([&] { return probe->replyTimeouts.load() == 1; }, 4000));
    std::this_thread::sleep_for(std::chrono::milliseconds(100));
    CHECK(probe->replyTimeouts.load() == 1);
    CHECK(probe->messages.load() == 0);
    CHECK(!CCWorker::TidTable::find(tid->load()).has_value());
}

TEST(dropped_job_result_becomes_job_timeout) {
    auto probe = std::make_shared<Probe>();
    auto jobId = std::make_shared<std::atomic<uint64_t>>(0);
    Gate jobGate = makeGate();
    probe->startHook = [jobId, jobGate](CCWorker::Context& ctx, const CCMessage::IMessage*) {
        *jobId = ctx.runBlocking([jobGate] {
            waitGate(jobGate);
            return std::make_unique<IntResult>(5);
        }, 300);
        return CMD_CONTINUE;
    };
    auto cfg = limitConfig(2);
    cfg.blockingThreads = 2;
    WorkerSession session(cfg);
    CCWorker::WorkerManagement::create<ProbeCmd>(nullptr, probe, CMD_CONTINUE, CMD_CONTINUE);
    REQUIRE(waitUntil([&] { return jobId->load() != 0; }, 2000));
    Blocker blocker;
    REQUIRE(blocker.start());
    CHECK(blocker.send(1));
    CHECK(blocker.send(2));
    int before = IntResult::destroyed.load();
    jobGate->store(1);
    REQUIRE(waitUntil([&] { return IntResult::destroyed.load() > before; }, 2000));   // dropped, freed
    CHECK(CCWorker::WorkerManagement::getStats()[0].droppedJobResult == 1);
    blocker.open();
    REQUIRE(waitUntil([&] { return probe->jobTimeouts.load() == 1; }, 2000));
    std::this_thread::sleep_for(std::chrono::milliseconds(100));
    CHECK(probe->jobTimeouts.load() == 1);
    CHECK(probe->jobResults.load() == 0);
}

TEST(queue_limit_zero_is_unlimited) {
    WorkerSession session(limitConfig(0));
    Blocker blocker;
    REQUIRE(blocker.start());
    bool all = true;
    for (int i = 1; i <= 20000; ++i) all = blocker.send(i) && all;
    CHECK(all);
    auto stats = CCWorker::WorkerManagement::getStats();
    REQUIRE(stats.size() == 1);
    CHECK(stats[0].droppedMessage == 0);
    CHECK(stats[0].queueHighWater == 20000);
    blocker.open();
    CHECK(waitUntil([&] { return blocker.probe->messages.load() == 20001; }, 10000));
}

TEST(recovers_after_overload) {
    WorkerSession session(limitConfig(2));
    Blocker blocker;
    REQUIRE(blocker.start());
    CHECK(blocker.send(1));
    CHECK(blocker.send(2));
    CHECK(!blocker.send(3));
    blocker.open();
    REQUIRE(waitUntil([&] {
        return blocker.probe->messages.load() == 3 &&
               CCWorker::WorkerManagement::getStats()[0].queueLength == 0;
    }, 2000));
    CHECK(blocker.send(4));
    CHECK(blocker.send(5));
    REQUIRE(waitUntil([&] { return blocker.probe->messages.load() == 5; }, 2000));
    CHECK(CCWorker::WorkerManagement::getStats()[0].droppedMessage == 1);
}
