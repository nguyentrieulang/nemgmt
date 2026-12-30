#include "testlib.h"
#include "test_helpers.h"

#include <chrono>
#include <cstdio>
#include <fstream>
#include <memory>
#include <string>
#include <thread>
#include <vector>

#include "worker/WorkerConfig.h"

// WorkerConfig, loadWorkerConfig (ini) and worker groups / createIn.

namespace {
// Writes into the scratch directory of this process.
std::string writeTempIni(const char* name, const std::string& text) {
    const std::string path = testScratchDir() + name;
    std::ofstream out(path.c_str(), std::ios::trunc);
    out << text;
    return path;
}

bool sameConfig(const CCWorker::WorkerConfig& a, const CCWorker::WorkerConfig& b) {
    return a.numberWorker == b.numberWorker && a.blockingThreads == b.blockingThreads &&
           a.blockingQueueLimit == b.blockingQueueLimit && a.groups == b.groups;
}

CCWorker::WorkerConfig sample() {
    CCWorker::WorkerConfig cfg;
    cfg.numberWorker = 3;
    cfg.blockingThreads = 5;
    cfg.blockingQueueLimit = 77;
    cfg.groups["keep"] = {1};
    return cfg;
}
}

TEST(config_defaults) {
    CCWorker::WorkerConfig cfg;
    CHECK(cfg.numberWorker == 1);
    CHECK(cfg.blockingThreads == 4);
    CHECK(cfg.blockingQueueLimit == 10000);
    CHECK(cfg.groups.empty());
}

TEST(load_config_reads_all_keys) {
    std::string path = writeTempIni("worker_config_all.ini",
        "[worker]\n"
        "count = 6\n"
        "blocking_threads = 2\n"
        "blocking_queue_limit = 50\n"
        "\n"
        "[worker.groups]\n"
        "; name = comma-separated worker indices\n"
        "realtime = 0\n"
        "io = 1, 2\n");
    CCWorker::WorkerConfig cfg;
    REQUIRE(CCWorker::loadWorkerConfig(path, cfg));
    CHECK(cfg.numberWorker == 6);
    CHECK(cfg.blockingThreads == 2);
    CHECK(cfg.blockingQueueLimit == 50);
    CHECK(cfg.groups.size() == 2);
    CHECK((cfg.groups["io"] == std::vector<uint16_t>{1, 2}));
    CHECK((cfg.groups["realtime"] == std::vector<uint16_t>{0}));
    std::remove(path.c_str());
}

TEST(load_config_missing_file_keeps_cfg) {
    CCWorker::WorkerConfig cfg = sample();
    CHECK(!CCWorker::loadWorkerConfig("build/no_such_dir/no_such_file.ini", cfg));
    CHECK(sameConfig(cfg, sample()));
}

TEST(load_config_bad_value_keeps_cfg) {
    std::string path = writeTempIni("worker_config_bad.ini",
        "[worker]\n"
        "blocking_threads = 2\n"
        "count = abc\n");
    CCWorker::WorkerConfig cfg = sample();
    CHECK(!CCWorker::loadWorkerConfig(path, cfg));
    CHECK(sameConfig(cfg, sample()));
    std::remove(path.c_str());

    path = writeTempIni("worker_config_bad_group.ini",
        "[worker]\n"
        "count = 2\n"
        "[worker.groups]\n"
        "io = 1,x\n");
    CHECK(!CCWorker::loadWorkerConfig(path, cfg));
    CHECK(sameConfig(cfg, sample()));
    std::remove(path.c_str());
}

TEST(createIn_uses_only_group_workers) {
    auto probe = std::make_shared<Probe>();
    CCWorker::WorkerConfig cfg;
    cfg.numberWorker = 4;
    cfg.groups["g"] = {2, 3};
    WorkerSession session(cfg);
    int on2 = 0, on3 = 0, other = 0;
    for (int i = 0; i < 6; i++) {
        auto ref = CCWorker::WorkerManagement::createIn<ProbeCmd>("g", nullptr, probe, CMD_CONTINUE, CMD_CONTINUE);
        REQUIRE(ref.valid());
        if (ref.worker == 2) on2++;
        else if (ref.worker == 3) on3++;
        else other++;
    }
    CHECK(other == 0);
    CHECK(on2 == 3);
    CHECK(on3 == 3);
    REQUIRE(waitUntil([&] { return probe->started.load() == 6; }, 2000));
}

TEST(createIn_unknown_group_returns_invalid) {
    auto probe = std::make_shared<Probe>();
    CCWorker::WorkerConfig cfg;
    cfg.numberWorker = 2;
    cfg.groups["g"] = {1};
    WorkerSession session(cfg);
    int before = TestMsg::destroyed.load();
    auto ref = CCWorker::WorkerManagement::createIn<ProbeCmd>("nope", std::make_unique<TestMsg>(1),
                                                             probe, CMD_CONTINUE, CMD_CONTINUE);
    CHECK(!ref.valid());
    CHECK(TestMsg::destroyed.load() == before + 1);
    std::this_thread::sleep_for(std::chrono::milliseconds(30));
    CHECK(probe->started.load() == 0);
}

TEST(group_with_out_of_range_index_ignored) {
    auto probe = std::make_shared<Probe>();
    CCWorker::WorkerConfig cfg;
    cfg.numberWorker = 2;
    cfg.groups["g"] = {1, 99};
    WorkerSession session(cfg);
    for (int i = 0; i < 4; i++) {
        auto ref = CCWorker::WorkerManagement::createIn<ProbeCmd>("g", nullptr, probe, CMD_CONTINUE, CMD_CONTINUE);
        REQUIRE(ref.valid());
        CHECK(ref.worker == 1);
    }
    REQUIRE(waitUntil([&] { return probe->started.load() == 4; }, 2000));
}
