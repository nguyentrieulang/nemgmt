#include "testlib.h"
#include "test_helpers.h"

#include <atomic>
#include <functional>
#include <memory>
#include <set>
#include <stdexcept>
#include <thread>
#include <vector>

using CCCommand::CommandRef;
using CCWorker::WorkerManagement;

namespace {

std::shared_ptr<Probe> makeProbe() { return std::make_shared<Probe>(); }

// Constructor always throws: exercises the factory-failure path.
std::atomic<int> gThrowingCtorCalls{0};
class ThrowingCtorCmd : public CCCommand::ICommand {
public:
    ThrowingCtorCmd() {
        gThrowingCtorCalls++;
        throw std::runtime_error("ctor failed");
    }
    int onStart(CCWorker::Context&, const CCMessage::IMessage*) override { return CMD_CONTINUE; }
    int onMessage(CCWorker::Context&, const CCMessage::IMessage&) override {
        return CMD_CONTINUE;
    }
    int onTimeout(CCWorker::Context&, uint64_t) override { return CMD_CONTINUE; }
};

// Stores the int it was built with: proves create() copies arguments at create() time.
std::atomic<int> gStoredValue{-1};
class StoreIntCmd : public CCCommand::ICommand {
public:
    explicit StoreIntCmd(int v) { gStoredValue = v; }
    int onStart(CCWorker::Context&, const CCMessage::IMessage*) override { return CMD_CONTINUE; }
    int onMessage(CCWorker::Context&, const CCMessage::IMessage&) override {
        return CMD_CONTINUE;
    }
    int onTimeout(CCWorker::Context&, uint64_t) override { return CMD_CONTINUE; }
};

bool allNot(const std::vector<std::thread::id>& v, std::thread::id t) {
    for (auto& x : v) if (x == t) return false;
    return true;
}

} // namespace

TEST(create_returns_valid_unique_ids) {
    WorkerSession s(4);
    TestMsg::destroyed = 0;
    auto probe = makeProbe();
    std::vector<std::vector<CommandRef>> refs(4);
    std::vector<std::thread> threads;
    for (int t = 0; t < 4; ++t) {
        threads.emplace_back([&, t] {
            for (int i = 0; i < 250; ++i)
                refs[t].push_back(WorkerManagement::create<ProbeCmd>(nullptr, probe, CMD_STOP, CMD_STOP));
        });
    }
    for (auto& th : threads) th.join();
    std::set<CCCommand::CmdId> ids;
    bool allValid = true;
    for (auto& v : refs)
        for (auto& r : v) {
            if (!r.valid() || r.worker >= 4) allValid = false;
            ids.insert(r.id);
        }
    CHECK(allValid);
    CHECK(ids.size() == 1000);
    CHECK(ids.count(0) == 0);
    CHECK(waitUntil([&] { return probe->destroyed == 1000; }));
}

TEST(onStart_receives_initial_message) {
    WorkerSession s(2);
    TestMsg::destroyed = 0;
    auto probe = makeProbe();
    CommandRef ref = WorkerManagement::create<ProbeCmd>(std::make_unique<TestMsg>(7), probe,
                                                        CMD_CONTINUE, CMD_CONTINUE);
    REQUIRE(ref.valid());
    REQUIRE(waitUntil([&] { return probe->started == 1; }));
    CHECK(probe->initialPayload == 7);
    CHECK(waitUntil([&] { return TestMsg::destroyed == 1; }));
    {
        std::lock_guard<std::mutex> g(probe->mtx);
        REQUIRE(probe->selfRefs.size() == 1);
        CHECK(probe->selfRefs[0].id == ref.id);
        CHECK(probe->selfRefs[0].worker == ref.worker);
    }
    CHECK(probe->destroyed == 0);
}

TEST(stop_from_onStart_destroys_on_worker_thread) {
    WorkerSession s(2);
    auto probe = makeProbe();
    CommandRef ref = WorkerManagement::create<ProbeCmd>(nullptr, probe, CMD_STOP, CMD_STOP);
    REQUIRE(ref.valid());
    REQUIRE(waitUntil([&] { return probe->destroyed == 1; }));
    std::lock_guard<std::mutex> g(probe->mtx);
    REQUIRE(probe->startTids.size() == 1);
    REQUIRE(probe->destructorTids.size() == 1);
    CHECK(probe->destructorTids[0] == probe->startTids[0]);
    CHECK(probe->startTids[0] != std::this_thread::get_id());
}

TEST(continue_keeps_command_and_receives_messages) {
    WorkerSession s(2);
    TestMsg::destroyed = 0;
    auto probe = makeProbe();
    CommandRef ref = WorkerManagement::create<ProbeCmd>(nullptr, probe, CMD_CONTINUE, CMD_CONTINUE);
    REQUIRE(ref.valid());
    for (int i = 1; i <= 3; ++i)
        CHECK(WorkerManagement::sendMessage(ref, std::make_unique<TestMsg>(i)));
    CHECK(waitUntil([&] { return probe->messages == 3; }));
    CHECK(waitUntil([&] { return TestMsg::destroyed == 3; }));
    CHECK(probe->destroyed == 0);
    {
        std::lock_guard<std::mutex> g(probe->mtx);
        CHECK((probe->messagePayloads == std::vector<int>{1, 2, 3}));
        CHECK(allNot(probe->callbackTids, std::this_thread::get_id()));
    }
    WorkerManagement::Shutdown();
    CHECK(probe->destroyed == 1);
}

TEST(message_to_stopped_command_is_dropped_and_freed) {
    WorkerSession s(2);
    TestMsg::destroyed = 0;
    auto probe = makeProbe();
    CommandRef ref = WorkerManagement::create<ProbeCmd>(nullptr, probe, CMD_CONTINUE, CMD_STOP);
    REQUIRE(ref.valid());
    WorkerManagement::sendMessage(ref, std::make_unique<TestMsg>(1));
    WorkerManagement::sendMessage(ref, std::make_unique<TestMsg>(2));
    CHECK(waitUntil([&] { return TestMsg::destroyed == 2; }));
    CHECK(waitUntil([&] { return probe->destroyed == 1; }));
    CHECK(probe->messages == 1);
}

TEST(message_to_unknown_id_is_dropped_and_freed) {
    WorkerSession s(2);
    TestMsg::destroyed = 0;
    CommandRef ref;
    ref.worker = 0;
    ref.id = 999999;
    WorkerManagement::sendMessage(ref, std::make_unique<TestMsg>(1));   // true or false are both fine
    CHECK(waitUntil([&] { return TestMsg::destroyed == 1; }));
    ref.worker = 999;                                                    // out-of-range worker
    CHECK(!WorkerManagement::sendMessage(ref, std::make_unique<TestMsg>(2)));
    CHECK(TestMsg::destroyed == 2);
}

TEST(create_picks_least_loaded_worker) {
    WorkerSession s(2);
    auto pa = makeProbe();
    auto pb = makeProbe();
    CommandRef a = WorkerManagement::create<ProbeCmd>(nullptr, pa, CMD_CONTINUE, CMD_CONTINUE);
    CommandRef b = WorkerManagement::create<ProbeCmd>(nullptr, pb, CMD_CONTINUE, CMD_CONTINUE);
    REQUIRE(a.valid());
    REQUIRE(b.valid());
    CHECK(a.worker != b.worker);
    CHECK(a.worker == 0);   // ties go to the lowest index
}

TEST(load_released_after_stop_and_factory_throw) {
    WorkerSession s(2);
    TestMsg::destroyed = 0;
    CommandRef unknown;
    unknown.worker = 0;
    unknown.id = 999999;
    // Events on one worker run in order: once a marker message posted after the Start has been
    // freed, the Start (and its load bookkeeping) is finished.
    auto drainWorker0 = [&](int expectedFreed) {
        WorkerManagement::sendMessage(unknown, std::make_unique<TestMsg>(0));
        return waitUntil([&] { return TestMsg::destroyed == expectedFreed; });
    };
    auto p = makeProbe();
    CommandRef x = WorkerManagement::create<ProbeCmd>(nullptr, p, CMD_STOP, CMD_STOP);
    REQUIRE(x.valid());
    CHECK(x.worker == 0);
    REQUIRE(drainWorker0(1));
    CHECK(p->destroyed == 1);
    gThrowingCtorCalls = 0;
    CommandRef t = WorkerManagement::create<ThrowingCtorCmd>(nullptr);
    REQUIRE(t.valid());
    CHECK(t.worker == 0);       // worker 0 is idle again after the STOP
    REQUIRE(drainWorker0(2));
    CHECK(gThrowingCtorCalls == 1);
    auto pa = makeProbe();
    CommandRef y = WorkerManagement::create<ProbeCmd>(nullptr, pa, CMD_CONTINUE, CMD_CONTINUE);
    CHECK(y.worker == 0);       // worker 0 is idle again after the factory threw
}

TEST(shutdown_destroys_live_commands) {
    WorkerSession s(3);
    auto probe = makeProbe();
    for (int i = 0; i < 5; ++i)
        CHECK(WorkerManagement::create<ProbeCmd>(nullptr, probe, CMD_CONTINUE, CMD_CONTINUE).valid());
    REQUIRE(waitUntil([&] { return probe->started == 5; }));
    CHECK(probe->destroyed == 0);
    WorkerManagement::Shutdown();
    CHECK(probe->destroyed == 5);
    std::lock_guard<std::mutex> g(probe->mtx);
    CHECK(probe->destructorTids.size() == 5);
    CHECK(allNot(probe->destructorTids, std::this_thread::get_id()));
    std::set<std::thread::id> startSet(probe->startTids.begin(), probe->startTids.end());
    for (auto& t : probe->destructorTids) CHECK(startSet.count(t) == 1);
}

TEST(api_before_init_and_after_shutdown_is_safe) {
    WorkerManagement::Shutdown();
    WorkerManagement::Shutdown();   // idempotent
    TestMsg::destroyed = 0;
    auto probe = makeProbe();
    CommandRef ref = WorkerManagement::create<ProbeCmd>(std::make_unique<TestMsg>(1), probe,
                                                        CMD_CONTINUE, CMD_CONTINUE);
    CHECK(!ref.valid());
    CHECK(TestMsg::destroyed == 1);
    CommandRef some;
    some.id = 1;
    CHECK(!WorkerManagement::sendMessage(some, std::make_unique<TestMsg>(2)));
    CHECK(TestMsg::destroyed == 2);

    WorkerManagement::Init(1);
    WorkerManagement::Init(3);      // already initialised: no-op
    CommandRef live = WorkerManagement::create<ProbeCmd>(nullptr, probe, CMD_CONTINUE, CMD_CONTINUE);
    CHECK(live.valid());
    CHECK(live.worker == 0);
    CommandRef second = WorkerManagement::create<ProbeCmd>(nullptr, probe, CMD_CONTINUE, CMD_CONTINUE);
    CHECK(second.worker == 0);      // only one worker exists
    WorkerManagement::Shutdown();
    CHECK(probe->destroyed == probe->started);

    CHECK(!WorkerManagement::create<ProbeCmd>(nullptr, probe, CMD_CONTINUE, CMD_CONTINUE).valid());
    CHECK(!WorkerManagement::sendMessage(live, std::make_unique<TestMsg>(3)));
    CHECK(TestMsg::destroyed == 3);

    // Re-init works after Shutdown.
    WorkerSession s(1);
    auto p2 = makeProbe();
    CHECK(WorkerManagement::create<ProbeCmd>(nullptr, p2, CMD_CONTINUE, CMD_CONTINUE).valid());
    CHECK(waitUntil([&] { return p2->started == 1; }));
}

TEST(throwing_callback_destroys_command_worker_survives) {
    WorkerSession s(1);
    auto bad = makeProbe();
    bad->startHook = [](CCWorker::Context&, const CCMessage::IMessage*) -> int {
        throw std::runtime_error("boom");
    };
    CHECK(WorkerManagement::create<ProbeCmd>(nullptr, bad, CMD_CONTINUE, CMD_CONTINUE).valid());
    CHECK(waitUntil([&] { return bad->destroyed == 1; }));

    auto worse = makeProbe();   // non-std exception
    worse->startHook = [](CCWorker::Context&, const CCMessage::IMessage*) -> int { throw 42; };
    CHECK(WorkerManagement::create<ProbeCmd>(nullptr, worse, CMD_CONTINUE, CMD_CONTINUE).valid());
    CHECK(waitUntil([&] { return worse->destroyed == 1; }));

    gThrowingCtorCalls = 0;
    CHECK(WorkerManagement::create<ThrowingCtorCmd>(nullptr).valid());
    CHECK(waitUntil([&] { return gThrowingCtorCalls == 1; }));

    auto good = makeProbe();
    CommandRef ref = WorkerManagement::create<ProbeCmd>(nullptr, good, CMD_CONTINUE, CMD_CONTINUE);
    CHECK(ref.valid());
    CHECK(waitUntil([&] { return good->started == 1; }));
    CHECK(WorkerManagement::sendMessage(ref, std::make_unique<TestMsg>(5)));
    CHECK(waitUntil([&] { return good->messages == 1; }));
    CHECK(good->destroyed == 0);
}

TEST(unknown_return_value_means_continue) {
    WorkerSession s(1);
    auto probe = makeProbe();
    CommandRef ref = WorkerManagement::create<ProbeCmd>(nullptr, probe, 42, 42);
    REQUIRE(ref.valid());
    REQUIRE(waitUntil([&] { return probe->started == 1; }));
    CHECK(WorkerManagement::sendMessage(ref, std::make_unique<TestMsg>(1)));
    CHECK(waitUntil([&] { return probe->messages == 1; }));
    CHECK(probe->destroyed == 0);
}

TEST(create_from_inside_callback_no_deadlock) {
    auto outer = makeProbe();
    auto inner = makeProbe();
    std::atomic<bool> innerValid{false};
    outer->startHook = [&](CCWorker::Context&, const CCMessage::IMessage*) -> int {
        CommandRef r = WorkerManagement::create<ProbeCmd>(nullptr, inner, CMD_CONTINUE, CMD_CONTINUE);
        innerValid = r.valid();
        return CMD_CONTINUE;
    };
    WorkerSession s(1);   // declared after the captured locals: shuts down before they go away
    CHECK(WorkerManagement::create<ProbeCmd>(nullptr, outer, CMD_CONTINUE, CMD_CONTINUE).valid());
    CHECK(waitUntil([&] { return outer->started == 1 && inner->started == 1; }, 2000));
    CHECK(innerValid);
}

TEST(create_copies_reference_wrapper_args) {
    // One worker, blocked in a gate command: the StoreIntCmd constructor can only run after
    // `value` has been changed. A copy taken at create() time must still see 5.
    auto gate = makeProbe();
    std::atomic<bool> release{false};
    gate->startHook = [&](CCWorker::Context&, const CCMessage::IMessage*) -> int {
        waitUntil([&] { return release.load(); }, 2000);
        return CMD_STOP;
    };
    int value = 5;
    gStoredValue = -1;
    WorkerSession s(1);
    REQUIRE(WorkerManagement::create<ProbeCmd>(nullptr, gate, CMD_STOP, CMD_STOP).valid());
    REQUIRE(waitUntil([&] { return gate->started == 1; }));
    CommandRef ref = WorkerManagement::create<StoreIntCmd>(nullptr, std::ref(value));
    value = 99;
    release = true;
    REQUIRE(ref.valid());
    REQUIRE(waitUntil([&] { return gStoredValue != -1; }));
    CHECK(gStoredValue == 5);
}

TEST(shutdown_from_callback_is_rejected) {
    auto probe = makeProbe();
    auto later = makeProbe();
    std::atomic<bool> returned{false};
    probe->startHook = [&](CCWorker::Context&, const CCMessage::IMessage*) -> int {
        WorkerManagement::Shutdown();   // not allowed on a worker thread: logged and ignored
        returned = true;
        return CMD_CONTINUE;
    };
    WorkerSession s(2);
    CommandRef ref = WorkerManagement::create<ProbeCmd>(nullptr, probe, CMD_CONTINUE, CMD_CONTINUE);
    REQUIRE(ref.valid());
    REQUIRE(waitUntil([&] { return returned.load(); }));
    // Workers keep running: the command still gets messages and new commands still start.
    CHECK(WorkerManagement::sendMessage(ref, std::make_unique<TestMsg>(1)));
    CHECK(waitUntil([&] { return probe->messages == 1; }));
    CHECK(WorkerManagement::create<ProbeCmd>(nullptr, later, CMD_CONTINUE, CMD_CONTINUE).valid());
    CHECK(waitUntil([&] { return later->started == 1; }));
    CHECK(probe->destroyed == 0);
}
