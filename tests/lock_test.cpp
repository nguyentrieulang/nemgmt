#include "testlib.h"
#include <atomic>
#include <chrono>
#include <memory>
#include <thread>
#include "lock/ILock.h"
#include "lock/std_mutex_lock.h"
#include "thread/IThread.h"
#include "thread/std_thread.h"

using namespace CCLock;
using namespace CCThread;

namespace {
struct CounterCtx {
    ILock* lock;
    long counter = 0;
};
void* incFp(void* p) {
    CounterCtx* c = static_cast<CounterCtx*>(static_cast<IThread*>(p)->getUsrData());
    for (int i = 0; i < 100000; i++) {
        LockGuard g(*c->lock);
        ++c->counter;
    }
    return nullptr;
}

struct WaitCtx {
    ILock* lock;
    ICondition* cond;
    bool ready = false;
    std::atomic<int> woke{0};
};
void* waitFp(void* p) {
    WaitCtx* c = static_cast<WaitCtx*>(static_cast<IThread*>(p)->getUsrData());
    LockGuard g(*c->lock);
    while (!c->ready) c->cond->wait(*c->lock);
    c->woke++;
    return nullptr;
}
}

TEST(std_mutex_lock_mutual_exclusion) {
    std::unique_ptr<ILock> lock(LockFactory::createLock(STD_MUTEX_LOCK));
    CounterCtx c;
    c.lock = lock.get();
    StdThread* ts[4];
    for (auto& t : ts) { t = new StdThread(incFp, &c); t->start(); }
    for (auto& t : ts) { t->join(); delete t; }
    CHECK(c.counter == 400000);
}

TEST(condition_wakes_waiter_on_notify) {
    std::unique_ptr<ILock> lock(LockFactory::createLock(STD_MUTEX_LOCK));
    std::unique_ptr<ICondition> cond(LockFactory::createCondition());
    WaitCtx c;
    c.lock = lock.get();
    c.cond = cond.get();
    StdThread t(waitFp, &c);
    t.start();
    {
        LockGuard g(*lock);
        c.ready = true;
    }
    cond->notifyOne();
    CHECK(waitUntil([&] { return c.woke.load() == 1; }, 1000));
    t.join();
}

TEST(condition_notify_all_wakes_every_waiter) {
    std::unique_ptr<ILock> lock(LockFactory::createLock(STD_MUTEX_LOCK));
    std::unique_ptr<ICondition> cond(LockFactory::createCondition());
    WaitCtx c;
    c.lock = lock.get();
    c.cond = cond.get();
    StdThread t1(waitFp, &c), t2(waitFp, &c), t3(waitFp, &c);
    t1.start(); t2.start(); t3.start();
    {
        LockGuard g(*lock);
        c.ready = true;
    }
    cond->notifyAll();
    CHECK(waitUntil([&] { return c.woke.load() == 3; }, 1000));
    t1.join(); t2.join(); t3.join();
}

TEST(condition_wait_until_times_out) {
    std::unique_ptr<ILock> lock(LockFactory::createLock(STD_MUTEX_LOCK));
    std::unique_ptr<ICondition> cond(LockFactory::createCondition());
    auto start = std::chrono::steady_clock::now();
    auto deadline = start + std::chrono::milliseconds(50);
    {
        LockGuard g(*lock);
        while (cond->waitUntil(*lock, deadline)) {}
    }
    auto elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(
        std::chrono::steady_clock::now() - start).count();
    CHECK(elapsed >= 50);
    CHECK(elapsed < 1000);
}

TEST(condition_wait_until_wakes_on_notify) {
    std::unique_ptr<ILock> lock(LockFactory::createLock(STD_MUTEX_LOCK));
    std::unique_ptr<ICondition> cond(LockFactory::createCondition());
    bool flag = false;
    auto start = std::chrono::steady_clock::now();
    std::thread notifier([&] {
        std::this_thread::sleep_for(std::chrono::milliseconds(20));
        {
            LockGuard g(*lock);
            flag = true;
        }
        cond->notifyOne();
    });
    {
        LockGuard g(*lock);
        auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(5000);
        while (!flag && cond->waitUntil(*lock, deadline)) {}
        CHECK(flag);
    }
    notifier.join();
    auto elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(
        std::chrono::steady_clock::now() - start).count();
    CHECK(elapsed < 1000);
}

TEST(condition_wait_until_past_deadline_returns_false) {
    std::unique_ptr<ILock> lock(LockFactory::createLock(STD_MUTEX_LOCK));
    std::unique_ptr<ICondition> cond(LockFactory::createCondition());
    auto start = std::chrono::steady_clock::now();
    bool timedOut;
    {
        LockGuard g(*lock);
        timedOut = !cond->waitUntil(*lock, std::chrono::steady_clock::now() - std::chrono::milliseconds(1));
    }
    auto elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(
        std::chrono::steady_clock::now() - start).count();
    CHECK(timedOut);
    CHECK(elapsed < 100);
}

TEST(factory_creates_std_mutex_and_condition) {
    std::unique_ptr<ILock> lock(LockFactory::createLock(STD_MUTEX_LOCK));
    std::unique_ptr<ICondition> cond(LockFactory::createCondition());
    CHECK(dynamic_cast<StdMutexLock*>(lock.get()) != nullptr);
    CHECK(cond != nullptr);
}
