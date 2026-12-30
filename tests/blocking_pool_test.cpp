#include "testlib.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <memory>
#include <mutex>
#include <thread>
#include <vector>

#include "worker/BlockingPool.h"

using CCWorker::BlockingPool;

TEST(pool_runs_jobs_on_other_threads) {
    BlockingPool pool(2, 100);
    pool.start();
    CHECK(pool.threadCount() == 2);
    std::mutex mtx;
    std::vector<std::thread::id> ids;
    std::atomic<int> done{0};
    for (int i = 0; i < 10; i++) {
        REQUIRE(pool.submit([&] {
            {
                std::lock_guard<std::mutex> g(mtx);
                ids.push_back(std::this_thread::get_id());
            }
            done++;
        }));
    }
    REQUIRE(waitUntil([&] { return done.load() == 10; }, 2000));
    pool.stop();
    REQUIRE(ids.size() == 10);
    for (auto id : ids) CHECK(id != std::this_thread::get_id());
}

TEST(pool_concurrency_is_bounded_by_thread_count) {
    BlockingPool pool(3, 100);
    pool.start();
    std::atomic<int> running{0};
    std::atomic<int> maxRunning{0};
    std::atomic<int> done{0};
    for (int i = 0; i < 10; i++) {
        REQUIRE(pool.submit([&] {
            int now = ++running;
            int seen = maxRunning.load();
            while (now > seen && !maxRunning.compare_exchange_weak(seen, now)) {}
            std::this_thread::sleep_for(std::chrono::milliseconds(20));
            running--;
            done++;
        }));
    }
    REQUIRE(waitUntil([&] { return done.load() == 10; }, 2000));
    pool.stop();
    CHECK(maxRunning.load() == 3);
}

TEST(pool_queue_limit_rejects) {
    BlockingPool pool(1, 2);
    pool.start();
    std::atomic<int> open{0};
    std::atomic<int> entered{0};
    std::atomic<int> done{0};
    REQUIRE(pool.submit([&] {
        entered = 1;
        while (open.load() == 0) std::this_thread::sleep_for(std::chrono::milliseconds(1));
        done++;
    }));
    REQUIRE(waitUntil([&] { return entered.load() == 1; }, 2000));   // first job left the queue
    CHECK(pool.submit([&] { done++; }));
    CHECK(pool.submit([&] { done++; }));
    CHECK(pool.queued() == 2);
    CHECK(!pool.submit([&] { done++; }));
    open = 1;
    REQUIRE(waitUntil([&] { return done.load() == 3; }, 2000));
    pool.stop();
    CHECK(done.load() == 3);
}

TEST(pool_stop_drops_queued_and_waits_running) {
    BlockingPool pool(1, 10);
    pool.start();
    std::atomic<int> aStarted{0};
    std::atomic<int> aDone{0};
    std::atomic<int> bRan{0};
    auto token = std::make_shared<int>(7);
    std::weak_ptr<int> watch = token;
    REQUIRE(pool.submit([&] {
        aStarted = 1;
        std::this_thread::sleep_for(std::chrono::milliseconds(50));
        aDone = 1;
    }));
    REQUIRE(pool.submit([&bRan, token] { bRan++; (void)token; }));
    token.reset();
    REQUIRE(waitUntil([&] { return aStarted.load() == 1; }, 2000));
    pool.stop();
    CHECK(aDone.load() == 1);
    CHECK(bRan.load() == 0);
    CHECK(watch.expired());   // B's captures were destroyed
}

TEST(pool_stop_is_idempotent_and_submit_after_stop_fails) {
    BlockingPool pool(2, 10);
    pool.start();
    pool.stop();
    pool.stop();
    std::atomic<int> ran{0};
    CHECK(!pool.submit([&] { ran++; }));
    pool.start();             // no restart after stop
    CHECK(!pool.submit([&] { ran++; }));
    CHECK(ran.load() == 0);
}

TEST(pool_zero_threads_is_disabled) {
    BlockingPool pool(0, 10);
    pool.start();
    CHECK(pool.threadCount() == 0);
    CHECK(!pool.submit([] {}));
    pool.stop();
}

TEST(pool_queue_limit_zero_is_unlimited) {
    BlockingPool pool(1, 0);
    pool.start();
    std::atomic<bool> release{false};
    std::atomic<int> done{0};
    for (int i = 0; i < 50; ++i) {
        CHECK(pool.submit([&] {
            while (!release.load()) std::this_thread::sleep_for(std::chrono::milliseconds(1));
            done++;
        }));
    }
    release = true;
    auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(5);
    while (done.load() < 50 && std::chrono::steady_clock::now() < deadline)
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    CHECK(done.load() == 50);
    pool.stop();
}
