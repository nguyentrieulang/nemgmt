// Context::reply, requestPeer and sendNotify (PeerMgmt K5, K6).
#include "testlib.h"
#include "test_helpers.h"

#include <atomic>
#include <cstdint>
#include <memory>
#include <mutex>
#include <stdexcept>
#include <thread>
#include <type_traits>
#include <utility>
#include <vector>

#include "messaging/MessageRouter.h"
#include "peermgmt/PeerMgmt.h"
#include "peermgmt/RemotePeerMgmt.h"
#include "peermgmt/UdpPeer.h"
#include "transport/PeerAddress.h"

namespace {
// P8: outside MessageRouter nothing can read where a peer is.
template <class T, class = void> struct CanReadChannel : std::false_type {};
template <class T>
struct CanReadChannel<T, std::void_t<decltype(std::declval<const T&>().channel())>> : std::true_type {};
template <class T, class = void> struct CanReadSendAddress : std::false_type {};
template <class T>
struct CanReadSendAddress<T, std::void_t<decltype(std::declval<const T&>().sendAddress())>> : std::true_type {};
template <class T, class = void> struct CanAskSendable : std::false_type {};
template <class T>
struct CanAskSendable<T, std::void_t<decltype(std::declval<const T&>().sendable())>> : std::true_type {};
static_assert(CanAskSendable<CCPeer::IPeer>::value, "the detector itself works");
static_assert(!CanReadChannel<CCPeer::IPeer>::value, "channel() must stay protected");
static_assert(!CanReadSendAddress<CCPeer::IPeer>::value, "sendAddress() must stay protected");
static_assert(!CanReadChannel<CCPeer::UdpPeer>::value, "channel() must stay protected");
static_assert(!CanReadSendAddress<CCPeer::UdpPeer>::value, "sendAddress() must stay protected");

constexpr uint16_t kReq      = 0x1002;
constexpr uint16_t kRsp      = 0x2002;
constexpr uint16_t kOtherRsp = 0x2005;
constexpr uint16_t kNotify   = 0x3005;

struct ReplyRouterSession {
    ReplyRouterSession() {
        CCMessaging::MessageRouter::Reset();
        CCMessaging::MessageRouter::Init();
    }
    ~ReplyRouterSession() { CCMessaging::MessageRouter::Reset(); }
    ReplyRouterSession(const ReplyRouterSession&) = delete;
    ReplyRouterSession& operator=(const ReplyRouterSession&) = delete;
};

// Records what the router sends: destination address and the decoded header.
class CaptureChannel : public CCMessaging::IChannel {
public:
    struct Packet { uint64_t addr; uint16_t id; uint64_t tid; };

    CCPeer::PeerType peerType() const override { return CCPeer::PeerType::Udp; }
    int sendBytes(const uint8_t* buf, int len, uint64_t addr) override {
        TestIpMsg msg;
        std::vector<uint8_t> copy(buf, buf + len);
        if (msg.decode(copy.data(), static_cast<uint16_t>(len)) < 0) return -1;
        std::lock_guard<std::mutex> g(mtx);
        sent.push_back(Packet{addr, msg.getMsgID(), msg.getTID()});
        return len;
    }
    std::vector<Packet> copy() {
        std::lock_guard<std::mutex> g(mtx);
        return sent;
    }

    std::mutex mtx;
    std::vector<Packet> sent;
};

class ReplyingResponder : public CCCommand::ICommand {
public:
    int onStart(CCWorker::Context& ctx, const CCMessage::IMessage*) override {
        ctx.reply(std::make_unique<TestIpMsg>(kRsp));
        return CMD_STOP;
    }
    int onMessage(CCWorker::Context&, const CCMessage::IMessage&) override {
        return CMD_STOP;
    }
    int onTimeout(CCWorker::Context&, uint64_t) override { return CMD_STOP; }
};

// Creates a ProbeCmd as if it came from a message (msgId, tid) received from `from`.
CCCommand::CommandRef createProbeFrom(uint16_t msgId, uint64_t tid, const std::shared_ptr<Probe>& probe,
                                      CCPeer::PeerPtr from = testPeer(1, 1)) {
    return CCWorker::WorkerManagement::createFromRequest<ProbeCmd>(
        std::make_unique<TestIpMsg>(msgId, tid), std::move(from), probe, CMD_CONTINUE, CMD_CONTINUE);
}

// Throws on the first send, then records like FakeSender.
struct ThrowOnceSender : CCWorker::ISender {
    std::atomic<int> calls{0};
    FakeSender good;
    int send(const CCPeer::IPeer& to, const CCMessage::IIPBaseMessage& msg) override {
        if (calls.fetch_add(1) == 0) throw std::runtime_error("send failed");
        return good.send(to, msg);
    }
};

std::atomic<int> gZeroPeer{-1}, gZeroSendable{-1}, gZeroReply{-1};

class PortZeroResponder : public CCCommand::ICommand {
public:
    int onStart(CCWorker::Context& ctx, const CCMessage::IMessage*) override {
        const CCPeer::PeerPtr from = ctx.requestPeer();
        gZeroSendable = (from && from->sendable()) ? 1 : 0;
        gZeroPeer = from ? 1 : 0;
        gZeroReply = ctx.reply(std::make_unique<TestIpMsg>(kRsp)) ? 1 : 0;
        return CMD_STOP;
    }
    int onMessage(CCWorker::Context&, const CCMessage::IMessage&) override { return CMD_STOP; }
    int onTimeout(CCWorker::Context&, uint64_t) override { return CMD_STOP; }
};

class ThrowingCtorCmd : public CCCommand::ICommand {
public:
    ThrowingCtorCmd() { throw std::runtime_error("constructor failed"); }
    int onStart(CCWorker::Context&, const CCMessage::IMessage*) override { return CMD_STOP; }
    int onMessage(CCWorker::Context&, const CCMessage::IMessage&) override { return CMD_STOP; }
    int onTimeout(CCWorker::Context&, uint64_t) override { return CMD_STOP; }
};
}

TEST(ctx_reply_goes_to_request_sender) {
    constexpr uint64_t kAddrA = 0x1111;
    constexpr uint64_t kAddrB = 0x2222;
    constexpr uint64_t kTid   = 0x0102030405060708ULL;
    ReplyRouterSession router;
    auto channel = std::make_shared<CaptureChannel>();
    uint32_t ch = CCMessaging::MessageRouter::addChannel(channel);
    REQUIRE(ch != 0);
    CCMessaging::MessageRouter::registerMessage(kReq, [] { return std::make_unique<TestIpMsg>(); });
    CHECK(CCMessaging::MessageRouter::registerCommand<ReplyingResponder>(kReq));
    WorkerSession session(2);

    uint8_t buf[64];
    TestIpMsg req(kReq, kTid);
    int n = req.encode(buf, sizeof(buf));
    REQUIRE(n > 0);
    CCMessaging::MessageRouter::onReceive(ch, buf, n, kAddrA);
    CCMessaging::MessageRouter::onReceive(ch, buf, n, kAddrB);

    REQUIRE(waitUntil([&] { return channel->copy().size() == 2; }, 2000));
    auto sent = channel->copy();
    int toA = 0, toB = 0;
    for (const auto& p : sent) {
        CHECK(p.id == kRsp);
        CHECK(p.tid == kTid);
        if (p.addr == kAddrA) ++toA;
        if (p.addr == kAddrB) ++toB;
    }
    CHECK(toA == 1);
    CHECK(toB == 1);
}

TEST(ctx_reply_only_once_and_only_for_requests) {
    auto sender = std::make_shared<FakeSender>();
    SenderScope scope(sender);
    WorkerSession session(1);
    auto send = [](CCWorker::Context& ctx, uint16_t id) {
        return ctx.reply(std::make_unique<TestIpMsg>(id)) ? 1 : 0;
    };

    // (a) a request: the second reply is refused.
    {
        auto probe = std::make_shared<Probe>();
        std::atomic<int> first{-1}, second{-1}, null{-1}, notReply{-1};
        std::atomic<int> peerOk{-1}, offThreadNull{-1};
        probe->startHook = [&](CCWorker::Context& ctx, const CCMessage::IMessage*) {
            const CCPeer::PeerPtr from = ctx.requestPeer();
            peerOk = (from && from->sameAddress(*testPeer(1, 1)) && from->peerId() == 0) ? 1 : 0;
            std::thread th([&] { offThreadNull = ctx.requestPeer() ? 0 : 1; });
            th.join();
            null = ctx.reply(nullptr) ? 1 : 0;
            notReply = send(ctx, kReq);
            first = send(ctx, kRsp);
            second = send(ctx, kRsp);
            return CMD_STOP;
        };
        createProbeFrom(kReq, 7, probe);
        REQUIRE(waitUntil([&] { return probe->destroyed.load() == 1; }, 2000));
        CHECK(peerOk.load() == 1);
        CHECK(offThreadNull.load() == 1);
        CHECK(null.load() == 0);
        CHECK(notReply.load() == 0);
        CHECK(first.load() == 1);
        CHECK(second.load() == 0);
        auto sent = sender->copy();
        REQUIRE(sent.size() == 1);
        CHECK(sent[0].id == kRsp);
        CHECK(sent[0].tid == 7);
    }
    // (b) not created from a message; (c) created from a notify.
    for (bool fromNotify : {false, true}) {
        auto probe = std::make_shared<Probe>();
        std::atomic<int> result{-1}, hasPeer{-1};
        probe->startHook = [&](CCWorker::Context& ctx, const CCMessage::IMessage*) {
            hasPeer = ctx.requestPeer() ? 1 : 0;
            result = send(ctx, kRsp);
            return CMD_STOP;
        };
        if (fromNotify) createProbeFrom(kNotify, 8, probe);
        else CCWorker::WorkerManagement::create<ProbeCmd>(nullptr, probe, CMD_CONTINUE, CMD_CONTINUE);
        REQUIRE(waitUntil([&] { return probe->destroyed.load() == 1; }, 2000));
        CHECK(hasPeer.load() == (fromNotify ? 1 : 0));
        CHECK(result.load() == 0);
        CHECK(sender->copy().size() == 1);
    }
    // (d) a failed send may be retried.
    {
        auto probe = std::make_shared<Probe>();
        std::atomic<int> failed{-1}, retried{-1};
        probe->startHook = [&](CCWorker::Context& ctx, const CCMessage::IMessage*) {
            sender->fail = 1;
            failed = send(ctx, kRsp);
            sender->fail = 0;
            retried = send(ctx, kRsp);
            return CMD_STOP;
        };
        createProbeFrom(kReq, 9, probe);
        REQUIRE(waitUntil([&] { return probe->destroyed.load() == 1; }, 2000));
        CHECK(failed.load() == 0);
        CHECK(retried.load() == 1);
        CHECK(sender->copy().size() == 2);
    }
    // (e) a reply id that does not answer the request is not sent and does not use up the reply.
    {
        auto probe = std::make_shared<Probe>();
        std::atomic<int> wrong{-1}, right{-1};
        probe->startHook = [&](CCWorker::Context& ctx, const CCMessage::IMessage*) {
            wrong = send(ctx, kOtherRsp);
            right = send(ctx, kRsp);
            return CMD_STOP;
        };
        createProbeFrom(kReq, 10, probe);
        REQUIRE(waitUntil([&] { return probe->destroyed.load() == 1; }, 2000));
        CHECK(wrong.load() == 0);
        CHECK(right.load() == 1);
        auto sent = sender->copy();
        REQUIRE(sent.size() == 3);
        CHECK(sent[2].id == kRsp);
        CHECK(sent[2].tid == 10);
    }
    // A request without a sender: the command is built, has no peer and cannot reply.
    {
        auto probe = std::make_shared<Probe>();
        std::atomic<int> hasPeer{-1}, result{-1};
        probe->startHook = [&](CCWorker::Context& ctx, const CCMessage::IMessage*) {
            hasPeer = ctx.requestPeer() ? 1 : 0;
            result = send(ctx, kRsp);
            return CMD_STOP;
        };
        CHECK(createProbeFrom(kReq, 11, probe, CCPeer::PeerPtr{}).valid());
        REQUIRE(waitUntil([&] { return probe->destroyed.load() == 1; }, 2000));
        CHECK(hasPeer.load() == 0);
        CHECK(result.load() == 0);
        CHECK(sender->copy().size() == 3);
    }
    // (f) a send that throws leaves the request unanswered: the command may reply again.
    {
        auto thrower = std::make_shared<ThrowOnceSender>();
        CCWorker::WorkerManagement::SetSender(thrower);
        auto probe = std::make_shared<Probe>();
        std::atomic<int> threw{0}, retried{-1}, again{-1};
        probe->startHook = [&](CCWorker::Context& ctx, const CCMessage::IMessage*) {
            try {
                send(ctx, kRsp);
            } catch (const std::runtime_error&) {
                threw = 1;
            }
            retried = send(ctx, kRsp);
            again = send(ctx, kRsp);
            return CMD_STOP;
        };
        createProbeFrom(kReq, 14, probe);
        REQUIRE(waitUntil([&] { return probe->destroyed.load() == 1; }, 2000));
        CHECK(threw.load() == 1);
        CHECK(retried.load() == 1);
        CHECK(again.load() == 0);
        CHECK(thrower->good.copy().size() == 1);
        CCWorker::WorkerManagement::SetSender(sender);
    }
    // (g) once per request across callbacks: onStart replies, onTimeout and onShutdown are refused.
    {
        const size_t before = sender->copy().size();
        auto timed = std::make_shared<Probe>();
        auto down = std::make_shared<Probe>();
        std::atomic<int> first{-1}, onTimer{-1}, first2{-1}, onDown{-1};
        timed->startHook = [&](CCWorker::Context& ctx, const CCMessage::IMessage*) {
            first = send(ctx, kRsp);
            ctx.startTimer(5);
            return CMD_CONTINUE;
        };
        timed->timeoutHook = [&](CCWorker::Context& ctx, uint64_t) {
            onTimer = send(ctx, kRsp);
            return CMD_STOP;
        };
        down->startHook = [&](CCWorker::Context& ctx, const CCMessage::IMessage*) {
            first2 = send(ctx, kRsp);
            return CMD_CONTINUE;
        };
        down->shutdownHook = [&](CCWorker::Context& ctx) { onDown = send(ctx, kRsp); };
        createProbeFrom(kReq, 15, timed);
        createProbeFrom(kReq, 16, down);
        REQUIRE(waitUntil([&] { return timed->destroyed.load() == 1 && down->started.load() == 1; }, 2000));
        CCWorker::WorkerManagement::Shutdown();   // runs onShutdown; the session's own call is then a no-op
        CHECK(first.load() == 1);
        CHECK(onTimer.load() == 0);
        CHECK(first2.load() == 1);
        CHECK(onDown.load() == 0);
        CHECK(sender->copy().size() == before + 2);
    }
    // A null request builds no command.
    CHECK(!CCWorker::WorkerManagement::createFromRequest<ReplyingResponder>(nullptr, testPeer(1, 1)).valid());
}

TEST(ctx_reply_late_and_in_shutdown) {
    auto sender = std::make_shared<FakeSender>();
    SenderScope scope(sender);
    auto job = std::make_shared<Probe>();
    auto timer = std::make_shared<Probe>();
    auto down = std::make_shared<Probe>();
    std::atomic<int> jobOk{-1}, timerOk{-1}, downOk{-1};
    job->startHook = [](CCWorker::Context& ctx, const CCMessage::IMessage*) {
        ctx.runBlocking([]() -> std::unique_ptr<CCWorker::JobResult> { return nullptr; }, 5000);
        return CMD_CONTINUE;
    };
    job->jobHook = [&](CCWorker::Context& ctx, uint64_t, std::unique_ptr<CCWorker::JobResult>) {
        jobOk = ctx.reply(std::make_unique<TestIpMsg>(kRsp)) ? 1 : 0;
        return CMD_STOP;
    };
    timer->startHook = [](CCWorker::Context& ctx, const CCMessage::IMessage*) {
        ctx.startTimer(10);
        return CMD_CONTINUE;
    };
    timer->timeoutHook = [&](CCWorker::Context& ctx, uint64_t) {
        timerOk = ctx.reply(std::make_unique<TestIpMsg>(kRsp)) ? 1 : 0;
        return CMD_STOP;
    };
    down->shutdownHook = [&](CCWorker::Context& ctx) {
        downOk = ctx.reply(std::make_unique<TestIpMsg>(kRsp)) ? 1 : 0;
    };
    {
        CCWorker::WorkerConfig cfg;
        cfg.numberWorker = 1;
        cfg.blockingThreads = 1;
        WorkerSession session(cfg);
        createProbeFrom(kReq, 11, job, testPeer(1, 101));
        createProbeFrom(kReq, 12, timer, testPeer(1, 102));
        createProbeFrom(kReq, 13, down, testPeer(1, 103));
        REQUIRE(waitUntil([&] { return jobOk.load() != -1 && timerOk.load() != -1 && down->started.load() == 1; }, 2000));
    }
    CHECK(jobOk.load() == 1);
    CHECK(timerOk.load() == 1);
    CHECK(downOk.load() == 1);
    auto sent = sender->copy();
    REQUIRE(sent.size() == 3);
    bool seen[3] = {false, false, false};
    for (const auto& s : sent) {
        CHECK(s.id == kRsp);
        REQUIRE(s.tid >= 11 && s.tid <= 13);
        // Each reply goes to the peer of its own command.
        CHECK(s.to->sameAddress(*testPeer(1, static_cast<uint16_t>(101 + (s.tid - 11)))));
        seen[s.tid - 11] = true;
    }
    CHECK(seen[0]);
    CHECK(seen[1]);
    CHECK(seen[2]);
    CHECK(sent[2].tid == 13);       // the onShutdown one comes last
}

TEST(ctx_send_notify_checks_kind) {
    auto sender = std::make_shared<FakeSender>();
    SenderScope scope(sender);
    auto probe = std::make_shared<Probe>();
    std::atomic<int> ok{-1}, reply{-1}, request{-1}, null{-1}, noPeer{-1}, offThread{-1}, failed{-1},
        noSender{-1}, inShutdown{-1}, noDest{-1};
    auto notify = [](CCWorker::Context& ctx, uint16_t id, const CCPeer::PeerPtr& to) {
        return ctx.sendNotify(std::make_unique<TestIpMsg>(id, 9), to) ? 1 : 0;
    };
    probe->startHook = [&](CCWorker::Context& ctx, const CCMessage::IMessage*) {
        ok = notify(ctx, kNotify, testPeer(1, 77));
        reply = notify(ctx, kRsp, testPeer(1, 77));
        request = notify(ctx, kReq, testPeer(1, 77));
        null = ctx.sendNotify(nullptr, testPeer(1, 77)) ? 1 : 0;
        noPeer = notify(ctx, kNotify, CCPeer::PeerPtr());
        noDest = ctx.sendRequest(std::make_unique<TestIpMsg>(kReq), CCPeer::PeerPtr(), 1000) == 0 ? 0 : 1;
        std::thread th([&] { offThread = notify(ctx, kNotify, testPeer(1, 77)); });
        th.join();
        sender->fail = 1;
        failed = notify(ctx, kNotify, testPeer(1, 77));
        sender->fail = 0;
        CCWorker::WorkerManagement::SetSender(nullptr);
        noSender = notify(ctx, kNotify, testPeer(1, 77));
        CCWorker::WorkerManagement::SetSender(sender);
        return CMD_CONTINUE;
    };
    probe->shutdownHook = [&](CCWorker::Context& ctx) {
        inShutdown = notify(ctx, kNotify, testPeer(1, 78));
    };
    {
        WorkerSession session(1);
        CCWorker::WorkerManagement::create<ProbeCmd>(nullptr, probe, CMD_CONTINUE, CMD_CONTINUE);
        REQUIRE(waitUntil([&] { return probe->started.load() == 1 && noSender.load() != -1; }, 2000));
        CHECK(ok.load() == 1);
        CHECK(reply.load() == 0);
        CHECK(request.load() == 0);
        CHECK(null.load() == 0);
        CHECK(noPeer.load() == 0);
        CHECK(noDest.load() == 0);
        CHECK(offThread.load() == 0);
        CHECK(failed.load() == 0);
        CHECK(noSender.load() == 0);
        auto sent = sender->copy();
        REQUIRE(sent.size() == 1);
        CHECK(sent[0].id == kNotify);
        CHECK(sent[0].tid == 0);             // the caller set 9
        CHECK(sent[0].to->sameAddress(*testPeer(1, 77)));
    }
    CHECK(inShutdown.load() == 1);
    CHECK(sender->copy().size() == 2);
}

TEST(ctx_reply_fails_for_source_port_zero) {
    ReplyRouterSession router;
    auto channel = std::make_shared<CaptureChannel>();
    uint32_t ch = CCMessaging::MessageRouter::addChannel(channel);
    REQUIRE(ch != 0);
    CCMessaging::MessageRouter::registerMessage(kReq, [] { return std::make_unique<TestIpMsg>(); });
    REQUIRE(CCMessaging::MessageRouter::registerCommand<PortZeroResponder>(kReq));
    WorkerSession session(1);
    gZeroPeer = -1;
    gZeroSendable = -1;
    gZeroReply = -1;

    uint8_t buf[64];
    TestIpMsg req(kReq, 5);
    int n = req.encode(buf, sizeof(buf));
    REQUIRE(n > 0);
    CCMessaging::MessageRouter::onReceive(ch, buf, n, CCTransport::udpAddress("127.0.0.1", 0));
    REQUIRE(waitUntil([] { return gZeroReply.load() != -1; }, 2000));
    CHECK(gZeroPeer.load() == 1);        // the command is built and knows its sender
    CHECK(gZeroSendable.load() == 0);
    CHECK(gZeroReply.load() == 0);
    CHECK(channel->copy().empty());
    CHECK(CCMessaging::MessageRouter::stats().droppedNotSendable == 1);

    // The channel goes away between the request and the reply. There is no removeChannel():
    // Reset() drops it, Init() gives the workers their sender again.
    auto probe = std::make_shared<Probe>();
    std::atomic<int> ok{-1};
    probe->startHook = [&](CCWorker::Context& ctx, const CCMessage::IMessage*) {
        CCMessaging::MessageRouter::Reset();
        CCMessaging::MessageRouter::Init();
        ok = ctx.reply(std::make_unique<TestIpMsg>(kRsp)) ? 1 : 0;
        return CMD_STOP;
    };
    createProbeFrom(kReq, 6, probe, testPeer(ch, 91));
    REQUIRE(waitUntil([&] { return probe->destroyed.load() == 1; }, 2000));
    CHECK(ok.load() == 0);
    CHECK(CCMessaging::MessageRouter::stats().droppedNoChannel == 1);
    CHECK(channel->copy().empty());
}

TEST(ctx_reply_after_peer_removed) {
    auto sender = std::make_shared<FakeSender>();
    SenderScope scope(sender);
    CCPeer::PeerMgmt::Reset();
    REQUIRE(CCPeer::PeerMgmt::Init(CCPeer::PeerMgmtConfig{}));
    REQUIRE(CCPeer::RemotePeerMgmt::heartbeatSeen(5, testPeer(1, 90)) == CCPeer::SeenResult::Added);

    auto probe = std::make_shared<Probe>();
    std::atomic<bool> removed{false};
    std::atomic<int> ok{-1};
    probe->startHook = [](CCWorker::Context& ctx, const CCMessage::IMessage*) {
        ctx.startTimer(5);
        return CMD_CONTINUE;
    };
    probe->timeoutHook = [&](CCWorker::Context& ctx, uint64_t) {
        if (!removed.load()) {
            ctx.startTimer(5);
            return CMD_CONTINUE;
        }
        ok = ctx.reply(std::make_unique<TestIpMsg>(kRsp)) ? 1 : 0;
        return CMD_STOP;
    };
    WorkerSession session(1);
    std::weak_ptr<const CCPeer::IPeer> weak;
    {
        const auto row = CCPeer::RemotePeerMgmt::find(5);   // the object the list keeps
        REQUIRE(row.has_value());
        weak = row->peer;
        createProbeFrom(kReq, 21, probe, row->peer);
    }
    CCPeer::PeerMgmt::Reset();
    CHECK(!weak.expired());              // the command still holds it
    removed = true;
    REQUIRE(waitUntil([&] { return probe->destroyed.load() == 1; }, 2000));
    CHECK(ok.load() == 1);
    CHECK(waitUntil([&] { return weak.expired(); }, 2000));
    auto sent = sender->copy();
    REQUIRE(sent.size() == 1);
    CHECK(sent[0].tid == 21);
    CHECK(sent[0].to->sameAddress(*testPeer(1, 90)));
}

TEST(request_origin_freed_with_command) {
    using Weak = std::weak_ptr<const CCPeer::IPeer>;
    // (1) onStart stops the command; (2) onStart throws.
    for (bool throws : {false, true}) {
        WorkerSession session(1);
        auto probe = std::make_shared<Probe>();
        probe->startHook = [throws](CCWorker::Context&, const CCMessage::IMessage*) -> int {
            if (throws) throw std::runtime_error("onStart failed");
            return CMD_STOP;
        };
        CCPeer::PeerPtr peer = testPeer();
        Weak weak = peer;
        createProbeFrom(kReq, 1, probe, std::move(peer));
        REQUIRE(waitUntil([&] { return probe->destroyed.load() == 1; }, 2000));
        CHECK(weak.expired());
    }
    // (3) alive until Shutdown().
    {
        Weak weak;
        auto probe = std::make_shared<Probe>();
        {
            WorkerSession session(1);
            CCPeer::PeerPtr peer = testPeer();
            weak = peer;
            createProbeFrom(kReq, 2, probe, std::move(peer));
            REQUIRE(waitUntil([&] { return probe->started.load() == 1; }, 2000));
            CHECK(!weak.expired());
        }
        CHECK(probe->destroyed.load() == 1);
        CHECK(weak.expired());
    }
    // (4) the factory throws: the origin stays in the event and goes away with the batch.
    {
        WorkerSession session(1);
        CCPeer::PeerPtr peer = testPeer();
        Weak weak = peer;
        CHECK(CCWorker::WorkerManagement::createFromRequest<ThrowingCtorCmd>(
            std::make_unique<TestIpMsg>(kReq, 3), std::move(peer)).valid());
        CHECK(waitUntil([&] { return weak.expired(); }, 2000));
    }
    // (5) a full queue drops the Start event, outside the queue lock: the deleter takes that lock.
    {
        CCWorker::WorkerConfig cfg;
        cfg.numberWorker = 1;
        cfg.queueLimit = 1;
        std::atomic<int> freed{0};
        std::atomic<bool> gate{false};
        auto blocker = std::make_shared<Probe>();
        blocker->startHook = [&](CCWorker::Context&, const CCMessage::IMessage*) {
            waitUntil([&] { return gate.load(); }, 5000);
            return CMD_STOP;
        };
        WorkerSession session(cfg);
        createProbeFrom(kReq, 4, blocker);
        REQUIRE(waitUntil([&] { return blocker->started.load() == 1; }, 2000));
        auto queued = std::make_shared<Probe>();
        CHECK(createProbeFrom(kReq, 5, queued).valid());          // fills the queue
        auto raw = std::make_unique<CCPeer::UdpPeer>(1);
        REQUIRE(raw->setAddress("127.0.0.1"));
        raw->setPort(77);
        CCPeer::PeerPtr peer(raw.release(), [&freed](const CCPeer::UdpPeer* p) {
            CCWorker::WorkerManagement::getStats();
            freed++;
            delete p;
        });
        auto dropped = std::make_shared<Probe>();
        CHECK(!createProbeFrom(kReq, 6, dropped, std::move(peer)).valid());
        CHECK(freed.load() == 1);
        gate = true;
    }
}
