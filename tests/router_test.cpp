#include "testlib.h"
#include "test_helpers.h"

#include <atomic>
#include <chrono>
#include <cstdint>
#include <cstring>
#include <string>
#include <thread>
#include <vector>
#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <unistd.h>

#include "messaging/MessageRouter.h"
#include "peermgmt/FifoPeer.h"

namespace {
struct RouterSession {
    RouterSession() {
        CCMessaging::MessageRouter::Reset();
        CCMessaging::MessageRouter::Init();
    }
    ~RouterSession() { CCMessaging::MessageRouter::Reset(); }
    RouterSession(const RouterSession&) = delete;
    RouterSession& operator=(const RouterSession&) = delete;
};

class FakeChannel : public CCMessaging::IChannel {
public:
    void bind(uint32_t deliverTo, uint64_t fromAddr) {
        mTo = deliverTo;
        mFrom = fromAddr;
    }
    CCPeer::PeerType peerType() const override { return CCPeer::PeerType::Udp; }
    int sendBytes(const uint8_t* buf, int len, uint64_t addr) override {
        mLastDest = addr;
        CCMessaging::MessageRouter::onReceive(mTo, buf, len, mFrom);
        return len;
    }
    uint32_t mTo = 0;
    uint64_t mFrom = 0;
    std::atomic<uint64_t> mLastDest{0};     // address of the last sendBytes
};

// Set before any traffic: the sender EchoResponder expects, and how many requests matched it.
CCPeer::PeerPtr gEchoExpected;
std::atomic<int> gEchoFromOk{0};

void expectEchoFrom(CCPeer::PeerPtr from) {
    gEchoExpected = std::move(from);
    gEchoFromOk = 0;
}

class EchoResponder : public CCCommand::ICommand {
public:
    int onStart(CCWorker::Context& ctx, const CCMessage::IMessage*) override {
        const CCPeer::PeerPtr from = ctx.requestPeer();
        if (from && gEchoExpected && from->sameAddress(*gEchoExpected)) gEchoFromOk++;
        ctx.reply(std::make_unique<TestIpMsg>(0x2002));
        return CMD_STOP;
    }
    int onMessage(CCWorker::Context&, const CCMessage::IMessage&) override {
        return CMD_STOP;
    }
    int onTimeout(CCWorker::Context&, uint64_t) override { return CMD_STOP; }
};

void registerIpFactories() {
    CCMessaging::MessageRouter::registerMessage(0x1002, [] { return std::make_unique<TestIpMsg>(); });
    CCMessaging::MessageRouter::registerMessage(0x2002, [] { return std::make_unique<TestIpMsg>(); });
    CCMessaging::MessageRouter::registerMessage(0x3005, [] { return std::make_unique<TestIpMsg>(); });
}

// IP message with a VALUE of n bytes after the header. The app sets a wrong Length and SEQ
// on purpose: the router must overwrite them on send.
class PayloadMsg : public CCMessage::IIPBaseMessage {
public:
    PayloadMsg(uint16_t id, int valueBytes) : mValue(static_cast<size_t>(valueBytes)) {
        setMsgID(id);
        for (size_t i = 0; i < mValue.size(); ++i) mValue[i] = static_cast<uint8_t>(i + 1);
    }
    int encode(uint8_t buf[], uint16_t len) const override {
        int n = CCMessage::IIPBaseMessage::encode(buf, len);
        if (n < 0) return -1;
        if (static_cast<size_t>(len) < static_cast<size_t>(n) + mValue.size()) return -1;
        if (!mValue.empty()) std::memcpy(buf + n, mValue.data(), mValue.size());
        return n + static_cast<int>(mValue.size());
    }
    std::vector<uint8_t> mValue;
};

// Buggy message: encode ignores the len it was given and always writes header + valueBytes.
// Used to reach the router's own "n > cap" check after a successful encode.
class OverrunMsg : public CCMessage::IIPBaseMessage {
public:
    OverrunMsg(uint16_t id, int valueBytes) : mValueBytes(valueBytes) { setMsgID(id); }
    int encode(uint8_t buf[], uint16_t) const override {
        int n = CCMessage::IIPBaseMessage::encode(buf, CCMessage::kMsgHeaderSize);
        if (n < 0) return -1;
        std::memset(buf + n, 0xAB, static_cast<size_t>(mValueBytes));
        return n + mValueBytes;
    }
    int mValueBytes;
};

// Keeps the last bytes handed to sendBytes.
class CaptureChannel : public CCMessaging::IChannel {
public:
    CCPeer::PeerType peerType() const override { return CCPeer::PeerType::Udp; }
    int sendBytes(const uint8_t* buf, int len, uint64_t) override {
        sent.emplace_back(buf, buf + len);
        return len;
    }
    std::vector<std::vector<uint8_t>> sent;
};

// Raw packet: MsgID and Length as given (big-endian), the rest zero, total bytes long.
std::vector<uint8_t> rawPacket(uint16_t id, uint16_t length, size_t total) {
    std::vector<uint8_t> p(total, 0);
    p[0] = static_cast<uint8_t>(id >> 8);
    p[1] = static_cast<uint8_t>(id);
    p[2] = static_cast<uint8_t>(length >> 8);
    p[3] = static_cast<uint8_t>(length);
    return p;
}
}

TEST(router_drops_short_and_too_long_with_14_byte_header) {
    RouterSession router;
    auto channel = std::make_shared<FakeChannel>();
    uint32_t id = CCMessaging::MessageRouter::addChannel(channel);
    REQUIRE(id != 0);
    CHECK(CCMessaging::MessageRouter::addChannel(nullptr) == 0);
    registerIpFactories();
    std::atomic<int> hits{0};
    REQUIRE(CCMessaging::MessageRouter::registerHandler(
        0x1002, [&](std::unique_ptr<CCMessage::IMessage>, CCPeer::PeerPtr) { hits++; }));

    uint8_t tiny[13] = {};
    CCMessaging::MessageRouter::onReceive(id, tiny, 13, 1);
    uint8_t one = 0;
    // Too long is decided from len alone: the 1-byte buffer must not be read.
    CCMessaging::MessageRouter::onReceive(id, &one, CCTransport::kMaxPayload + 1, 1);

    TestIpMsg unknown(0x0002);
    uint8_t buf[32];
    int n = unknown.encode(buf, sizeof(buf));
    REQUIRE(n == CCMessage::kMsgHeaderSize);
    CCMessaging::MessageRouter::onReceive(id, buf, n, 1);

    auto stats = CCMessaging::MessageRouter::stats();
    CHECK(stats.droppedShort == 1);
    CHECK(stats.droppedTooLong == 1);
    CHECK(stats.droppedBadMessage == 1);

    // A full-size request with a matching Length is not dropped.
    auto full = rawPacket(0x1002, CCTransport::kMaxPayload - CCMessage::kMsgHeaderSize,
                          CCTransport::kMaxPayload);
    CCMessaging::MessageRouter::onReceive(id, full.data(), static_cast<int>(full.size()), 1);
    CHECK(hits.load() == 1);
}

TEST(router_send_stamps_length_and_zero_seq) {
    RouterSession router;
    auto cap = std::make_shared<CaptureChannel>();
    uint32_t ch = CCMessaging::MessageRouter::addChannel(cap);
    REQUIRE(ch != 0);
    PayloadMsg msg(0x1002, 5);
    msg.setMsgLen(999);
    msg.setSeq(7);
    CHECK(CCMessaging::MessageRouter::send(*testPeer(ch, 1), msg) >= 0);
    REQUIRE(cap->sent.size() == 1);
    const auto& p = cap->sent[0];
    REQUIRE(p.size() == 19);
    CHECK(p[2] == 0x00 && p[3] == 5);          // Length = VALUE bytes
    CHECK(p[12] == 0x00 && p[13] == 0x00);     // SEQ
    for (int i = 0; i < 5; ++i) CHECK(p[14 + i] == i + 1);
}

TEST(router_send_rejects_over_max_and_accepts_exact_max) {
    RouterSession router;
    auto cap = std::make_shared<CaptureChannel>();
    uint32_t ch = CCMessaging::MessageRouter::addChannel(cap);
    REQUIRE(ch != 0);
    const int maxValue = CCTransport::kMaxPayload - CCMessage::kMsgHeaderSize;   // 2034
    PayloadMsg exact(0x1002, maxValue);
    CHECK(CCMessaging::MessageRouter::send(*testPeer(ch, 1), exact) >= 0);
    REQUIRE(cap->sent.size() == 1);
    CHECK(cap->sent[0].size() == static_cast<size_t>(CCTransport::kMaxPayload));
    CHECK(cap->sent[0][2] == static_cast<uint8_t>(maxValue >> 8));
    CHECK(cap->sent[0][3] == static_cast<uint8_t>(maxValue));
    PayloadMsg over(0x1002, maxValue + 1);
    CHECK(CCMessaging::MessageRouter::send(*testPeer(ch, 1), over) < 0);
    CHECK(cap->sent.size() == 1);
}

TEST(router_drops_bad_length) {
    RouterSession router;
    auto channel = std::make_shared<FakeChannel>();
    uint32_t id = CCMessaging::MessageRouter::addChannel(channel);
    REQUIRE(id != 0);
    registerIpFactories();
    std::atomic<int> hits{0};
    REQUIRE(CCMessaging::MessageRouter::registerHandler(
        0x1002, [&](std::unique_ptr<CCMessage::IMessage>, CCPeer::PeerPtr) { hits++; }));
    auto feed = [&](const std::vector<uint8_t>& p) {
        CCMessaging::MessageRouter::onReceive(id, p.data(), static_cast<int>(p.size()), 1);
    };
    feed(rawPacket(0x1002, 4, 19));    // (a) Length too small
    feed(rawPacket(0x1002, 6, 19));    // (b) Length too big
    feed(rawPacket(0x1002, 1, 14));    // (c) Length without VALUE
    feed(rawPacket(0x0002, 9, 14));    // (e) unknown MsgID: Length is checked first
    auto stats = CCMessaging::MessageRouter::stats();
    CHECK(stats.droppedBadLength == 4);
    CHECK(stats.droppedBadMessage == 0);
    CHECK(hits.load() == 0);
    feed(rawPacket(0x1002, 0, 14));    // (d) valid
    CHECK(hits.load() == 1);
    CHECK(CCMessaging::MessageRouter::stats().droppedBadLength == 4);
}

TEST(router_accepts_nonzero_seq_and_ignores_it) {
    RouterSession router;
    auto channel = std::make_shared<FakeChannel>();
    uint32_t id = CCMessaging::MessageRouter::addChannel(channel);
    REQUIRE(id != 0);
    registerIpFactories();
    std::atomic<int> hits{0};
    REQUIRE(CCMessaging::MessageRouter::registerHandler(
        0x1002, [&](std::unique_ptr<CCMessage::IMessage>, CCPeer::PeerPtr) { hits++; }));
    const uint16_t seqs[] = {5, 0xFFFF};
    for (uint16_t seq : seqs) {
        TestIpMsg req(0x1002);
        req.setSeq(seq);
        uint8_t buf[32];
        int n = req.encode(buf, sizeof(buf));
        REQUIRE(n == CCMessage::kMsgHeaderSize);
        CCMessaging::MessageRouter::onReceive(id, buf, n, 1);
    }
    CHECK(hits.load() == 2);
    auto st = CCMessaging::MessageRouter::stats();
    CHECK(st.droppedShort == 0);
    CHECK(st.droppedTooLong == 0);
    CHECK(st.droppedBadLength == 0);
    CHECK(st.droppedBadMessage == 0);
    CHECK(st.droppedNoHandler == 0);
    CHECK(st.droppedUnknownTid == 0);
    CHECK(st.droppedNoChannel == 0);
}

TEST(router_max_msg_size_is_configurable_and_clamped) {
    RouterSession router;
    auto cap = std::make_shared<CaptureChannel>();
    uint32_t ch = CCMessaging::MessageRouter::addChannel(cap);
    REQUIRE(ch != 0);
    registerIpFactories();
    std::atomic<int> hits{0};
    REQUIRE(CCMessaging::MessageRouter::registerHandler(
        0x1002, [&](std::unique_ptr<CCMessage::IMessage>, CCPeer::PeerPtr) { hits++; }));
    CHECK(CCMessaging::MessageRouter::maxMsgSize() == 2048);
    CHECK(CCMessaging::MessageRouter::setMaxMsgSize(100) == 100);
    CHECK(CCMessaging::MessageRouter::setMaxMsgSize(5000) == 2048);
    CHECK(CCMessaging::MessageRouter::setMaxMsgSize(3) == 14);
    REQUIRE(CCMessaging::MessageRouter::setMaxMsgSize(100) == 100);

    auto tooLong = rawPacket(0x1002, 87, 101);
    CCMessaging::MessageRouter::onReceive(ch, tooLong.data(), 101, 1);
    CHECK(CCMessaging::MessageRouter::stats().droppedTooLong == 1);
    CHECK(hits.load() == 0);
    PayloadMsg msg101(0x1002, 87);   // 14 + 87 = 101 bytes
    CHECK(CCMessaging::MessageRouter::send(*testPeer(ch, 1), msg101) < 0);
    CHECK(cap->sent.empty());
    // encode succeeds with 101 bytes (the router buffer holds 2048) but exceeds the cap of 100.
    OverrunMsg overrun(0x1002, 87);
    CHECK(CCMessaging::MessageRouter::send(*testPeer(ch, 1), overrun) < 0);
    CHECK(cap->sent.empty());
    auto exact = rawPacket(0x1002, 86, 100);
    CCMessaging::MessageRouter::onReceive(ch, exact.data(), 100, 1);
    CHECK(hits.load() == 1);

    CCMessaging::MessageRouter::Reset();
    CHECK(CCMessaging::MessageRouter::maxMsgSize() == 2048);
}

TEST(router_notify_handler_and_rejects_reply_registration) {
    RouterSession router;
    auto channel = std::make_shared<FakeChannel>();
    uint32_t id = CCMessaging::MessageRouter::addChannel(channel);
    std::atomic<int> hits{0};
    registerIpFactories();
    CHECK(CCMessaging::MessageRouter::registerHandler(
        0x2002, [](std::unique_ptr<CCMessage::IMessage>, CCPeer::PeerPtr) {}) == false);
    CHECK(CCMessaging::MessageRouter::registerHandler(0x3005, [&](std::unique_ptr<CCMessage::IMessage>, CCPeer::PeerPtr) {
        hits++;
    }));
    TestIpMsg note(0x3005);
    uint8_t buf[32];
    int n = note.encode(buf, sizeof(buf));
    CCMessaging::MessageRouter::onReceive(id, buf, n, 1);
    CHECK(hits.load() == 1);
    CHECK(CCMessaging::MessageRouter::stats().droppedNoHandler == 0);

    TestIpMsg req(0x1002);
    n = req.encode(buf, sizeof(buf));
    CCMessaging::MessageRouter::onReceive(id, buf, n, 1);
    CHECK(CCMessaging::MessageRouter::stats().droppedNoHandler == 1);
}

TEST(router_unknown_tid_and_missing_channel) {
    RouterSession router;
    auto channel = std::make_shared<FakeChannel>();
    uint32_t id = CCMessaging::MessageRouter::addChannel(channel);
    registerIpFactories();
    TestIpMsg reply(0x2002, 99);
    uint8_t buf[32];
    int n = reply.encode(buf, sizeof(buf));
    CCMessaging::MessageRouter::onReceive(id, buf, n, 1);
    CHECK(CCMessaging::MessageRouter::stats().droppedUnknownTid == 1);

    TestIpMsg req(0x1002);
    CHECK(CCMessaging::MessageRouter::send(*testPeer(99, 1), req) < 0);
    CHECK(CCMessaging::MessageRouter::stats().droppedNoChannel == 1);

    // A FIFO peer on a channel of UDP peers: not sent.
    const CCPeer::PeerPtr fifo = CCMessaging::MessageRouter::fifoPeer(id, testFifoPath("other_kind"));
    REQUIRE(fifo != nullptr);
    REQUIRE(fifo->sendable());
    CHECK(CCMessaging::MessageRouter::send(*fifo, req) < 0);
    CHECK(CCMessaging::MessageRouter::stats().droppedNotSendable == 1);
}

TEST(udp_peer_packs_network_order_ip) {
    class CaptureAddr : public CCMessaging::IChannel {
    public:
        CCPeer::PeerType peerType() const override { return CCPeer::PeerType::Udp; }
        int sendBytes(const uint8_t*, int len, uint64_t addr) override { last = addr; return len; }
        uint64_t last = 0;
    };
    RouterSession router;
    auto channel = std::make_shared<CaptureAddr>();
    uint32_t ch = CCMessaging::MessageRouter::addChannel(channel);
    REQUIRE(ch != 0);
    uint32_t ip = inet_addr("127.0.0.1");
    const CCPeer::PeerPtr peer = CCMessaging::MessageRouter::udpPeer(ch, "127.0.0.1", testPort(39011));
    REQUIRE(peer != nullptr);
    CHECK(peer->type() == CCPeer::PeerType::Udp);
    TestIpMsg note(0x3005);
    CHECK(CCMessaging::MessageRouter::send(*peer, note) > 0);
    CHECK(channel->last == ((static_cast<uint64_t>(ip) << 16) | testPort(39011)));
    CHECK(CCMessaging::MessageRouter::udpPeer(ch, "not-an-ip", 1) == nullptr);
    CHECK(CCMessaging::MessageRouter::udpPeer(ch, nullptr, 1) == nullptr);
    CHECK(CCMessaging::MessageRouter::fifoPeer(ch, "") == nullptr);
}

TEST(fake_link_request_gets_one_reply) {
    constexpr uint64_t kAddrA = 0x1111;
    constexpr uint64_t kAddrB = 0x2222;
    RouterSession router;
    auto a = std::make_shared<FakeChannel>();
    auto b = std::make_shared<FakeChannel>();
    uint32_t chA = CCMessaging::MessageRouter::addChannel(a);
    uint32_t chB = CCMessaging::MessageRouter::addChannel(b);
    a->bind(chB, kAddrA);
    b->bind(chA, kAddrB);
    registerIpFactories();
    CHECK(CCMessaging::MessageRouter::registerCommand<EchoResponder>(0x1002));
    // Address 0x1111 is 0.0.0.0 port 0x1111.
    expectEchoFrom(CCMessaging::MessageRouter::udpPeer(chB, "0.0.0.0", 0x1111));

    auto probe = std::make_shared<Probe>();
    std::atomic<uint64_t> tid{0};
    std::atomic<int> replies{0};
    probe->startHook = [&](CCWorker::Context& ctx, const CCMessage::IMessage*) {
        tid = ctx.sendRequest(std::make_unique<TestIpMsg>(0x1002),
                              CCMessaging::MessageRouter::udpPeer(chA, "0.0.0.0", 0x2222), 1000);
        return CMD_CONTINUE;
    };
    probe->msgHook = [&](CCWorker::Context&, const CCMessage::IMessage&) {
        replies++;
        return CMD_STOP;
    };
    WorkerSession session(1);
    CCWorker::WorkerManagement::create<ProbeCmd>(nullptr, probe, CMD_CONTINUE, CMD_CONTINUE);
    REQUIRE(waitUntil([&] { return replies.load() == 1; }, 2000));
    CHECK(tid.load() != 0);
    CHECK(gEchoFromOk.load() == 1);
    CHECK(b->mLastDest.load() == kAddrA);    // the reply went back to the request's sender
    std::lock_guard<std::mutex> g(probe->mtx);
    REQUIRE(probe->messageTids.size() == 1);
    CHECK(probe->messageTids[0] == tid.load());
    CHECK(CCMessaging::MessageRouter::stats().routedReplies == 1);
}

TEST(udp_request_reply_roundtrip) {
    // UDP ports used by router tests: 39011/39012 here, 39051-39064 below.
    RouterSession router;
    registerIpFactories();
    CHECK(CCMessaging::MessageRouter::registerCommand<EchoResponder>(0x1002));
    uint32_t c1 = CCMessaging::MessageRouter::openUdp("127.0.0.1", testPort(39011));
    uint32_t c2 = CCMessaging::MessageRouter::openUdp("127.0.0.1", testPort(39012));
    REQUIRE(c1 != 0);
    REQUIRE(c2 != 0);

    auto probe = std::make_shared<Probe>();
    std::atomic<uint64_t> tid{0};
    std::atomic<int> replies{0};
    expectEchoFrom(CCMessaging::MessageRouter::udpPeer(c2, "127.0.0.1", testPort(39011)));
    probe->startHook = [&](CCWorker::Context& ctx, const CCMessage::IMessage*) {
        tid = ctx.sendRequest(
            std::make_unique<TestIpMsg>(0x1002),
            CCMessaging::MessageRouter::udpPeer(c1, "127.0.0.1", testPort(39012)),
            1000);
        return CMD_CONTINUE;
    };
    probe->msgHook = [&](CCWorker::Context&, const CCMessage::IMessage&) {
        replies++;
        return CMD_STOP;
    };
    WorkerSession session(1);
    CCWorker::WorkerManagement::create<ProbeCmd>(nullptr, probe, CMD_CONTINUE, CMD_CONTINUE);
    REQUIRE(waitUntil([&] { return replies.load() == 1; }, 2000));
    CHECK(probe->messages.load() == 1);
    CHECK(gEchoFromOk.load() == 1);
    std::lock_guard<std::mutex> g(probe->mtx);
    REQUIRE(probe->messageTids.size() == 1);
    CHECK(probe->messageTids[0] == tid.load());
}

TEST(channel_ids_are_not_reused_after_reset) {
    RouterSession router;
    auto first = std::make_shared<FakeChannel>();
    uint32_t oldId = CCMessaging::MessageRouter::addChannel(first);
    REQUIRE(oldId != 0);
    CCMessaging::MessageRouter::Reset();
    CCMessaging::MessageRouter::Init();
    auto second = std::make_shared<FakeChannel>();
    uint32_t newId = CCMessaging::MessageRouter::addChannel(second);
    CHECK(newId != oldId);
    uint8_t buf[CCMessage::kMsgHeaderSize] = {};
    CCMessaging::MessageRouter::onReceive(oldId, buf, CCMessage::kMsgHeaderSize, 1);
    CHECK(CCMessaging::MessageRouter::stats().droppedNoChannel == 1);
}

TEST(reply_without_factory_still_routes) {
    class Sink : public CCMessaging::IChannel {
    public:
        CCPeer::PeerType peerType() const override { return CCPeer::PeerType::Udp; }
        int sendBytes(const uint8_t*, int len, uint64_t) override { return len; }
    };
    RouterSession router;
    uint32_t ch = CCMessaging::MessageRouter::addChannel(std::make_shared<Sink>());
    REQUIRE(ch != 0);
    auto probe = std::make_shared<Probe>();
    std::atomic<uint64_t> tid{0};
    probe->startHook = [&](CCWorker::Context& ctx, const CCMessage::IMessage*) {
        tid = ctx.sendRequest(std::make_unique<TestIpMsg>(0x1002), testPeer(ch, 1), 1000);
        return CMD_CONTINUE;
    };
    probe->msgHook = [](CCWorker::Context&, const CCMessage::IMessage&) {
        return CMD_STOP;
    };
    WorkerSession session(1);
    CCWorker::WorkerManagement::create<ProbeCmd>(nullptr, probe, CMD_CONTINUE, CMD_CONTINUE);
    REQUIRE(waitUntil([&] { return tid.load() != 0; }, 2000));
    TestIpMsg reply(0x2002, tid.load());
    uint8_t buf[32];
    int n = reply.encode(buf, sizeof(buf));
    REQUIRE(n == CCMessage::kMsgHeaderSize);
    CCMessaging::MessageRouter::onReceive(ch, buf, n, 1);
    REQUIRE(waitUntil([&] { return probe->messages.load() == 1; }, 2000));
    CHECK(CCMessaging::MessageRouter::stats().routedReplies == 1);
}

namespace {
int sendRawUdp(uint16_t port, const uint8_t* buf, int len) {
    int fd = socket(AF_INET, SOCK_DGRAM, 0);
    if (fd < 0) return -1;
    sockaddr_in to{};
    to.sin_family = AF_INET;
    to.sin_port = htons(port);
    to.sin_addr.s_addr = inet_addr("127.0.0.1");
    int r = static_cast<int>(sendto(fd, buf, len, 0, reinterpret_cast<sockaddr*>(&to), sizeof(to)));
    close(fd);
    return r;
}
}

TEST(router_udp_enforces_length_on_the_wire) {
    std::atomic<int> hits{0};   // declared first so it outlives the router (receive thread uses it)
    RouterSession router;
    registerIpFactories();
    REQUIRE(CCMessaging::MessageRouter::registerHandler(
        0x1002, [&](std::unique_ptr<CCMessage::IMessage>, CCPeer::PeerPtr) { hits++; }));
    REQUIRE(CCMessaging::MessageRouter::openUdp("127.0.0.1", testPort(39070)) != 0);
    auto good = rawPacket(0x1002, 0, 14);
    auto shortPkt = rawPacket(0x1002, 0, 13);
    auto badLen = rawPacket(0x1002, 3, 20);
    REQUIRE(sendRawUdp(testPort(39070), good.data(), 14) == 14);
    REQUIRE(sendRawUdp(testPort(39070), shortPkt.data(), 13) == 13);
    REQUIRE(sendRawUdp(testPort(39070), badLen.data(), 20) == 20);
    CHECK(waitUntil([&] {
        auto st = CCMessaging::MessageRouter::stats();
        return hits.load() == 1 && st.droppedShort == 1 && st.droppedBadLength == 1;
    }, 2000));
}

TEST(fifo_request_reply_roundtrip) {
    std::string pathA = testFifoPath("router_fifo_a");
    std::string pathB = testFifoPath("router_fifo_b");
    RouterSession router;
    registerIpFactories();
    CHECK(CCMessaging::MessageRouter::registerCommand<EchoResponder>(0x1002));
    uint32_t chA = CCMessaging::MessageRouter::openFifo(pathA);
    uint32_t chB = CCMessaging::MessageRouter::openFifo(pathB);
    REQUIRE(chA != 0);
    REQUIRE(chB != 0);
    const CCPeer::PeerPtr toB = CCMessaging::MessageRouter::fifoPeer(chA, pathB);
    REQUIRE(toB != nullptr);
    REQUIRE(toB->type() == CCPeer::PeerType::Fifo);
    CHECK(static_cast<const CCPeer::FifoPeer&>(*toB).path() == pathB);
    expectEchoFrom(CCMessaging::MessageRouter::fifoPeer(chB, pathA));

    auto probe = std::make_shared<Probe>();
    std::atomic<uint64_t> tid{0};
    std::atomic<int> replies{0};
    probe->startHook = [&](CCWorker::Context& ctx, const CCMessage::IMessage*) {
        tid = ctx.sendRequest(std::make_unique<TestIpMsg>(0x1002), toB, 1000);
        return CMD_CONTINUE;
    };
    probe->msgHook = [&](CCWorker::Context&, const CCMessage::IMessage&) {
        replies++;
        return CMD_STOP;
    };
    WorkerSession session(1);
    CCWorker::WorkerManagement::create<ProbeCmd>(nullptr, probe, CMD_CONTINUE, CMD_CONTINUE);
    REQUIRE(waitUntil([&] { return replies.load() == 1; }, 2000));
    CHECK(gEchoFromOk.load() == 1);
    std::lock_guard<std::mutex> g(probe->mtx);
    REQUIRE(probe->messageTids.size() == 1);
    CHECK(probe->messageTids[0] == tid.load());
}

TEST(more_than_eight_udp_channels) {
    RouterSession router;
    std::vector<uint32_t> ids;
    for (uint16_t port = testPort(39051); port <= testPort(39060); ++port) {
        uint32_t ch = CCMessaging::MessageRouter::openUdp("127.0.0.1", port);
        CHECK(ch != 0);
        ids.push_back(ch);
    }
    CHECK(ids.size() == 10);
    for (size_t i = 1; i < ids.size(); ++i) CHECK(ids[i] != ids[i - 1]);
}

TEST(router_close_closes_endpoints) {
    std::atomic<int> hits{0};
    {
        RouterSession router;
        CCMessaging::MessageRouter::registerMessage(0x3005, [] { return std::make_unique<TestIpMsg>(); });
        REQUIRE(CCMessaging::MessageRouter::registerHandler(
            0x3005, [&](std::unique_ptr<CCMessage::IMessage>, CCPeer::PeerPtr) { hits++; }));
        uint32_t ch = CCMessaging::MessageRouter::openUdp("127.0.0.1", testPort(39061));
        REQUIRE(ch != 0);
        TestIpMsg note(0x3005);
        uint8_t buf[32];
        int n = note.encode(buf, sizeof(buf));
        REQUIRE(sendRawUdp(testPort(39061), buf, n) == n);
        REQUIRE(waitUntil([&] { return hits.load() == 1; }, 2000));

        CCMessaging::MessageRouter::Close();
        CCMessaging::MessageRouter::Close();   // idempotent
        CHECK(sendRawUdp(testPort(39061), buf, n) == n);
        std::this_thread::sleep_for(std::chrono::milliseconds(100));
        CHECK(hits.load() == 1);
        // The endpoint is closed: the packet never reaches onReceive at all.
        CHECK(CCMessaging::MessageRouter::stats().droppedStopped == 0);
        CHECK(CCMessaging::MessageRouter::send(*CCMessaging::MessageRouter::udpPeer(ch, "127.0.0.1", testPort(39061)), note) < 0);

        auto start = std::chrono::steady_clock::now();
        CCMessaging::MessageRouter::Reset();
        CHECK(std::chrono::steady_clock::now() - start < std::chrono::milliseconds(500));
        CCMessaging::MessageRouter::Init();
        // The port was released by close().
        CHECK(CCMessaging::MessageRouter::openUdp("127.0.0.1", testPort(39061)) != 0);
    }
}

TEST(open_udp_busy_port_returns_zero) {
    RouterSession router;
    uint32_t first = CCMessaging::MessageRouter::openUdp("127.0.0.1", testPort(39062));
    REQUIRE(first != 0);
    CHECK(CCMessaging::MessageRouter::openUdp("127.0.0.1", testPort(39062)) == 0);
    CHECK(CCMessaging::MessageRouter::openUdp(nullptr, testPort(39062)) == 0);
    CHECK(CCMessaging::MessageRouter::openEndpoint(nullptr) == 0);
    CHECK(CCMessaging::MessageRouter::openFifo("") == 0);
    // The failed channel was removed: the next id still works and the first is untouched.
    uint8_t buf[CCMessage::kMsgHeaderSize] = {};
    CCMessaging::MessageRouter::onReceive(first + 1, buf, CCMessage::kMsgHeaderSize, 1);
    CHECK(CCMessaging::MessageRouter::stats().droppedNoChannel == 1);
}

TEST(router_stop_keeps_sending) {
    // The receiver is a plain endpoint outside the router; declared first so it outlives the router.
    std::atomic<int> got{0};
    std::atomic<uint16_t> gotId{0};
    auto sink = CCTransport::createUdpEndpoint("127.0.0.1", testPort(39064));
    REQUIRE(sink->open([&](const uint8_t* buf, int len, uint64_t) {
        if (len >= 2) gotId = static_cast<uint16_t>((buf[0] << 8) | buf[1]);
        got++;
    }));
    std::atomic<int> hits{0};
    RouterSession router;
    CCMessaging::MessageRouter::registerMessage(0x3005, [] { return std::make_unique<TestIpMsg>(); });
    REQUIRE(CCMessaging::MessageRouter::registerHandler(
        0x3005, [&](std::unique_ptr<CCMessage::IMessage>, CCPeer::PeerPtr) { hits++; }));
    uint32_t ch = CCMessaging::MessageRouter::openUdp("127.0.0.1", testPort(39063));
    REQUIRE(ch != 0);
    const CCPeer::PeerPtr sinkPeer = CCMessaging::MessageRouter::udpPeer(ch, "127.0.0.1", testPort(39064));
    TestIpMsg note(0x3005);
    uint8_t buf[32];
    int n = note.encode(buf, sizeof(buf));
    REQUIRE(n > 0);

    auto probe = std::make_shared<Probe>();
    std::atomic<uint64_t> shutdownTid{0};
    probe->shutdownHook = [&](CCWorker::Context& ctx) {
        shutdownTid = ctx.sendRequest(std::make_unique<TestIpMsg>(0x1002), sinkPeer, 1000);
    };
    {
        WorkerSession session(1);
        CCWorker::WorkerManagement::create<ProbeCmd>(nullptr, probe, CMD_CONTINUE, CMD_CONTINUE);
        REQUIRE(waitUntil([&] { return probe->started.load() == 1; }, 2000));

        CCMessaging::MessageRouter::Stop();
        // Incoming packets still reach onReceive and are dropped there.
        REQUIRE(sendRawUdp(testPort(39063), buf, n) == n);
        CHECK(waitUntil([&] { return CCMessaging::MessageRouter::stats().droppedStopped == 1; }, 2000));
        CHECK(hits.load() == 0);
        // Sending keeps working after Stop().
        CHECK(CCMessaging::MessageRouter::send(*sinkPeer, note) == n);
        REQUIRE(waitUntil([&] { return got.load() == 1; }, 2000));
        CHECK(gotId.load() == 0x3005);
    }   // Shutdown(): onShutdown sends over the still open endpoint
    CHECK(shutdownTid.load() != 0);
    REQUIRE(waitUntil([&] { return got.load() == 2; }, 2000));
    CHECK(gotId.load() == 0x1002);

    CCMessaging::MessageRouter::Close();
    CHECK(CCMessaging::MessageRouter::send(*sinkPeer, note) < 0);
}

TEST(close_and_reset_on_receive_thread_only_stop) {
    // Two endpoints whose handlers both call Close() and Reset(): this used to make the two
    // receive threads join each other. Now it only applies Stop() there.
    std::atomic<int> hits{0};
    RouterSession router;
    CCMessaging::MessageRouter::registerMessage(0x3005, [] { return std::make_unique<TestIpMsg>(); });
    REQUIRE(CCMessaging::MessageRouter::registerHandler(
        0x3005, [&](std::unique_ptr<CCMessage::IMessage>, CCPeer::PeerPtr) {
            CCMessaging::MessageRouter::Close();
            CCMessaging::MessageRouter::Reset();
            hits++;
        }));
    REQUIRE(CCMessaging::MessageRouter::openUdp("127.0.0.1", testPort(39067)) != 0);
    REQUIRE(CCMessaging::MessageRouter::openUdp("127.0.0.1", testPort(39068)) != 0);
    TestIpMsg note(0x3005);
    uint8_t buf[32];
    int n = note.encode(buf, sizeof(buf));
    REQUIRE(sendRawUdp(testPort(39067), buf, n) == n);
    REQUIRE(sendRawUdp(testPort(39068), buf, n) == n);
    REQUIRE(waitUntil([&] { return hits.load() >= 1; }, 2000));
    std::this_thread::sleep_for(std::chrono::milliseconds(50));
    // Stop() was applied: further packets are dropped in onReceive, endpoints still open.
    uint64_t stoppedBefore = CCMessaging::MessageRouter::stats().droppedStopped;
    REQUIRE(sendRawUdp(testPort(39067), buf, n) == n);
    CHECK(waitUntil([&] { return CCMessaging::MessageRouter::stats().droppedStopped > stoppedBefore; }, 2000));
    // From this thread Close() really closes, and returns.
    auto start = std::chrono::steady_clock::now();
    CCMessaging::MessageRouter::Close();
    CHECK(std::chrono::steady_clock::now() - start < std::chrono::milliseconds(500));
}

TEST(init_after_close_receives_again) {
    std::atomic<int> hits{0};
    RouterSession router;
    CCMessaging::MessageRouter::Close();
    CCMessaging::MessageRouter::Init();   // clears the Stop() flag
    CCMessaging::MessageRouter::registerMessage(0x3005, [] { return std::make_unique<TestIpMsg>(); });
    REQUIRE(CCMessaging::MessageRouter::registerHandler(
        0x3005, [&](std::unique_ptr<CCMessage::IMessage>, CCPeer::PeerPtr) { hits++; }));
    REQUIRE(CCMessaging::MessageRouter::openUdp("127.0.0.1", testPort(39069)) != 0);
    TestIpMsg note(0x3005);
    uint8_t buf[32];
    int n = note.encode(buf, sizeof(buf));
    REQUIRE(sendRawUdp(testPort(39069), buf, n) == n);
    CHECK(waitUntil([&] { return hits.load() == 1; }, 2000));
}
