#include "testlib.h"
#include <atomic>
#include <chrono>
#include <thread>
#include "thread/IThread.h"
#include "thread/std_thread.h"

using namespace CCThread;

namespace {
struct Ctx {
    std::atomic<int> runs{0};
    std::atomic<bool> done{false};
    void* seenUserData = nullptr;
};

void* basicFp(void* p) {
    IThread* t = static_cast<IThread*>(p);
    Ctx* c = static_cast<Ctx*>(t->getUsrData());
    c->seenUserData = c;
    c->runs++;
    c->done = true;
    return nullptr;
}
void* sleepFp(void* p) {
    Ctx* c = static_cast<Ctx*>(static_cast<IThread*>(p)->getUsrData());
    std::this_thread::sleep_for(std::chrono::milliseconds(50));
    c->done = true;
    return nullptr;
}
void* loopFp(void* p) {
    IThread* t = static_cast<IThread*>(p);
    Ctx* c = static_cast<Ctx*>(t->getUsrData());
    while (t->getStatus() == THREAD_RUNNING) std::this_thread::sleep_for(std::chrono::milliseconds(1));
    c->done = true;
    return nullptr;
}
void* selfDeleteFp(void* p) {
    IThread* t = static_cast<IThread*>(p);
    Ctx* c = static_cast<Ctx*>(t->getUsrData());
    delete t;
    c->done = true;
    return nullptr;
}
}

TEST(std_thread_runs_fp_with_ithread_and_userdata) {
    Ctx c;
    IThread* t = ThreadFactory::createThread(STD_THREAD, basicFp, &c, nullptr, 0);
    REQUIRE(t != nullptr);
    t->start();
    t->join();
    CHECK(c.runs == 1);
    CHECK(c.seenUserData == &c);
    delete t;
    CHECK(c.runs == 1);
}

TEST(std_thread_join_waits_for_completion) {
    Ctx c;
    StdThread t(sleepFp, &c);
    t.start();
    t.join();
    CHECK(c.done.load());
}

TEST(std_thread_join_twice_is_noop) {
    Ctx c;
    StdThread t(basicFp, &c);
    t.start();
    t.join();
    t.join();
    CHECK(c.runs == 1);
}

TEST(std_thread_stop_is_cooperative) {
    Ctx c;
    StdThread t(loopFp, &c);
    t.start();
    t.stop();
    t.join();
    CHECK(c.done.load());
    CHECK(t.getStatus() == THREAD_STOP);
}

TEST(std_thread_destructor_joins) {
    Ctx c;
    IThread* t = new StdThread(loopFp, &c);
    t->start();
    delete t;
    CHECK(c.done.load());
}

TEST(std_thread_delete_from_own_thread_detaches) {
    Ctx c;
    IThread* t = new StdThread(selfDeleteFp, &c);
    t->start();
    CHECK(waitUntil([&] { return c.done.load(); }, 1000));
}

TEST(factory_creates_std_thread) {
    Ctx c;
    IThread* t = ThreadFactory::createThread(STD_THREAD, basicFp, &c, nullptr, 0);
    CHECK(t != nullptr);
    CHECK(dynamic_cast<StdThread*>(t) != nullptr);
    delete t;
}
