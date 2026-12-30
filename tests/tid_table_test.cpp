#include "testlib.h"

#include <atomic>
#include <cstdint>
#include <thread>
#include <unordered_set>
#include <vector>

#include "worker/TidTable.h"

namespace {
struct RngScope {
    explicit RngScope(uint32_t (*fn)()) { CCWorker::TidTable::setRandomForTest(fn); }
    ~RngScope() { CCWorker::TidTable::setRandomForTest(nullptr); }
    RngScope(const RngScope&) = delete;
    RngScope& operator=(const RngScope&) = delete;
};

struct TidCleaner {
    std::vector<uint64_t> tids;
    ~TidCleaner() {
        for (uint64_t t : tids) CCWorker::TidTable::erase(t);
    }
};

uint32_t always7() { return 7; }

int gScriptIdx = 0;
uint32_t gScript[4] = {};
uint32_t scripted() {
    return gScript[gScriptIdx++];
}

std::atomic<uint32_t> gCount{1};
uint32_t counting() { return gCount.fetch_add(1); }
}

TEST(tid_alloc_find_erase_roundtrip) {
    size_t before = CCWorker::TidTable::size();
    CCCommand::CommandRef owner{3, 9};
    uint64_t tid = CCWorker::TidTable::allocAndInsert(owner);
    CHECK(tid != 0);
    auto found = CCWorker::TidTable::find(tid);
    REQUIRE(found.has_value());
    CHECK(found->worker == 3);
    CHECK(found->id == 9);
    CHECK(!CCWorker::TidTable::find(0).has_value());
    CCWorker::TidTable::erase(tid);
    CHECK(!CCWorker::TidTable::find(tid).has_value());
    CHECK(CCWorker::TidTable::size() == before);
}

TEST(tid_zero_never_issued) {
    RngScope rng(scripted);
    gScriptIdx = 0;
    gScript[0] = 0;
    gScript[1] = 0;
    gScript[2] = 5;
    CCWorker::TidTable::setSeqForTest(0);
    uint64_t tid = CCWorker::TidTable::allocAndInsert({0, 1});
    CHECK(tid == 5);
    CCWorker::TidTable::erase(tid);
}

TEST(tid_seq_wraps) {
    RngScope rng(always7);
    CCWorker::TidTable::setSeqForTest(0xFFFFFFFFu);
    uint64_t first = CCWorker::TidTable::allocAndInsert({0, 1});
    uint64_t second = CCWorker::TidTable::allocAndInsert({0, 1});
    CHECK((first >> 32) == 0xFFFFFFFFu);
    CHECK((second >> 32) == 0u);
    CHECK((first & 0xFFFFFFFFu) == 7u);
    CHECK((second & 0xFFFFFFFFu) == 7u);
    CCWorker::TidTable::erase(first);
    CCWorker::TidTable::erase(second);
}

TEST(tid_collision_retries_then_advances_seq) {
    RngScope rng(always7);
    CCWorker::TidTable::setSeqForTest(100);
    uint64_t first = CCWorker::TidTable::allocAndInsert({0, 1});
    CCWorker::TidTable::setSeqForTest(100);
    uint64_t second = CCWorker::TidTable::allocAndInsert({0, 1});
    CHECK(first != second);
    CHECK((first >> 32) == 100u);
    CHECK((second >> 32) == 101u);
    CCWorker::TidTable::erase(first);
    CCWorker::TidTable::erase(second);
}

TEST(tid_random_part_varies) {
    TidCleaner cleaner;
    cleaner.tids.reserve(100);
    std::unordered_set<uint32_t> low;
    for (int i = 0; i < 100; i++) {
        uint64_t tid = CCWorker::TidTable::allocAndInsert({0, 1});
        REQUIRE(tid != 0);
        cleaner.tids.push_back(tid);
        low.insert(static_cast<uint32_t>(tid));
    }
    CHECK(low.size() >= 90u);
}

TEST(tid_alloc_is_unique_across_threads) {
    constexpr int kThreads = 4;
    constexpr int kEach = 10000;
    std::vector<std::vector<uint64_t>> parts(kThreads);
    std::vector<std::thread> threads;
    for (int t = 0; t < kThreads; t++) {
        threads.emplace_back([&, t] {
            parts[t].reserve(kEach);
            for (int i = 0; i < kEach; i++) {
                uint64_t tid = CCWorker::TidTable::allocAndInsert({0, 1});
                parts[t].push_back(tid);
            }
        });
    }
    for (auto& th : threads) th.join();
    std::unordered_set<uint64_t> all;
    for (const auto& part : parts) {
        CHECK(part.size() == static_cast<size_t>(kEach));
        for (uint64_t tid : part) {
            CHECK(tid != 0);
            all.insert(tid);
            CCWorker::TidTable::erase(tid);
        }
    }
    CHECK(all.size() == static_cast<size_t>(kThreads * kEach));
}

TEST(tid_table_full_returns_zero) {
    RngScope rng(counting);
    gCount = 1;
    size_t before = CCWorker::TidTable::size();
    TidCleaner cleaner;
    cleaner.tids.reserve(CCWorker::TidTable::kMaxPendingTx);
    while (CCWorker::TidTable::size() < CCWorker::TidTable::kMaxPendingTx) {
        uint64_t tid = CCWorker::TidTable::allocAndInsert({0, 1});
        REQUIRE(tid != 0);
        cleaner.tids.push_back(tid);
    }
    CHECK(CCWorker::TidTable::allocAndInsert({0, 1}) == 0);
    CHECK(CCWorker::TidTable::size() == CCWorker::TidTable::kMaxPendingTx);
    for (uint64_t tid : cleaner.tids) CCWorker::TidTable::erase(tid);
    cleaner.tids.clear();
    CHECK(CCWorker::TidTable::size() == before);
}
