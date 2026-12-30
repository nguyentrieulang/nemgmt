#include "testlib.h"
#include "test_helpers.h"

#include <atomic>
#include <chrono>
#include <cstdint>
#include <memory>
#include <mutex>
#include <stdexcept>
#include <thread>
#include <vector>

using CCCommand::CommandRef;
using CCWorker::WorkerManagement;
using Clock = std::chrono::steady_clock;

namespace {

long elapsedMs(Clock::time_point start) {
    return (long)std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now() - start).count();
}

// Spin until `phase` changes, bounded so a missed wakeup fails the test instead of hanging.
void waitPhase(std::atomic<int>& phase, int current) {
    auto end = Clock::now() + std::chrono::seconds(1);
    while (phase.load() == current && Clock::now() < end)
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
}

std::vector<char> copyOrder(Probe& probe) {
    std::lock_guard<std::mutex> g(probe.mtx);
    return probe.order;
}

}

TEST(timer_fires_once_with_returned_id) {
    auto probe = std::make_shared<Probe>();
    std::atomic<uint64_t> id{0};
    probe->startHook = [&](CCWorker::Context& ctx, const CCMessage::IMessage*) {
        id = ctx.startTimer(100);
        return CMD_CONTINUE;
    };
    probe->timeoutHook = [&](CCWorker::Context&, uint64_t) { return CMD_CONTINUE; };
    auto t0 = Clock::now();
    WorkerSession session(1);
    CommandRef ref = WorkerManagement::create<ProbeCmd>(nullptr, probe, CMD_CONTINUE, CMD_CONTINUE);
    REQUIRE(ref.valid());
    REQUIRE(waitUntil([&] { return probe->timeouts.load() == 1; }, 2000));
    CHECK(elapsedMs(t0) >= 100);
    {
        std::lock_guard<std::mutex> g(probe->mtx);
        REQUIRE(probe->timerIds.size() == 1);
        CHECK(probe->timerIds[0] == id.load());
    }
    std::this_thread::sleep_for(std::chrono::milliseconds(300));
    CHECK(probe->timeouts.load() == 1);
}

TEST(timer_is_precise_not_ticked) {
    auto probe = std::make_shared<Probe>();
    probe->startHook = [&](CCWorker::Context& ctx, const CCMessage::IMessage*) {
        ctx.startTimer(20);
        return CMD_CONTINUE;
    };
    probe->timeoutHook = [&](CCWorker::Context&, uint64_t) { return CMD_STOP; };
    auto t0 = Clock::now();
    WorkerSession session(1);
    REQUIRE(WorkerManagement::create<ProbeCmd>(nullptr, probe, CMD_CONTINUE, CMD_CONTINUE).valid());
    REQUIRE(waitUntil([&] { return probe->timeouts.load() == 1; }, 2000));
    long ms = elapsedMs(t0);
    CHECK(ms >= 20);
    CHECK(ms < 400);
}

TEST(timers_fire_in_deadline_order) {
    auto probe = std::make_shared<Probe>();
    std::atomic<uint64_t> a{0}, b{0}, c{0};
    probe->startHook = [&](CCWorker::Context& ctx, const CCMessage::IMessage*) {
        a = ctx.startTimer(60);
        b = ctx.startTimer(20);
        c = ctx.startTimer(40);
        return CMD_CONTINUE;
    };
    probe->timeoutHook = [&](CCWorker::Context&, uint64_t) { return CMD_CONTINUE; };
    WorkerSession session(1);
    REQUIRE(WorkerManagement::create<ProbeCmd>(nullptr, probe, CMD_CONTINUE, CMD_CONTINUE).valid());
    REQUIRE(waitUntil([&] { return probe->timeouts.load() == 3; }, 2000));
    std::lock_guard<std::mutex> g(probe->mtx);
    REQUIRE(probe->timerIds.size() == 3);
    CHECK(probe->timerIds[0] == b.load());
    CHECK(probe->timerIds[1] == c.load());
    CHECK(probe->timerIds[2] == a.load());
}

TEST(cancelled_timer_never_fires) {
    auto probe = std::make_shared<Probe>();
    probe->startHook = [&](CCWorker::Context& ctx, const CCMessage::IMessage*) {
        uint64_t id = ctx.startTimer(50);
        ctx.cancelTimer(id);
        return CMD_CONTINUE;
    };
    WorkerSession session(1);
    REQUIRE(WorkerManagement::create<ProbeCmd>(nullptr, probe, CMD_CONTINUE, CMD_CONTINUE).valid());
    std::this_thread::sleep_for(std::chrono::milliseconds(400));
    CHECK(probe->timeouts.load() == 0);
}

TEST(cancel_in_same_round_is_honoured) {
    auto probe = std::make_shared<Probe>();
    std::atomic<uint64_t> a{0}, b{0};
    probe->startHook = [&](CCWorker::Context& ctx, const CCMessage::IMessage*) {
        a = ctx.startTimer(10);
        b = ctx.startTimer(20);
        auto until = Clock::now() + std::chrono::milliseconds(60);
        while (Clock::now() < until) {}
        return CMD_CONTINUE;
    };
    probe->timeoutHook = [&](CCWorker::Context& ctx, uint64_t id) {
        if (id == a.load()) ctx.cancelTimer(b.load());
        return CMD_CONTINUE;
    };
    WorkerSession session(1);
    REQUIRE(WorkerManagement::create<ProbeCmd>(nullptr, probe, CMD_CONTINUE, CMD_CONTINUE).valid());
    REQUIRE(waitUntil([&] { return probe->timeouts.load() >= 1; }, 2000));
    std::this_thread::sleep_for(std::chrono::milliseconds(400));
    CHECK(probe->timeouts.load() == 1);
    std::lock_guard<std::mutex> g(probe->mtx);
    REQUIRE(probe->timerIds.size() == 1);
    CHECK(probe->timerIds[0] == a.load());
}

TEST(cancel_other_commands_timer_is_rejected) {
    auto p1 = std::make_shared<Probe>();
    auto p2 = std::make_shared<Probe>();
    std::atomic<uint64_t> t{0};
    std::atomic<int> started{0};
    p1->startHook = [&](CCWorker::Context& ctx, const CCMessage::IMessage*) {
        t = ctx.startTimer(100);
        started = 1;
        return CMD_CONTINUE;
    };
    p1->timeoutHook = [&](CCWorker::Context&, uint64_t) { return CMD_STOP; };
    p2->startHook = [&](CCWorker::Context& ctx, const CCMessage::IMessage*) {
        ctx.cancelTimer(t.load());
        return CMD_STOP;
    };
    WorkerSession session(1);
    REQUIRE(WorkerManagement::create<ProbeCmd>(nullptr, p1, CMD_CONTINUE, CMD_CONTINUE).valid());
    REQUIRE(waitUntil([&] { return started.load() == 1; }, 2000));
    REQUIRE(WorkerManagement::create<ProbeCmd>(nullptr, p2, CMD_CONTINUE, CMD_CONTINUE).valid());
    REQUIRE(waitUntil([&] { return p1->timeouts.load() == 1; }, 2000));
    std::lock_guard<std::mutex> g(p1->mtx);
    REQUIRE(p1->timerIds.size() == 1);
    CHECK(p1->timerIds[0] == t.load());
}

TEST(timer_after_command_stopped_never_fires) {
    auto probe = std::make_shared<Probe>();
    probe->startHook = [&](CCWorker::Context& ctx, const CCMessage::IMessage*) {
        ctx.startTimer(100);
        return CMD_CONTINUE;
    };
    WorkerSession session(1);
    CommandRef ref = WorkerManagement::create<ProbeCmd>(nullptr, probe, CMD_CONTINUE, CMD_STOP);
    REQUIRE(ref.valid());
    REQUIRE(waitUntil([&] { return probe->started.load() == 1; }, 2000));
    CHECK(WorkerManagement::sendMessage(ref, std::make_unique<TestMsg>(1)));
    REQUIRE(waitUntil([&] { return probe->messages.load() == 1 && probe->destroyed.load() == 1; }, 2000));
    std::this_thread::sleep_for(std::chrono::milliseconds(400));
    CHECK(probe->timeouts.load() == 0);
}

TEST(stop_by_message_in_same_round_suppresses_timer) {
    auto probe = std::make_shared<Probe>();
    std::atomic<int> phase{0};
    std::atomic<int> msgN{0};
    probe->startHook = [&](CCWorker::Context&, const CCMessage::IMessage*) {
        phase.store(1);
        waitPhase(phase, 1);
        return CMD_CONTINUE;
    };
    probe->msgHook = [&](CCWorker::Context& ctx, const CCMessage::IMessage&) {
        int n = msgN.fetch_add(1);
        if (n == 0) {
            ctx.startTimer(0);
            return CMD_CONTINUE;
        }
        return CMD_STOP;
    };
    WorkerSession session(1);
    CommandRef ref = WorkerManagement::create<ProbeCmd>(nullptr, probe, CMD_CONTINUE, CMD_CONTINUE);
    REQUIRE(ref.valid());
    REQUIRE(waitUntil([&] { return phase.load() == 1; }, 2000));
    CHECK(WorkerManagement::sendMessage(ref, std::make_unique<TestMsg>(1)));
    CHECK(WorkerManagement::sendMessage(ref, std::make_unique<TestMsg>(2)));
    phase.store(2);
    REQUIRE(waitUntil([&] { return probe->destroyed.load() == 1; }, 2000));
    CHECK(probe->timeouts.load() == 0);
    CHECK(probe->messages.load() == 2);
    std::vector<char> order = copyOrder(*probe);
    REQUIRE(order.size() == 3);
    CHECK(order[0] == 'S');
    CHECK(order[1] == 'M');
    CHECK(order[2] == 'M');
}

TEST(events_before_timers_in_same_round) {
    auto probe = std::make_shared<Probe>();
    std::atomic<int> phase{0};
    std::atomic<int> msgN{0};
    probe->startHook = [&](CCWorker::Context&, const CCMessage::IMessage*) {
        phase.store(1);
        waitPhase(phase, 1);
        return CMD_CONTINUE;
    };
    probe->msgHook = [&](CCWorker::Context& ctx, const CCMessage::IMessage&) {
        int n = msgN.fetch_add(1);
        if (n == 0) ctx.startTimer(0);
        return CMD_CONTINUE;
    };
    probe->timeoutHook = [&](CCWorker::Context&, uint64_t) { return CMD_STOP; };
    WorkerSession session(1);
    CommandRef ref = WorkerManagement::create<ProbeCmd>(nullptr, probe, CMD_CONTINUE, CMD_CONTINUE);
    REQUIRE(ref.valid());
    REQUIRE(waitUntil([&] { return phase.load() == 1; }, 2000));
    CHECK(WorkerManagement::sendMessage(ref, std::make_unique<TestMsg>(1)));
    CHECK(WorkerManagement::sendMessage(ref, std::make_unique<TestMsg>(2)));
    phase.store(2);
    REQUIRE(waitUntil([&] { return probe->destroyed.load() == 1; }, 2000));
    std::vector<char> order = copyOrder(*probe);
    REQUIRE(order.size() == 4);
    CHECK(order[0] == 'S');
    CHECK(order[1] == 'M');
    CHECK(order[2] == 'M');
    CHECK(order[3] == 'T');
}

TEST(zero_ms_timer_chain_does_not_starve_events) {
    auto probe = std::make_shared<Probe>();
    probe->startHook = [&](CCWorker::Context& ctx, const CCMessage::IMessage*) {
        ctx.startTimer(0);
        return CMD_CONTINUE;
    };
    probe->timeoutHook = [&](CCWorker::Context& ctx, uint64_t) {
        if (probe->timeouts.load() < 100000) {
            ctx.startTimer(0);
            return CMD_CONTINUE;
        }
        return CMD_CONTINUE;
    };
    probe->msgHook = [&](CCWorker::Context&, const CCMessage::IMessage&) {
        return CMD_STOP;
    };
    WorkerSession session(1);
    CommandRef ref = WorkerManagement::create<ProbeCmd>(nullptr, probe, CMD_CONTINUE, CMD_CONTINUE);
    REQUIRE(ref.valid());
    REQUIRE(waitUntil([&] { return probe->timeouts.load() >= 10; }, 2000));
    CHECK(WorkerManagement::sendMessage(ref, std::make_unique<TestMsg>(1)));
    // destroyed is incremented in the destructor, which runs after onMessage returns.
    // messages is incremented before that, so wait for the destructor instead of sampling it.
    REQUIRE(waitUntil([&] { return probe->destroyed.load() == 1; }, 2000));
    CHECK(probe->messages.load() == 1);
    CHECK(probe->timeouts.load() < 100000);
}

TEST(timer_started_in_onTimeout_fires_next_round) {
    auto probe = std::make_shared<Probe>();
    probe->startHook = [&](CCWorker::Context& ctx, const CCMessage::IMessage*) {
        ctx.startTimer(20);
        return CMD_CONTINUE;
    };
    probe->timeoutHook = [&](CCWorker::Context& ctx, uint64_t) {
        if (probe->timeouts.load() == 1) {
            ctx.startTimer(30);
            return CMD_CONTINUE;
        }
        return CMD_STOP;
    };
    WorkerSession session(1);
    REQUIRE(WorkerManagement::create<ProbeCmd>(nullptr, probe, CMD_CONTINUE, CMD_CONTINUE).valid());
    REQUIRE(waitUntil([&] { return probe->destroyed.load() == 1; }, 2000));
    CHECK(probe->timeouts.load() == 2);
}

TEST(huge_timer_never_fires_and_shutdown_is_fast) {
    auto probe = std::make_shared<Probe>();
    probe->startHook = [&](CCWorker::Context& ctx, const CCMessage::IMessage*) {
        ctx.startTimer(UINT64_MAX);
        ctx.startTimer(3600000);
        return CMD_CONTINUE;
    };
    WorkerSession session(1);
    REQUIRE(WorkerManagement::create<ProbeCmd>(nullptr, probe, CMD_CONTINUE, CMD_CONTINUE).valid());
    REQUIRE(waitUntil([&] { return probe->started.load() == 1; }, 2000));
    std::this_thread::sleep_for(std::chrono::milliseconds(200));
    CHECK(probe->timeouts.load() == 0);
    auto t0 = Clock::now();
    WorkerManagement::Shutdown();
    CHECK(elapsedMs(t0) < 1000);
    CHECK(probe->destroyed.load() == 1);
}

TEST(exception_in_onTimeout_stops_command_and_its_timers) {
    auto probe = std::make_shared<Probe>();
    std::atomic<uint64_t> a{0};
    probe->startHook = [&](CCWorker::Context& ctx, const CCMessage::IMessage*) {
        a = ctx.startTimer(10);
        ctx.startTimer(200);
        return CMD_CONTINUE;
    };
    probe->timeoutHook = [&](CCWorker::Context&, uint64_t) -> int {
        throw std::runtime_error("timer");
    };
    WorkerSession session(1);
    REQUIRE(WorkerManagement::create<ProbeCmd>(nullptr, probe, CMD_CONTINUE, CMD_CONTINUE).valid());
    REQUIRE(waitUntil([&] { return probe->destroyed.load() == 1; }, 2000));
    std::this_thread::sleep_for(std::chrono::milliseconds(400));
    std::lock_guard<std::mutex> g(probe->mtx);
    REQUIRE(probe->timerIds.size() == 1);
    CHECK(probe->timerIds[0] == a.load());
}

TEST(timer_ids_are_per_worker_and_increasing) {
    auto probe = std::make_shared<Probe>();
    std::atomic<uint64_t> i1{0}, i2{0}, i3{0};
    probe->startHook = [&](CCWorker::Context& ctx, const CCMessage::IMessage*) {
        i1 = ctx.startTimer(1000);
        i2 = ctx.startTimer(1000);
        i3 = ctx.startTimer(1000);
        return CMD_STOP;
    };
    WorkerSession session(1);
    REQUIRE(WorkerManagement::create<ProbeCmd>(nullptr, probe, CMD_CONTINUE, CMD_CONTINUE).valid());
    REQUIRE(waitUntil([&] { return probe->destroyed.load() == 1; }, 2000));
    CHECK(i1.load() >= 1);
    CHECK(i2.load() == i1.load() + 1);
    CHECK(i3.load() == i2.load() + 1);
}
