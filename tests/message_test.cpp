#include "testlib.h"

#include <cstdint>
#include <cstring>

#include "message/IMessage.h"
#include "message/HeartbeatMsg.h"

TEST(header_is_14_bytes_and_big_endian) {
    static_assert(CCMessage::kMsgHeaderSize == 14, "header size changed");
    CCMessage::IIPBaseMessage msg;
    msg.setMsgID(0x1002);
    msg.setMsgLen(5);
    msg.setTID(0x1122334455667788ull);
    msg.setSeq(0xABCD);
    uint8_t buf[16] = {};
    CHECK(msg.encode(buf, 13) < 0);
    int n = msg.encode(buf, 14);
    CHECK(n == 14);
    const uint8_t expect[14] = {
        0x10, 0x02, 0x00, 0x05,
        0x11, 0x22, 0x33, 0x44,
        0x55, 0x66, 0x77, 0x88,
        0xAB, 0xCD
    };
    CHECK(std::memcmp(buf, expect, 14) == 0);
}

TEST(decode_reads_length_and_seq) {
    const uint8_t wire[14] = {
        0x10, 0x02, 0x00, 0x05,
        0x11, 0x22, 0x33, 0x44,
        0x55, 0x66, 0x77, 0x88,
        0xAB, 0xCD
    };
    CCMessage::IIPBaseMessage msg;
    CHECK(msg.decode(const_cast<uint8_t*>(wire), 14) == 14);
    CHECK(msg.getMsgID() == 0x1002);
    CHECK(msg.getMsgLen() == 5);
    CHECK(msg.getTID() == 0x1122334455667788ull);
    CHECK(msg.getSeq() == 0xABCD);
    CHECK(msg.decode(const_cast<uint8_t*>(wire), 13) < 0);
}

TEST(heartbeat_carries_peer_id) {
    CCMessage::HeartbeatMsg hb(MSG_HEARTBEAT_ID, 0x0A0B0C0Du);
    hb.setTID(0x0000000100000002ull);
    uint8_t buf[32];
    std::memset(buf, 0xFF, sizeof(buf));
    REQUIRE(hb.encode(buf, sizeof(buf)) == 18);
    const uint8_t wire[18] = {0x10, 0x01, 0x00, 0x04, 0x00, 0x00, 0x00, 0x01, 0x00, 0x00, 0x00, 0x02,
                              0x00, 0x00, 0x0A, 0x0B, 0x0C, 0x0D};
    CHECK(std::memcmp(buf, wire, sizeof(wire)) == 0);
    CCMessage::HeartbeatMsg back(MSG_HEARTBEAT_ID);
    CHECK(back.decode(buf, 18) == 18);
    CHECK(back.peerId() == 0x0A0B0C0Du);
    CHECK(back.getTID() == 0x0000000100000002ull);
    CCMessage::HeartbeatMsg none(MSG_HEARTBEAT_ID);
    uint8_t out[32];
    CHECK(none.encode(out, sizeof(out)) == -1);
}

TEST(msg_kind_uses_the_high_nibble) {
    CHECK(CCMessage::msgKindOf(0x1002) == CCMessage::MsgKind::Request);
    CHECK(CCMessage::msgKindOf(0x2002) == CCMessage::MsgKind::Reply);
    CHECK(CCMessage::msgKindOf(0x3005) == CCMessage::MsgKind::Notify);
    CHECK(CCMessage::msgKindOf(0x0002) == CCMessage::MsgKind::Unknown);
    CHECK(CCMessage::IS_MSG_REQ(0x1002));
    CHECK(!CCMessage::IS_MSG_REQ(0x3005));
    CHECK(!CCMessage::IS_MSG_REQ(0x0002));
    CHECK(CCMessage::IS_MSG_REPLY(0x2002));
    CHECK(!CCMessage::IS_MSG_REPLY(0x1002));
    CHECK(CCMessage::IS_MSG_NOTIF(0x3005));
    CHECK(MSG_SAMPLE_ID == 0x1002);
    CHECK(MSG_SAMPLE_REPLY_ID == 0x2002);
}

TEST(new_message_header_is_zeroed) {
    CCMessage::IIPBaseMessage m;
    CHECK(m.getMsgLen() == 0);
    CHECK(m.getTID() == 0);
    CHECK(m.getMsgID() == 0);
    CHECK(m.getSeq() == 0);
    uint8_t buf[CCMessage::kMsgHeaderSize];
    memset(buf, 0xFF, sizeof(buf));
    REQUIRE(m.encode(buf, sizeof(buf)) == CCMessage::kMsgHeaderSize);
    for (size_t i = 0; i < sizeof(buf); ++i) CHECK(buf[i] == 0);
}
