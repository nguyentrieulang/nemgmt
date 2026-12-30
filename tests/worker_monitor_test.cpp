#include "testlib.h"
#include "test_helpers.h"

#include <atomic>
#include <chrono>
#include <cstdio>
#include <fstream>
#include <memory>
#include <string>
#include <thread>

#include "worker/WorkerConfig.h"

// Callback / timer metrics, the monitor thread and getStats (step 5).

namespace {
using Gate = std::shared_ptr<std::atomic<int>>;

Gate makeGate() { return std::make_shared<std::atomic<int>>(0); }

void waitGate(const Gate& gate, int ms = 5000) {
    auto end = std::chrono::steady_clock::now() + std::chrono::milliseconds(ms);
    while (gate->load() == 0 && std::chrono::steady_clock::now() < end)
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
}

CCWorker::WorkerConfig oneWorker() {
    CCWorker::WorkerConfig cfg;
    cfg.numberWorker = 1;
    return cfg;
}

CCWorker::WorkerStats stats0() {
    auto all = CCWorker::WorkerManagement::getStats();
    return all.empty() ? CCWorker::WorkerStats() : all[0];
}

// Writes into the scratch directory of this process.
std::string writeTempIni(const char* name, const std::string& text) {
    const std::string path = testScratchDir() + name;
    std::ofstream out(path.c_str(), std::ios::trunc);
    out << text;
    return path;
}

// Opens the gate on the way out, so Shutdown() never waits on a blocked callback.
struct GateOpener {
    explicit GateOpener(Gate g) : gate(std::move(g)) {}
    ~GateOpener() { gate->store(1); }
    Gate gate;
};
}

TEST(callbacks_counted_and_slow_callback_detected) {
    auto cfg = oneWorker();
    cfg.slowCallbackMs = 20;
    auto probe = std::make_shared<Probe>();
    probe->startHook = [](CCWorker::Context&, const CCMessage::IMessage*) {
        std::this_thread::sleep_for(std::chrono::milliseconds(40));
        return CMD_CONTINUE;
    };
    WorkerSession session(cfg);
    auto ref = CCWorker::WorkerManagement::create<ProbeCmd>(nullptr, probe, CMD_CONTINUE, CMD_CONTINUE);
    REQUIRE(ref.valid());
    for (int i = 0; i < 5; ++i)
        CHECK(CCWorker::WorkerManagement::sendMessage(ref, std::make_unique<TestMsg>(i)));
    REQUIRE(waitUntil([&] { return stats0().callbacks >= 6; }, 2000));
    auto s = stats0();
    CHECK(s.callbacks >= 6);
    CHECK(s.slowCallbacks == 1);
    CHECK(s.maxCallbackUs >= 40000);
}

TEST(timer_lag_measured) {
    auto cfg = oneWorker();
    cfg.lateTimerMs = 10;
    auto probe = std::make_shared<Probe>();
    probe->startHook = [](CCWorker::Context& ctx, const CCMessage::IMessage*) {
        ctx.startTimer(5);
        std::this_thread::sleep_for(std::chrono::milliseconds(40));
        return CMD_CONTINUE;
    };
    WorkerSession session(cfg);
    CCWorker::WorkerManagement::create<ProbeCmd>(nullptr, probe, CMD_CONTINUE, CMD_CONTINUE);
    REQUIRE(waitUntil([&] { return probe->timeouts.load() == 1; }, 2000));
    auto s = stats0();
    CHECK(s.timersFired >= 1);
    CHECK(s.lateTimers >= 1);
    CHECK(s.maxTimerLagUs >= 30000);
}

TEST(current_callback_visible_while_running) {
    Gate gate = makeGate();
    auto probe = std::make_shared<Probe>();
    probe->msgHook = [gate](CCWorker::Context&, const CCMessage::IMessage&) {
        waitGate(gate);
        return CMD_CONTINUE;
    };
    WorkerSession session(oneWorker());
    GateOpener opener(gate);
    auto ref = CCWorker::WorkerManagement::create<ProbeCmd>(nullptr, probe, CMD_CONTINUE, CMD_CONTINUE);
    REQUIRE(waitUntil([&] { return probe->started.load() == 1; }, 2000));
    REQUIRE(waitUntil([&] { return stats0().currentCallbackUs == 0; }, 2000));
    REQUIRE(CCWorker::WorkerManagement::sendMessage(ref, std::make_unique<TestMsg>(1)));
    REQUIRE(waitUntil([&] { return probe->messages.load() == 1; }, 2000));
    std::this_thread::sleep_for(std::chrono::milliseconds(30));
    CHECK(stats0().currentCallbackUs > 0);
    CHECK(stats0().currentCallbackUs >= 25000);
    gate->store(1);
    CHECK(waitUntil([&] { return stats0().currentCallbackUs == 0; }, 2000));
}

TEST(monitor_thread_runs_and_stops_cleanly) {
    auto cfg = oneWorker();
    cfg.monitorIntervalMs = 10;
    cfg.stuckWorkerMs = 20;
    cfg.statsLogIntervalMs = 20;
    auto probe = std::make_shared<Probe>();
    probe->startHook = [](CCWorker::Context&, const CCMessage::IMessage*) {
        std::this_thread::sleep_for(std::chrono::milliseconds(60));
        return CMD_CONTINUE;
    };
    WorkerSession session(cfg);
    CCWorker::WorkerManagement::create<ProbeCmd>(nullptr, probe, CMD_CONTINUE, CMD_CONTINUE);
    REQUIRE(waitUntil([&] { return stats0().callbacks >= 1; }, 2000));
    std::this_thread::sleep_for(std::chrono::milliseconds(30));
    auto t0 = std::chrono::steady_clock::now();
    CCWorker::WorkerManagement::Shutdown();
    auto took = std::chrono::steady_clock::now() - t0;
    CHECK(took < std::chrono::seconds(1));
    CHECK(probe->destroyed.load() == 1);
    CHECK(CCWorker::WorkerManagement::getStats().empty());
}

TEST(get_stats_empty_when_not_initialised) {
    CCWorker::WorkerManagement::Shutdown();
    CHECK(CCWorker::WorkerManagement::getStats().empty());
    CCWorker::WorkerConfig cfg;
    cfg.numberWorker = 3;
    CCWorker::WorkerManagement::Init(cfg);
    auto all = CCWorker::WorkerManagement::getStats();
    CHECK(all.size() == 3);
    for (size_t i = 0; i < all.size(); ++i) CHECK(all[i].index == i);
    CCWorker::WorkerManagement::Shutdown();
    CHECK(CCWorker::WorkerManagement::getStats().empty());
}

TEST(config_loads_new_keys) {
    CCWorker::WorkerConfig defaults;
    CHECK(defaults.queueLimit == 10000);
    CHECK(defaults.dropWarnIntervalMs == 5000);
    CHECK(defaults.slowCallbackMs == 100);
    CHECK(defaults.lateTimerMs == 50);
    CHECK(defaults.monitorIntervalMs == 1000);
    CHECK(defaults.stuckWorkerMs == 1000);
    CHECK(defaults.statsLogIntervalMs == 60000);

    std::string path = writeTempIni("monitor_keys.ini",
        "[worker]\n"
        "queue_limit = 123\n"
        "drop_warn_interval_ms = 456\n"
        "slow_callback_ms = 7\n"
        "late_timer_ms = 8\n"
        "monitor_interval_ms = 0\n"
        "stuck_worker_ms = 9\n"
        "stats_log_interval_ms = 10\n");
    CCWorker::WorkerConfig cfg;
    bool ok = CCWorker::loadWorkerConfig(path, cfg);
    std::remove(path.c_str());
    REQUIRE(ok);
    CHECK(cfg.queueLimit == 123);
    CHECK(cfg.dropWarnIntervalMs == 456);
    CHECK(cfg.slowCallbackMs == 7);
    CHECK(cfg.lateTimerMs == 8);
    CHECK(cfg.monitorIntervalMs == 0);
    CHECK(cfg.stuckWorkerMs == 9);
    CHECK(cfg.statsLogIntervalMs == 10);
}
