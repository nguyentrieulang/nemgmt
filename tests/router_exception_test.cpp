// X23: an exception thrown while MessageRouter handles a received packet drops that packet only.
// Nothing above onReceive catches, so on the old code it ended the receive thread and the process.
#include "testlib.h"
#include "test_helpers.h"

#include <atomic>
#include <cstdint>
#include <memory>
#include <new>
#include <stdexcept>
#include <vector>

#include "messaging/MessageRouter.h"

using CCMessaging::MessageRouter;

namespace {
    constexpr uint16_t kNote = 0x3105;          // a Notify id: no worker is needed

    struct ExcRouter {
        ExcRouter() {
            MessageRouter::Reset();
            MessageRouter::Init();
        }
        ~ExcRouter() { MessageRouter::Reset(); }
    };

    struct NullChannel : CCMessaging::IChannel {
        CCPeer::PeerType peerType() const override { return CCPeer::PeerType::Udp; }
        int sendBytes(const uint8_t*, int len, uint64_t) override { return len; }
    };

    void registerNoteFactory() {
        MessageRouter::registerMessage(kNote, [] { return std::make_unique<TestIpMsg>(); });
    }

    std::vector<uint8_t> notePacket() {
        TestIpMsg msg(kNote);
        uint8_t buf[64];
        const int n = msg.encode(buf, static_cast<uint16_t>(sizeof(buf)));
        if (n < CCMessage::kMsgHeaderSize) return {};
        CCMessage::stampWireLengthAndSeq(buf, n);
        return std::vector<uint8_t>(buf, buf + n);
    }

    uint64_t dropped() { return MessageRouter::stats().droppedException; }

    void deliver(uint32_t channel, const std::vector<uint8_t>& pkt) {
        MessageRouter::onReceive(channel, pkt.data(), static_cast<int>(pkt.size()), 1);
    }

    // The first packet makes the handler run fail(); the next two must still reach it.
    template <class Fail> void handlerThrowsOnce(bool& _failed, Fail fail) {
        ExcRouter router;
        const uint32_t ch = MessageRouter::addChannel(std::make_shared<NullChannel>());
        REQUIRE(ch != 0);
        registerNoteFactory();
        int calls = 0;
        REQUIRE(MessageRouter::registerHandler(kNote,
            [&](std::unique_ptr<CCMessage::IMessage>, CCPeer::PeerPtr) {
                if (++calls == 1) fail();
            }));
        const std::vector<uint8_t> pkt = notePacket();
        REQUIRE(!pkt.empty());
        const int before = TestIpMsg::destroyed.load();
        CHECK(dropped() == 0);
        deliver(ch, pkt);                       // must return, not throw
        CHECK(calls == 1);
        CHECK(dropped() == 1);
        CHECK(TestIpMsg::destroyed.load() == before + 1);   // the dropped message is freed
        deliver(ch, pkt);
        deliver(ch, pkt);
        CHECK(calls == 3);
        CHECK(dropped() == 1);                  // normal packets are not counted
        MessageRouter::Reset();
        CHECK(dropped() == 0);
    }
}

TEST(router_exc_handler_bad_alloc_next_packet_delivered) {
    handlerThrowsOnce(_failed, [] { throw std::bad_alloc(); });
}

TEST(router_exc_handler_runtime_error) {
    handlerThrowsOnce(_failed, [] { throw std::runtime_error("handler failed (test)"); });
}

TEST(router_exc_handler_non_std_exception) {
    handlerThrowsOnce(_failed, [] { throw 1; });
}

TEST(router_exc_message_factory_throws) {
    ExcRouter router;
    const uint32_t ch = MessageRouter::addChannel(std::make_shared<NullChannel>());
    REQUIRE(ch != 0);
    int made = 0;
    MessageRouter::registerMessage(kNote, [&made]() -> std::unique_ptr<CCMessage::IMessage> {
        if (++made == 1) throw std::bad_alloc();
        return std::make_unique<TestIpMsg>();
    });
    int hits = 0;
    REQUIRE(MessageRouter::registerHandler(kNote,
        [&](std::unique_ptr<CCMessage::IMessage>, CCPeer::PeerPtr) { hits++; }));
    const std::vector<uint8_t> pkt = notePacket();
    REQUIRE(!pkt.empty());
    deliver(ch, pkt);
    CHECK(made == 1 && hits == 0);
    CHECK(dropped() == 1);
    deliver(ch, pkt);
    CHECK(made == 2 && hits == 1);
    CHECK(dropped() == 1);
    MessageRouter::Reset();
    CHECK(dropped() == 0);
}

// On a real receive thread. On the old code this case terminates the whole test binary.
TEST(router_exc_udp_receive_thread_survives) {
    ExcRouter router;
    registerNoteFactory();
    auto calls = std::make_shared<std::atomic<int>>(0);
    REQUIRE(MessageRouter::registerHandler(kNote,
        [calls](std::unique_ptr<CCMessage::IMessage>, CCPeer::PeerPtr) {
            if (++*calls == 1) throw std::bad_alloc();
        }));
    const uint32_t server = MessageRouter::openUdp("127.0.0.1", testPort(39096));
    const uint32_t client = MessageRouter::openUdp("127.0.0.1", testPort(39097));
    REQUIRE(server != 0 && client != 0);
    const CCPeer::PeerPtr to = MessageRouter::udpPeer(client, "127.0.0.1", testPort(39096));
    TestIpMsg msg(kNote);
    REQUIRE(MessageRouter::send(*to, msg) >= 0);
    // The count is taken after the handler threw, on the receive thread.
    REQUIRE(waitUntil([] { return dropped() == 1; }, 2000));
    REQUIRE(MessageRouter::send(*to, msg) >= 0);
    CHECK(waitUntil([&] { return calls->load() == 2; }, 2000));
    CHECK(dropped() == 1);
    MessageRouter::Reset();
    CHECK(dropped() == 0);
}
