#include "testlib.h"
#include "test_helpers.h"

#include <atomic>
#include <chrono>
#include <memory>
#include <mutex>
#include <stdexcept>
#include <thread>
#include <vector>

#include "messaging/MessageRouter.h"
#include "worker/TidTable.h"

// onShutdown, the shutdown order and MessageRouter::Stop (step 5).

namespace {
std::vector<char> copyOrder(Probe& probe) {
    std::lock_guard<std::mutex> g(probe.mtx);
    return probe.order;
}

struct RouterSession {
    RouterSession() {
        CCMessaging::MessageRouter::Reset();
        CCMessaging::MessageRouter::Init();
    }
    ~RouterSession() { CCMessaging::MessageRouter::Reset(); }
    RouterSession(const RouterSession&) = delete;
    RouterSession& operator=(const RouterSession&) = delete;
};

class NullChannel : public CCMessaging::IChannel {
public:
    CCPeer::PeerType peerType() const override { return CCPeer::PeerType::Udp; }
    int sendBytes(const uint8_t*, int len, uint64_t) override { return len; }
};
}

TEST(on_shutdown_called_once_per_live_command_then_destroyed) {
    std::vector<std::shared_ptr<Probe>> probes;
    std::vector<std::shared_ptr<std::atomic<int>>> destroyedAtShutdown;
    for (int i = 0; i < 3; ++i) {
        auto p = std::make_shared<Probe>();
        auto seen = std::make_shared<std::atomic<int>>(-1);
        Probe* raw = p.get();
        p->shutdownHook = [raw, seen](CCWorker::Context&) { *seen = raw->destroyed.load(); };
        probes.push_back(p);
        destroyedAtShutdown.push_back(seen);
    }
    CCWorker::WorkerConfig cfg;
    cfg.numberWorker = 2;
    {
        WorkerSession session(cfg);
        for (auto& p : probes)
            REQUIRE(CCWorker::WorkerManagement::create<ProbeCmd>(nullptr, p, CMD_CONTINUE, CMD_CONTINUE).valid());
        for (auto& p : probes)
            REQUIRE(waitUntil([&] { return p->started.load() == 1; }, 2000));
    }
    int total = 0;
    for (size_t i = 0; i < probes.size(); ++i) {
        Probe& p = *probes[i];
        total += p.shutdowns.load();
        CHECK(p.shutdowns.load() == 1);
        CHECK(p.destroyed.load() == 1);
        CHECK(destroyedAtShutdown[i]->load() == 0);   // onShutdown ran before the destructor
        auto order = copyOrder(p);
        CHECK((order == std::vector<char>{'S', 'D'}));
        std::lock_guard<std::mutex> g(p.mtx);
        REQUIRE(p.startTids.size() == 1);
        REQUIRE(p.shutdownTids.size() == 1);
        REQUIRE(p.destructorTids.size() == 1);
        CHECK(p.shutdownTids[0] == p.startTids[0]);
        CHECK(p.destructorTids[0] == p.startTids[0]);
    }
    CHECK(total == 3);
}

TEST(stopped_command_gets_no_on_shutdown) {
    auto probe = std::make_shared<Probe>();
    {
        WorkerSession session(1);
        CCWorker::WorkerManagement::create<ProbeCmd>(nullptr, probe, CMD_STOP, CMD_CONTINUE);
        REQUIRE(waitUntil([&] { return probe->destroyed.load() == 1; }, 2000));
    }
    CHECK(probe->shutdowns.load() == 0);
    CHECK(probe->destroyed.load() == 1);
}

TEST(on_shutdown_can_send_request_without_waiting) {
    auto probe = std::make_shared<Probe>();
    auto tid = std::make_shared<std::atomic<uint64_t>>(0);
    probe->shutdownHook = [tid](CCWorker::Context& ctx) {
        *tid = ctx.sendRequest(std::make_unique<TestIpMsg>(0x1002), testPeer(), 60000);
    };
    auto sender = std::make_shared<FakeSender>();
    SenderScope scope(sender);
    size_t before = CCWorker::TidTable::size();
    WorkerSession session(1);
    CCWorker::WorkerManagement::create<ProbeCmd>(nullptr, probe, CMD_CONTINUE, CMD_CONTINUE);
    REQUIRE(waitUntil([&] { return probe->started.load() == 1; }, 2000));
    auto t0 = std::chrono::steady_clock::now();
    CCWorker::WorkerManagement::Shutdown();
    CHECK(std::chrono::steady_clock::now() - t0 < std::chrono::seconds(1));
    CHECK(probe->shutdowns.load() == 1);
    CHECK(tid->load() != 0);
    auto sent = sender->copy();
    REQUIRE(sent.size() == 1);
    CHECK(sent[0].id == 0x1002);
    CHECK(sent[0].tid == tid->load());
    CHECK(CCWorker::TidTable::size() == before);
    CHECK(!CCWorker::TidTable::find(tid->load()).has_value());
    CHECK(probe->replyTimeouts.load() == 0);
}

TEST(on_shutdown_timer_and_job_return_zero) {
    auto probe = std::make_shared<Probe>();
    auto timer = std::make_shared<std::atomic<uint64_t>>(99);
    auto job = std::make_shared<std::atomic<uint64_t>>(99);
    probe->shutdownHook = [timer, job](CCWorker::Context& ctx) {
        *timer = ctx.startTimer(10);
        *job = ctx.runBlocking([]() -> std::unique_ptr<CCWorker::JobResult> { return nullptr; }, 1000);
    };
    {
        WorkerSession session(1);
        CCWorker::WorkerManagement::create<ProbeCmd>(nullptr, probe, CMD_CONTINUE, CMD_CONTINUE);
        REQUIRE(waitUntil([&] { return probe->started.load() == 1; }, 2000));
    }
    CHECK(probe->shutdowns.load() == 1);
    CHECK(timer->load() == 0);
    CHECK(job->load() == 0);
    CHECK(probe->timeouts.load() == 0);
    CHECK(probe->jobResults.load() == 0);
    CHECK(probe->jobTimeouts.load() == 0);
}

TEST(on_shutdown_can_send_reply) {
    auto probe = std::make_shared<Probe>();
    auto ok = std::make_shared<std::atomic<int>>(-1);
    probe->shutdownHook = [ok](CCWorker::Context& ctx) {
        *ok = ctx.reply(std::make_unique<TestIpMsg>(0x2002)) ? 1 : 0;
    };
    auto sender = std::make_shared<FakeSender>();
    SenderScope scope(sender);
    {
        WorkerSession session(1);
        CCWorker::WorkerManagement::createFromRequest<ProbeCmd>(
            std::make_unique<TestIpMsg>(0x1002, 7), testPeer(1, 1), probe, CMD_CONTINUE, CMD_CONTINUE);
        REQUIRE(waitUntil([&] { return probe->started.load() == 1; }, 2000));
    }
    CHECK(ok->load() == 1);
    auto sent = sender->copy();
    REQUIRE(sent.size() == 1);
    CHECK(sent[0].id == 0x2002);
    CHECK(sent[0].tid == 7);
}

TEST(exception_in_on_shutdown_does_not_stop_others) {
    auto thrower = std::make_shared<Probe>();
    auto other = std::make_shared<Probe>();
    thrower->shutdownHook = [](CCWorker::Context&) { throw std::runtime_error("boom in onShutdown"); };
    {
        WorkerSession session(1);
        CCWorker::WorkerManagement::create<ProbeCmd>(nullptr, thrower, CMD_CONTINUE, CMD_CONTINUE);
        CCWorker::WorkerManagement::create<ProbeCmd>(nullptr, other, CMD_CONTINUE, CMD_CONTINUE);
        REQUIRE(waitUntil([&] { return thrower->started.load() == 1 && other->started.load() == 1; }, 2000));
    }
    CHECK(thrower->shutdowns.load() == 1);
    CHECK(other->shutdowns.load() == 1);
    CHECK(thrower->destroyed.load() == 1);
    CHECK(other->destroyed.load() == 1);
}

TEST(create_in_on_shutdown_is_rejected) {
    auto probe = std::make_shared<Probe>();
    auto child = std::make_shared<Probe>();
    auto valid = std::make_shared<std::atomic<int>>(-1);
    probe->shutdownHook = [child, valid](CCWorker::Context&) {
        auto ref = CCWorker::WorkerManagement::create<ProbeCmd>(nullptr, child, CMD_CONTINUE, CMD_CONTINUE);
        *valid = ref.valid() ? 1 : 0;
    };
    {
        WorkerSession session(1);
        CCWorker::WorkerManagement::create<ProbeCmd>(nullptr, probe, CMD_CONTINUE, CMD_CONTINUE);
        REQUIRE(waitUntil([&] { return probe->started.load() == 1; }, 2000));
    }
    CHECK(valid->load() == 0);
    CHECK(child->started.load() == 0);
    CHECK(child->destroyed.load() == 0);
}

TEST(router_stop_drops_incoming) {
    RouterSession router;
    std::atomic<int> hits{0};
    auto handler = [&](std::unique_ptr<CCMessage::IMessage>, CCPeer::PeerPtr) { hits++; };
    uint32_t ch = CCMessaging::MessageRouter::addChannel(std::make_shared<NullChannel>());
    REQUIRE(ch != 0);
    CCMessaging::MessageRouter::registerMessage(0x1002, [] { return std::make_unique<TestIpMsg>(); });
    REQUIRE(CCMessaging::MessageRouter::registerHandler(0x1002, handler));
    TestIpMsg req(0x1002, 5);
    uint8_t buf[32];
    int n = req.encode(buf, sizeof(buf));
    REQUIRE(n > 0);

    CCMessaging::MessageRouter::Stop();
    CCMessaging::MessageRouter::Stop();   // idempotent
    CCMessaging::MessageRouter::onReceive(ch, buf, n, 1);
    CHECK(hits.load() == 0);
    CHECK(CCMessaging::MessageRouter::stats().droppedStopped == 1);

    CCMessaging::MessageRouter::Reset();
    CHECK(CCMessaging::MessageRouter::stats().droppedStopped == 0);
    CCMessaging::MessageRouter::Init();
    ch = CCMessaging::MessageRouter::addChannel(std::make_shared<NullChannel>());
    CCMessaging::MessageRouter::registerMessage(0x1002, [] { return std::make_unique<TestIpMsg>(); });
    REQUIRE(CCMessaging::MessageRouter::registerHandler(0x1002, handler));
    CCMessaging::MessageRouter::onReceive(ch, buf, n, 1);
    CHECK(hits.load() == 1);
    CHECK(CCMessaging::MessageRouter::stats().droppedStopped == 0);
}

TEST(pending_request_at_shutdown_no_reply_timeout) {
    auto probe = std::make_shared<Probe>();
    auto tid = std::make_shared<std::atomic<uint64_t>>(0);
    probe->startHook = [tid](CCWorker::Context& ctx, const CCMessage::IMessage*) {
        *tid = ctx.sendRequest(std::make_unique<TestIpMsg>(0x1002), testPeer(), 3600000);
        return CMD_CONTINUE;
    };
    auto sender = std::make_shared<FakeSender>();
    SenderScope scope(sender);
    size_t before = CCWorker::TidTable::size();
    {
        WorkerSession session(1);
        CCWorker::WorkerManagement::create<ProbeCmd>(nullptr, probe, CMD_CONTINUE, CMD_CONTINUE);
        REQUIRE(waitUntil([&] { return tid->load() != 0; }, 2000));
        CHECK(CCWorker::TidTable::size() == before + 1);
    }
    CHECK(probe->replyTimeouts.load() == 0);
    CHECK(probe->shutdowns.load() == 1);
    CHECK(probe->destroyed.load() == 1);
    CHECK(CCWorker::TidTable::size() == before);
}

// Regression (ledger split, step 1): Shutdown() while one command holds both a pending
// request and a running job: tid table back to its old size, no callback after onShutdown.
TEST(shutdown_with_tx_and_job_cleans_both) {
    auto probe = std::make_shared<Probe>();
    auto tid = std::make_shared<std::atomic<uint64_t>>(0);
    auto entered = std::make_shared<std::atomic<int>>(0);
    probe->startHook = [tid, entered](CCWorker::Context& ctx, const CCMessage::IMessage*) {
        *tid = ctx.sendRequest(std::make_unique<TestIpMsg>(0x1002), testPeer(), 3600000);
        ctx.runBlocking([entered] {
            *entered = 1;
            std::this_thread::sleep_for(std::chrono::milliseconds(100));
            return std::make_unique<IntResult>(1);
        }, 3600000);
        return CMD_CONTINUE;
    };
    auto sender = std::make_shared<FakeSender>();
    SenderScope scope(sender);
    size_t before = CCWorker::TidTable::size();
    {
        CCWorker::WorkerConfig cfg;
        cfg.numberWorker = 1;
        cfg.blockingThreads = 1;
        cfg.blockingQueueLimit = 10;
        WorkerSession session(cfg);
        CCWorker::WorkerManagement::create<ProbeCmd>(nullptr, probe, CMD_CONTINUE, CMD_CONTINUE);
        REQUIRE(waitUntil([&] { return tid->load() != 0 && entered->load() == 1; }, 2000));
        CHECK(CCWorker::TidTable::size() == before + 1);
        CCWorker::WorkerManagement::Shutdown();
        CHECK(CCWorker::TidTable::size() == before);
        CHECK(probe->shutdowns.load() == 1);
        CHECK(probe->destroyed.load() == 1);
        std::this_thread::sleep_for(std::chrono::milliseconds(50));
        auto order = copyOrder(*probe);
        REQUIRE(!order.empty());
        CHECK(order.back() == 'D');   // nothing after onShutdown
    }
    CHECK(probe->replyTimeouts.load() == 0);
    CHECK(probe->jobResults.load() == 0);
    CHECK(probe->jobTimeouts.load() == 0);
}
