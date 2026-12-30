#include "testlib.h"
#include "test_helpers.h"

#include <atomic>
#include <chrono>
#include <stdexcept>
#include <thread>
#include <vector>

#include "worker/TidTable.h"

// Reply routing on the worker. The same-turn test does not follow the LLD script
// literally: sleeping out the timeout inside onStart queues the reply for the
// NEXT turn, and this turn's dispatchTimers fires onReplyTimeout first.
// The test below matches section 6 instead. The batch of the following turn is
// [blocker, reply]. The blocker sleeps past the deadline, and the reply — still
// in that batch — is dispatched before dispatchTimers.

namespace {
std::vector<char> copyOrder(Probe& probe) {
    std::lock_guard<std::mutex> g(probe.mtx);
    return probe.order;
}
}

TEST(send_request_off_thread_returns_zero) {
    auto probe = std::make_shared<Probe>();
    auto got = std::make_shared<std::atomic<uint64_t>>(1);
    auto reply = std::make_shared<std::atomic<int>>(1);
    probe->startHook = [got, reply](CCWorker::Context& ctx, const CCMessage::IMessage*) {
        std::thread th([&] {
            *got = ctx.sendRequest(std::make_unique<TestIpMsg>(0x1002), testPeer(), 1000);
            *reply = ctx.reply(std::make_unique<TestIpMsg>(0x2002)) ? 1 : 0;
        });
        th.join();
        return CMD_STOP;
    };
    auto sender = std::make_shared<FakeSender>();
    size_t before = CCWorker::TidTable::size();
    SenderScope scope(sender);
    WorkerSession session(1);
    CCWorker::WorkerManagement::createFromRequest<ProbeCmd>(
        std::make_unique<TestIpMsg>(0x1002, 7), testPeer(1, 1), probe, CMD_CONTINUE, CMD_CONTINUE);
    REQUIRE(waitUntil([&] { return probe->destroyed.load() == 1; }, 2000));
    CHECK(got->load() == 0);
    CHECK(reply->load() == 0);
    CHECK(sender->copy().empty());
    CHECK(CCWorker::TidTable::size() == before);
}

TEST(send_request_rejects_non_request) {
    auto probe = std::make_shared<Probe>();
    auto got = std::make_shared<std::atomic<uint64_t>>(1);
    auto reply = std::make_shared<std::atomic<int>>(1);
    probe->startHook = [got, reply](CCWorker::Context& ctx, const CCMessage::IMessage*) {
        *got = ctx.sendRequest(std::make_unique<TestIpMsg>(0x2002), testPeer(), 1000);
        *reply = ctx.reply(std::make_unique<TestIpMsg>(0x1002)) ? 1 : 0;
        return CMD_STOP;
    };
    auto sender = std::make_shared<FakeSender>();
    SenderScope scope(sender);
    WorkerSession session(1);
    CCWorker::WorkerManagement::createFromRequest<ProbeCmd>(
        std::make_unique<TestIpMsg>(0x1002, 7), testPeer(1, 1), probe, CMD_CONTINUE, CMD_CONTINUE);
    REQUIRE(waitUntil([&] { return probe->destroyed.load() == 1; }, 2000));
    CHECK(got->load() == 0);
    CHECK(reply->load() == 0);
    CHECK(sender->copy().empty());
}

TEST(send_request_without_sender_returns_zero) {
    CCWorker::WorkerManagement::SetSender(nullptr);
    auto probe = std::make_shared<Probe>();
    auto got = std::make_shared<std::atomic<uint64_t>>(1);
    auto reply = std::make_shared<std::atomic<int>>(1);
    probe->startHook = [got, reply](CCWorker::Context& ctx, const CCMessage::IMessage*) {
        *got = ctx.sendRequest(std::make_unique<TestIpMsg>(0x1002), testPeer(), 1000);
        *reply = ctx.reply(std::make_unique<TestIpMsg>(0x2002)) ? 1 : 0;
        return CMD_STOP;
    };
    size_t before = CCWorker::TidTable::size();
    WorkerSession session(1);
    CCWorker::WorkerManagement::createFromRequest<ProbeCmd>(
        std::make_unique<TestIpMsg>(0x1002, 7), testPeer(1, 1), probe, CMD_CONTINUE, CMD_CONTINUE);
    REQUIRE(waitUntil([&] { return probe->destroyed.load() == 1; }, 2000));
    CHECK(got->load() == 0);
    CHECK(reply->load() == 0);
    CHECK(CCWorker::TidTable::size() == before);
}

TEST(send_failure_erases_tid_immediately) {
    auto probe = std::make_shared<Probe>();
    auto got = std::make_shared<std::atomic<uint64_t>>(1);
    probe->startHook = [got](CCWorker::Context& ctx, const CCMessage::IMessage*) {
        *got = ctx.sendRequest(std::make_unique<TestIpMsg>(0x1002), testPeer(), 1000);
        return CMD_STOP;
    };
    auto sender = std::make_shared<FakeSender>();
    sender->fail = 1;
    size_t before = CCWorker::TidTable::size();
    SenderScope scope(sender);
    WorkerSession session(1);
    CCWorker::WorkerManagement::create<ProbeCmd>(nullptr, probe, CMD_CONTINUE, CMD_CONTINUE);
    REQUIRE(waitUntil([&] { return probe->destroyed.load() == 1; }, 2000));
    CHECK(got->load() == 0);
    CHECK(CCWorker::TidTable::size() == before);
    CHECK(sender->copy().empty());
}

TEST(no_reply_calls_onReplyTimeout_once) {
    auto probe = std::make_shared<Probe>();
    std::atomic<uint64_t> tid{0};
    probe->startHook = [&](CCWorker::Context& ctx, const CCMessage::IMessage*) {
        tid = ctx.sendRequest(std::make_unique<TestIpMsg>(0x1002), testPeer(), 40);
        return CMD_CONTINUE;
    };
    auto sender = std::make_shared<FakeSender>();
    SenderScope scope(sender);
    WorkerSession session(1);
    CCWorker::WorkerManagement::create<ProbeCmd>(nullptr, probe, CMD_CONTINUE, CMD_CONTINUE);
    REQUIRE(waitUntil([&] { return probe->replyTimeouts.load() == 1; }, 2000));
    std::this_thread::sleep_for(std::chrono::milliseconds(80));
    CHECK(probe->replyTimeouts.load() == 1);
    CHECK(probe->messages.load() == 0);
    std::lock_guard<std::mutex> g(probe->mtx);
    REQUIRE(probe->replyTimeoutTids.size() == 1);
    CHECK(probe->replyTimeoutTids[0] == tid.load());
    CHECK(tid.load() != 0);
}

TEST(default_onReplyTimeout_stops_command) {
    struct Bare : CCCommand::ICommand {
        explicit Bare(std::shared_ptr<std::atomic<int>> destroyed) : mDestroyed(std::move(destroyed)) {}
        ~Bare() override { mDestroyed->fetch_add(1); }
        int onStart(CCWorker::Context& ctx, const CCMessage::IMessage*) override {
            ctx.sendRequest(std::make_unique<TestIpMsg>(0x1002), testPeer(), 30);
            return CMD_CONTINUE;
        }
        int onMessage(CCWorker::Context&, const CCMessage::IMessage&) override {
            return CMD_CONTINUE;
        }
        int onTimeout(CCWorker::Context&, uint64_t) override { return CMD_CONTINUE; }
        std::shared_ptr<std::atomic<int>> mDestroyed;
    };
    auto destroyed = std::make_shared<std::atomic<int>>(0);
    auto sender = std::make_shared<FakeSender>();
    SenderScope scope(sender);
    WorkerSession session(1);
    CCWorker::WorkerManagement::create<Bare>(nullptr, destroyed);
    REQUIRE(waitUntil([&] { return destroyed->load() == 1; }, 2000));
}

TEST(duplicate_reply_is_dropped) {
    auto probe = std::make_shared<Probe>();
    std::atomic<uint64_t> tid{0};
    probe->startHook = [&](CCWorker::Context& ctx, const CCMessage::IMessage*) {
        tid = ctx.sendRequest(std::make_unique<TestIpMsg>(0x1002), testPeer(), 5000);
        return CMD_CONTINUE;
    };
    probe->msgHook = [](CCWorker::Context&, const CCMessage::IMessage&) {
        return CMD_CONTINUE;
    };
    auto sender = std::make_shared<FakeSender>();
    SenderScope scope(sender);
    WorkerSession session(1);
    auto ref = CCWorker::WorkerManagement::create<ProbeCmd>(nullptr, probe, CMD_CONTINUE, CMD_CONTINUE);
    REQUIRE(waitUntil([&] { return tid.load() != 0; }, 2000));
    auto owner = CCWorker::TidTable::find(tid.load());
    REQUIRE(owner.has_value());
    REQUIRE(CCWorker::WorkerManagement::deliverReply(
        *owner, tid.load(), std::make_unique<TestIpMsg>(0x2002, tid.load())));
    REQUIRE(waitUntil([&] { return probe->messages.load() == 1; }, 2000));
    CCWorker::WorkerManagement::deliverReply(
        ref, tid.load(), std::make_unique<TestIpMsg>(0x2002, tid.load()));
    std::this_thread::sleep_for(std::chrono::milliseconds(50));
    CHECK(probe->messages.load() == 1);
    CHECK(probe->replyTimeouts.load() == 0);
}

TEST(late_reply_after_timeout_is_dropped) {
    auto probe = std::make_shared<Probe>();
    std::atomic<uint64_t> tid{0};
    probe->startHook = [&](CCWorker::Context& ctx, const CCMessage::IMessage*) {
        tid = ctx.sendRequest(std::make_unique<TestIpMsg>(0x1002), testPeer(), 30);
        return CMD_CONTINUE;
    };
    auto sender = std::make_shared<FakeSender>();
    SenderScope scope(sender);
    WorkerSession session(1);
    auto ref = CCWorker::WorkerManagement::create<ProbeCmd>(nullptr, probe, CMD_CONTINUE, CMD_CONTINUE);
    REQUIRE(waitUntil([&] { return probe->replyTimeouts.load() == 1; }, 2000));
    int before = TestIpMsg::destroyed.load();
    REQUIRE(CCWorker::WorkerManagement::deliverReply(
        ref, tid.load(), std::make_unique<TestIpMsg>(0x2002, tid.load())));
    REQUIRE(waitUntil([&] { return TestIpMsg::destroyed.load() > before; }, 2000));
    CHECK(probe->messages.load() == 0);
    CHECK(!CCWorker::TidTable::find(tid.load()).has_value());
}

TEST(reply_wins_over_expired_timeout_same_turn) {
    auto probe = std::make_shared<Probe>();
    std::atomic<int> phase{0};
    std::atomic<uint64_t> tid{0};
    std::atomic<int> seen{0};
    probe->startHook = [&](CCWorker::Context& ctx, const CCMessage::IMessage*) {
        tid = ctx.sendRequest(std::make_unique<TestIpMsg>(0x1002), testPeer(), 100);
        phase = 1;
        while (phase.load() == 1)
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        return CMD_CONTINUE;
    };
    probe->msgHook = [&](CCWorker::Context&, const CCMessage::IMessage&) {
        if (seen.fetch_add(1) == 0)
            std::this_thread::sleep_for(std::chrono::milliseconds(250));
        return CMD_CONTINUE;
    };
    auto sender = std::make_shared<FakeSender>();
    SenderScope scope(sender);
    WorkerSession session(1);
    auto ref = CCWorker::WorkerManagement::create<ProbeCmd>(nullptr, probe, CMD_CONTINUE, CMD_CONTINUE);
    REQUIRE(waitUntil([&] { return phase.load() == 1 && tid.load() != 0; }, 2000));
    CCWorker::WorkerManagement::sendMessage(ref, std::make_unique<TestIpMsg>(1));
    auto owner = CCWorker::TidTable::find(tid.load());
    REQUIRE(owner.has_value());
    REQUIRE(CCWorker::WorkerManagement::deliverReply(
        *owner, tid.load(), std::make_unique<TestIpMsg>(0x2002, tid.load())));
    phase = 2;
    REQUIRE(waitUntil([&] { return probe->messages.load() >= 2; }, 2000));
    std::this_thread::sleep_for(std::chrono::milliseconds(50));
    CHECK(probe->replyTimeouts.load() == 0);
    std::vector<char> order = copyOrder(*probe);
    REQUIRE(order.size() == 3);
    CHECK(order[0] == 'S');
    CHECK(order[1] == 'M');
    CHECK(order[2] == 'M');
    std::lock_guard<std::mutex> g(probe->mtx);
    REQUIRE(probe->messageTids.size() == 2);
    CHECK(probe->messageTids[1] == tid.load());
}

TEST(post_rejects_reply_and_null_deliver) {
    auto probe = std::make_shared<Probe>();
    auto sender = std::make_shared<FakeSender>();
    SenderScope scope(sender);
    WorkerSession session(1);
    auto ref = CCWorker::WorkerManagement::create<ProbeCmd>(nullptr, probe, CMD_CONTINUE, CMD_CONTINUE);
    REQUIRE(waitUntil([&] { return probe->started.load() == 1; }, 2000));
    CCWorker::Event ev;
    ev.type = CCWorker::EventType::Reply;
    ev.tid = 1;
    ev.msg = std::make_unique<TestIpMsg>(0x2002, 1);
    CHECK(CCWorker::WorkerManagement::post(ref, std::move(ev)) == false);
    CHECK(CCWorker::WorkerManagement::deliverReply(ref, 1, nullptr) == false);
}

TEST(shutdown_erases_pending_tids) {
    auto probe = std::make_shared<Probe>();
    probe->startHook = [](CCWorker::Context& ctx, const CCMessage::IMessage*) {
        ctx.sendRequest(std::make_unique<TestIpMsg>(0x1002), testPeer(), 3600000);
        return CMD_CONTINUE;
    };
    auto sender = std::make_shared<FakeSender>();
    size_t before = CCWorker::TidTable::size();
    SenderScope scope(sender);
    WorkerSession session(2);
    for (int i = 0; i < 3; i++)
        CCWorker::WorkerManagement::create<ProbeCmd>(nullptr, probe, CMD_CONTINUE, CMD_CONTINUE);
    REQUIRE(waitUntil([&] { return CCWorker::TidTable::size() == before + 3; }, 2000));
    CCWorker::WorkerManagement::Shutdown();
    CHECK(CCWorker::TidTable::size() == before);
}

TEST(reply_with_wrong_random_part_dropped) {
    auto probe = std::make_shared<Probe>();
    std::atomic<uint64_t> tid{0};
    probe->startHook = [&](CCWorker::Context& ctx, const CCMessage::IMessage*) {
        tid = ctx.sendRequest(std::make_unique<TestIpMsg>(0x1002), testPeer(), 5000);
        return CMD_CONTINUE;
    };
    probe->msgHook = [](CCWorker::Context&, const CCMessage::IMessage&) {
        return CMD_CONTINUE;
    };
    auto sender = std::make_shared<FakeSender>();
    SenderScope scope(sender);
    WorkerSession session(1);
    auto ref = CCWorker::WorkerManagement::create<ProbeCmd>(nullptr, probe, CMD_CONTINUE, CMD_CONTINUE);
    REQUIRE(waitUntil([&] { return tid.load() != 0; }, 2000));
    uint64_t wrong = tid.load() ^ 1ull;
    CHECK(!CCWorker::TidTable::find(wrong).has_value());
    CCWorker::WorkerManagement::deliverReply(
        ref, wrong, std::make_unique<TestIpMsg>(0x2002, wrong));
    std::this_thread::sleep_for(std::chrono::milliseconds(50));
    CHECK(probe->messages.load() == 0);
    REQUIRE(CCWorker::WorkerManagement::deliverReply(
        ref, tid.load(), std::make_unique<TestIpMsg>(0x2002, tid.load())));
    REQUIRE(waitUntil([&] { return probe->messages.load() == 1; }, 2000));
}

TEST(stop_with_pending_request_cleans_up) {
    auto probe = std::make_shared<Probe>();
    std::atomic<uint64_t> tid{0};
    probe->startHook = [&](CCWorker::Context& ctx, const CCMessage::IMessage*) {
        tid = ctx.sendRequest(std::make_unique<TestIpMsg>(0x1002), testPeer(), 200);
        return CMD_CONTINUE;
    };
    probe->msgHook = [](CCWorker::Context&, const CCMessage::IMessage&) {
        return CMD_STOP;
    };
    auto sender = std::make_shared<FakeSender>();
    SenderScope scope(sender);
    WorkerSession session(1);
    auto ref = CCWorker::WorkerManagement::create<ProbeCmd>(nullptr, probe, CMD_CONTINUE, CMD_CONTINUE);
    REQUIRE(waitUntil([&] { return tid.load() != 0; }, 2000));
    REQUIRE(CCWorker::WorkerManagement::sendMessage(ref, std::make_unique<TestMsg>(1)));
    REQUIRE(waitUntil([&] { return probe->destroyed.load() == 1; }, 2000));
    CHECK(!CCWorker::TidTable::find(tid.load()).has_value());
    std::this_thread::sleep_for(std::chrono::milliseconds(400));
    CHECK(probe->replyTimeouts.load() == 0);
}

TEST(cancelTimer_cannot_cancel_reply_timeout) {
    auto probe = std::make_shared<Probe>();
    std::atomic<uint64_t> tid{0};
    probe->startHook = [&](CCWorker::Context& ctx, const CCMessage::IMessage*) {
        tid = ctx.sendRequest(std::make_unique<TestIpMsg>(0x1002), testPeer(), 50);
        for (uint64_t i = 1; i <= 20; i++) ctx.cancelTimer(i);
        return CMD_CONTINUE;
    };
    auto sender = std::make_shared<FakeSender>();
    SenderScope scope(sender);
    WorkerSession session(1);
    CCWorker::WorkerManagement::create<ProbeCmd>(nullptr, probe, CMD_CONTINUE, CMD_CONTINUE);
    REQUIRE(waitUntil([&] { return probe->replyTimeouts.load() == 1; }, 2000));
    std::lock_guard<std::mutex> g(probe->mtx);
    REQUIRE(probe->replyTimeoutTids.size() == 1);
    CHECK(probe->replyTimeoutTids[0] == tid.load());
}

TEST(independent_requests_resolve_independently) {
    auto probe = std::make_shared<Probe>();
    std::atomic<uint64_t> t1{0}, t2{0}, t3{0};
    std::atomic<int> armed{0};
    probe->startHook = [&](CCWorker::Context& ctx, const CCMessage::IMessage*) {
        t1 = ctx.sendRequest(std::make_unique<TestIpMsg>(0x1002), testPeer(), 100);
        t2 = ctx.sendRequest(std::make_unique<TestIpMsg>(0x1002), testPeer(), 100);
        t3 = ctx.sendRequest(std::make_unique<TestIpMsg>(0x1002), testPeer(), 100);
        armed = 1;
        return CMD_CONTINUE;
    };
    probe->msgHook = [](CCWorker::Context&, const CCMessage::IMessage&) {
        return CMD_CONTINUE;
    };
    probe->replyTimeoutHook = [](CCWorker::Context&, uint64_t) { return CMD_CONTINUE; };
    auto sender = std::make_shared<FakeSender>();
    SenderScope scope(sender);
    WorkerSession session(1);
    auto ref = CCWorker::WorkerManagement::create<ProbeCmd>(nullptr, probe, CMD_CONTINUE, CMD_CONTINUE);
    REQUIRE(waitUntil([&] { return armed.load() == 1 && t2.load() != 0; }, 2000));
    auto owner = CCWorker::TidTable::find(t2.load());
    REQUIRE(owner.has_value());
    REQUIRE(CCWorker::WorkerManagement::deliverReply(
        *owner, t2.load(), std::make_unique<TestIpMsg>(0x2002, t2.load())));
    REQUIRE(waitUntil([&] {
        return probe->messages.load() == 1 && probe->replyTimeouts.load() == 2;
    }, 2000));
    CHECK(probe->destroyed.load() == 0);
    std::lock_guard<std::mutex> g(probe->mtx);
    REQUIRE(probe->messageTids.size() == 1);
    CHECK(probe->messageTids[0] == t2.load());
    REQUIRE(probe->replyTimeoutTids.size() == 2);
    CHECK((probe->replyTimeoutTids[0] == t1.load() && probe->replyTimeoutTids[1] == t3.load()) ||
          (probe->replyTimeoutTids[0] == t3.load() && probe->replyTimeoutTids[1] == t1.load()));
    (void)ref;
}

TEST(exception_in_onReplyTimeout_cleans_up) {
    auto probe = std::make_shared<Probe>();
    std::atomic<uint64_t> second{0};
    probe->startHook = [&](CCWorker::Context& ctx, const CCMessage::IMessage*) {
        ctx.sendRequest(std::make_unique<TestIpMsg>(0x1002), testPeer(), 40);
        second = ctx.sendRequest(std::make_unique<TestIpMsg>(0x1002), testPeer(), 3600000);
        return CMD_CONTINUE;
    };
    probe->replyTimeoutHook = [](CCWorker::Context&, uint64_t) -> int {
        throw std::runtime_error("boom");
    };
    auto sender = std::make_shared<FakeSender>();
    SenderScope scope(sender);
    WorkerSession session(1);
    CCWorker::WorkerManagement::create<ProbeCmd>(nullptr, probe, CMD_CONTINUE, CMD_CONTINUE);
    REQUIRE(waitUntil([&] { return probe->destroyed.load() == 1; }, 2000));
    CHECK(second.load() != 0);
    CHECK(!CCWorker::TidTable::find(second.load()).has_value());
}

// Regression (ledger split, step 1): a reply with the right tid but addressed to another
// command of the same worker must be dropped; the right reply is delivered exactly once.
TEST(reply_for_other_command_is_dropped) {
    auto probeA = std::make_shared<Probe>();
    auto probeB = std::make_shared<Probe>();
    std::atomic<uint64_t> tid{0};
    probeA->startHook = [&](CCWorker::Context& ctx, const CCMessage::IMessage*) {
        tid = ctx.sendRequest(std::make_unique<TestIpMsg>(0x1002), testPeer(), 5000);
        return CMD_CONTINUE;
    };
    probeA->msgHook = [](CCWorker::Context&, const CCMessage::IMessage&) {
        return CMD_CONTINUE;
    };
    probeB->msgHook = [](CCWorker::Context&, const CCMessage::IMessage&) {
        return CMD_CONTINUE;
    };
    auto sender = std::make_shared<FakeSender>();
    SenderScope scope(sender);
    WorkerSession session(1);
    auto refA = CCWorker::WorkerManagement::create<ProbeCmd>(nullptr, probeA, CMD_CONTINUE, CMD_CONTINUE);
    auto refB = CCWorker::WorkerManagement::create<ProbeCmd>(nullptr, probeB, CMD_CONTINUE, CMD_CONTINUE);
    REQUIRE(waitUntil([&] { return tid.load() != 0 && probeB->started.load() == 1; }, 2000));
    REQUIRE(refA.worker == refB.worker);
    REQUIRE(refA.id != refB.id);
    // Same worker as A, id of B: the tid belongs to A, so the worker must drop it.
    CCWorker::WorkerManagement::deliverReply(
        refB, tid.load(), std::make_unique<TestIpMsg>(0x2002, tid.load()));
    std::this_thread::sleep_for(std::chrono::milliseconds(50));
    CHECK(probeA->messages.load() == 0);
    CHECK(probeB->messages.load() == 0);
    CHECK(probeA->replyTimeouts.load() == 0);
    CHECK(CCWorker::TidTable::find(tid.load()).has_value());   // still pending for A
    REQUIRE(CCWorker::WorkerManagement::deliverReply(
        refA, tid.load(), std::make_unique<TestIpMsg>(0x2002, tid.load())));
    REQUIRE(waitUntil([&] { return probeA->messages.load() == 1; }, 2000));
    std::this_thread::sleep_for(std::chrono::milliseconds(50));
    CHECK(probeA->messages.load() == 1);
    CHECK(probeB->messages.load() == 0);
    CHECK(probeA->replyTimeouts.load() == 0);
}
