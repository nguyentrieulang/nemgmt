// Step 2 device messages: wire format of requests/replies (D1-D8) and the router drop (D12).
// LLD: docs/LLD-ban-tin-thiet-bi-step2.md section 7.
#include "testlib.h"
#include "test_helpers.h"

#include <atomic>
#include <cstdint>
#include <cstring>
#include <memory>
#include <vector>

#include "device_sim.h"
#include "message/DeviceMsgFactory.h"
#include "message/DeviceMsgIds.h"
#include "message/DeviceReplies.h"
#include "message/DeviceRequest.h"
#include "message/DeviceReply.h"
#include "message/DeviceRequests.h"
#include "message/IMessage.h"
#include "message/MsgNames.h"
#include "messaging/MessageRouter.h"

using namespace CCMessage;

namespace {
GpioTiming mkTiming(uint8_t pOn, uint16_t tOn, uint8_t pOff, uint16_t tOff) {
    GpioTiming t;
    t.pOn = pOn;
    t.tOn = tOn;
    t.pOff = pOff;
    t.tOff = tOff;
    return t;
}

// 7 bytes of one READ_GPIO entry: index, pOn, tOn(2), pOff, tOff(2).
std::vector<uint8_t> gpioEntry(uint8_t idx, uint8_t pOn, uint16_t tOn, uint8_t pOff, uint16_t tOff) {
    return {idx, pOn, static_cast<uint8_t>(tOn >> 8), static_cast<uint8_t>(tOn), pOff,
            static_cast<uint8_t>(tOff >> 8), static_cast<uint8_t>(tOff)};
}

// VALUE of a READ_GPIO reply: STATUS, COUNT, then the entries as given.
std::vector<uint8_t> gpioValue(uint8_t status, uint8_t count, const std::vector<std::vector<uint8_t>>& entries) {
    std::vector<uint8_t> v = {status, count};
    for (const auto& e : entries) v.insert(v.end(), e.begin(), e.end());
    return v;
}

std::vector<uint8_t> statusPacket(uint16_t id, uint8_t status) { return devPacket(id, {status}); }

int decodeGpio(ReadGpioReply& r, std::vector<uint8_t> pkt) {
    return r.decode(pkt.data(), static_cast<uint16_t>(pkt.size()));
}
}

TEST(dev_set_gpio_request_bytes_and_roundtrip) {
    SetGpioRequest req;
    req.set(5, mkTiming(1, 0x0001, 0, 0x0002));
    req.setTID((static_cast<uint64_t>(0x00000001) << 32) | 0x0000ABCD);
    uint8_t buf[64];
    std::memset(buf, 0xEE, sizeof(buf));
    int n = req.encode(buf, sizeof(buf));
    REQUIRE(n == 21);
    // C5: encode does not set Length; the router does. Before the stamp it is 0 on the wire.
    CHECK(wireValueLength(buf) == 0);
    stampWireLengthAndSeq(buf, n);
    CHECK(wireValueLength(buf) == 7);

    const uint8_t expected[21] = {0x11, 0x01, 0x00, 0x07, 0x00, 0x00, 0x00, 0x01, 0x00, 0x00, 0xAB, 0xCD,
                                  0x00, 0x00, 0x05, 0x01, 0x00, 0x01, 0x00, 0x00, 0x02};
    CHECK(std::memcmp(buf, expected, sizeof(expected)) == 0);
    CHECK(buf[21] == 0xEE);   // nothing written past the packet

    SetGpioRequest back;
    CHECK(back.decode(buf, static_cast<uint16_t>(n)) == 21);
    CHECK(back.index() == 5);
    CHECK(back.timing() == mkTiming(1, 0x0001, 0, 0x0002));
    CHECK(back.getTID() == req.getTID());
    CHECK(back.isValid());
    CHECK(req.valueLength() == 7);

    // Too small a buffer: encode refuses instead of writing.
    CHECK(req.encode(buf, 20) < 0);
}

TEST(dev_request_length_must_match) {
    // SetGpioRequest: Length 5, 6, 8, 0 with len == 14 + Length.
    const uint16_t lengths[] = {5, 6, 8, 0};
    for (uint16_t length : lengths) {
        auto p = devRawPacket(MSG_SET_GPIO_ID, length, 14u + length);
        SetGpioRequest r;
        CHECK(r.decode(p.data(), static_cast<uint16_t>(p.size())) == -1);
    }
    // Right Length: returns 21.
    {
        auto p = devRawPacket(MSG_SET_GPIO_ID, 7, 21);
        SetGpioRequest r;
        CHECK(r.decode(p.data(), 21) == 21);
    }
    // DeviceEmptyRequest: Length 1 is wrong, Length 0 is right.
    {
        auto p = devRawPacket(0x1102, 1, 15);
        DeviceEmptyRequest r(0x1102);
        CHECK(r.decode(p.data(), 15) == -1);
        auto ok = devRawPacket(0x1102, 0, 14);
        DeviceEmptyRequest r2(0x1102);
        CHECK(r2.decode(ok.data(), 14) == 14);
    }
    // Right Length, wrong MsgID for the class.
    {
        auto p = devRawPacket(0x1103, 7, 21);
        SetGpioRequest r;
        CHECK(r.decode(p.data(), 21) == -1);
    }
    // len 20 but Length 7: len != 14 + Length.
    {
        auto p = devRawPacket(MSG_SET_GPIO_ID, 7, 20);
        SetGpioRequest r;
        CHECK(r.decode(p.data(), 20) == -1);
    }
    // Shorter than a header.
    {
        auto p = devRawPacket(MSG_SET_GPIO_ID, 0, 13);
        SetGpioRequest r;
        CHECK(r.decode(p.data(), 13) == -1);
    }
}

TEST(dev_status_reply_decode) {
    for (uint8_t st = 0; st <= 2; ++st) {
        auto p = statusPacket(MSG_SET_GPIO_REPLY_ID, st);
        DeviceStatusReply r(MSG_SET_GPIO_REPLY_ID);
        CHECK(r.decode(p.data(), static_cast<uint16_t>(p.size())) == 15);
        CHECK(r.status() == st);
        CHECK(r.ok() == (st == 0));
    }
    {
        auto p = statusPacket(MSG_SET_GPIO_REPLY_ID, 3);
        DeviceStatusReply r(MSG_SET_GPIO_REPLY_ID);
        CHECK(r.decode(p.data(), static_cast<uint16_t>(p.size())) == -1);
    }
    {
        auto p = devRawPacket(MSG_SET_GPIO_REPLY_ID, 0, 14);   // Length 0: no STATUS
        DeviceStatusReply r(MSG_SET_GPIO_REPLY_ID);
        CHECK(r.decode(p.data(), 14) == -1);
    }
    {
        auto p = devRawPacket(MSG_SET_GPIO_REPLY_ID, 2, 16);   // Length 2: extra byte
        DeviceStatusReply r(MSG_SET_GPIO_REPLY_ID);
        CHECK(r.decode(p.data(), 16) == -1);
    }
}

TEST(dev_reply_non_ok_has_no_data) {
    ReadFlashIdReply r;
    // (STATUS 0, Length 7): ok, with data.
    auto okPkt = devPacket(MSG_READ_FLASH_REPLY_ID, {0x00, 0x00, 0x01, 0x00, 0x60, 0x00, 0x17});
    CHECK(r.decode(okPkt.data(), static_cast<uint16_t>(okPkt.size())) == 21);
    CHECK(r.ok());
    CHECK(r.mfgId() == 0x0001);
    CHECK(r.memType() == 0x0060);
    CHECK(r.memCapacity() == 0x0017);

    // (STATUS 1, Length 1) on the SAME object: ok, and the earlier data are gone.
    auto failPkt = statusPacket(MSG_READ_FLASH_REPLY_ID, 1);
    CHECK(r.decode(failPkt.data(), static_cast<uint16_t>(failPkt.size())) == 15);
    CHECK(r.status() == 1);
    CHECK(r.mfgId() == 0);
    CHECK(r.memType() == 0);
    CHECK(r.memCapacity() == 0);

    // (STATUS 1, Length 7): a failed reply must not carry data.
    auto failData = devPacket(MSG_READ_FLASH_REPLY_ID, {0x01, 0x00, 0x01, 0x00, 0x60, 0x00, 0x17});
    ReadFlashIdReply r2;
    CHECK(r2.decode(failData.data(), static_cast<uint16_t>(failData.size())) == -1);
    // (STATUS 0, Length 1): an OK reply must carry the data.
    auto okNoData = statusPacket(MSG_READ_FLASH_REPLY_ID, 0);
    ReadFlashIdReply r3;
    CHECK(r3.decode(okNoData.data(), static_cast<uint16_t>(okNoData.size())) == -1);

    // encode with STATUS 1 writes STATUS only: 15 bytes.
    ReadFlashIdReply r4;
    r4.set(0x0001, 0x0060, 0x0017);
    r4.setStatus(1);
    uint8_t buf[64];
    CHECK(r4.encode(buf, sizeof(buf)) == 15);
    stampWireLengthAndSeq(buf, 15);
    CHECK(wireValueLength(buf) == 1);
    CHECK(buf[14] == 1);
}

TEST(dev_read_gpio_reply_variable_length) {
    // (a) COUNT 0, Length 2.
    {
        auto p = devPacket(MSG_READ_GPIO_REPLY_ID, gpioValue(0, 0, {}));
        REQUIRE(p.size() == 16);
        ReadGpioReply r;
        CHECK(decodeGpio(r, p) == 16);
        CHECK(r.entries().empty());
    }
    // (b) two entries as in LLD Hinh 2, Length 16, 30 bytes in total.
    {
        auto p = devPacket(MSG_READ_GPIO_REPLY_ID,
                           gpioValue(0, 2, {gpioEntry(5, 1, 0x0001, 0, 0x0002), gpioEntry(10, 0, 0x0000, 0, 0x00FF)}));
        REQUIRE(p.size() == 30);
        CHECK(wireValueLength(p.data()) == 16);
        ReadGpioReply r;
        CHECK(decodeGpio(r, p) == 30);
        REQUIRE(r.entries().size() == 2);
        CHECK(r.entries()[0].index == 5);
        CHECK(r.entries()[0].timing == mkTiming(1, 0x0001, 0, 0x0002));
        CHECK(r.entries()[1].index == 10);
        CHECK(r.entries()[1].timing == mkTiming(0, 0x0000, 0, 0x00FF));
        // encode gives back the same bytes (the header, TID included, was copied by decode).
        uint8_t out[64];
        int n = r.encode(out, sizeof(out));
        REQUIRE(n == 30);
        stampWireLengthAndSeq(out, n);
        CHECK(std::memcmp(out, p.data(), 30) == 0);

        // (i) decode (a) on the SAME object: nothing is left from (b).
        auto a = devPacket(MSG_READ_GPIO_REPLY_ID, gpioValue(0, 0, {}));
        CHECK(decodeGpio(r, a) == 16);
        CHECK(r.entries().size() == 0);
    }
    // (c) COUNT 100, Length 702, 716 bytes.
    {
        std::vector<std::vector<uint8_t>> es;
        for (int i = 0; i < 100; ++i) es.push_back(gpioEntry(static_cast<uint8_t>(i), 0, 0, 0, 0));
        auto p = devPacket(MSG_READ_GPIO_REPLY_ID, gpioValue(0, 100, es));
        REQUIRE(p.size() == 716);
        ReadGpioReply r;
        CHECK(decodeGpio(r, p) == 716);
        CHECK(r.entries().size() == 100);
    }
    // (d) COUNT 101, Length matching 2 + 7 * 101.
    {
        std::vector<std::vector<uint8_t>> es;
        for (int i = 0; i < 101; ++i) es.push_back(gpioEntry(static_cast<uint8_t>(i % 100), 0, 0, 0, 0));
        auto p = devPacket(MSG_READ_GPIO_REPLY_ID, gpioValue(0, 101, es));
        ReadGpioReply r;
        CHECK(decodeGpio(r, p) == -1);
    }
    // (e) COUNT 2 but Length 15 (one entry and a half): Length != 2 + 7 * COUNT.
    {
        std::vector<uint8_t> v = gpioValue(0, 2, {gpioEntry(5, 1, 1, 0, 2)});
        v.resize(15, 0);
        auto p = devPacket(MSG_READ_GPIO_REPLY_ID, v);
        REQUIRE(wireValueLength(p.data()) == 15);
        ReadGpioReply r;
        CHECK(decodeGpio(r, p) == -1);
    }
    // (f) index 100.
    {
        auto p = devPacket(MSG_READ_GPIO_REPLY_ID, gpioValue(0, 1, {gpioEntry(100, 0, 0, 0, 0)}));
        ReadGpioReply r;
        CHECK(decodeGpio(r, p) == -1);
    }
    // (g) duplicate index.
    {
        auto p = devPacket(MSG_READ_GPIO_REPLY_ID,
                           gpioValue(0, 2, {gpioEntry(7, 0, 1, 0, 1), gpioEntry(7, 1, 2, 1, 2)}));
        ReadGpioReply r;
        CHECK(decodeGpio(r, p) == -1);
        // After a FAILED decode on an object that held a good one: empty and not ok.
        auto good = devPacket(MSG_READ_GPIO_REPLY_ID,
                              gpioValue(0, 2, {gpioEntry(5, 1, 0x0001, 0, 0x0002), gpioEntry(10, 0, 0x0000, 0, 0x00FF)}));
        ReadGpioReply s;
        CHECK(decodeGpio(s, good) == 30);
        REQUIRE(s.entries().size() == 2);
        CHECK(decodeGpio(s, p) < 0);
        CHECK(s.entries().empty());
        CHECK(!s.ok());
    }
    // (h) tOn = 0x8000.
    {
        auto p = devPacket(MSG_READ_GPIO_REPLY_ID, gpioValue(0, 1, {gpioEntry(0, 0, 0x8000, 0, 0)}));
        ReadGpioReply r;
        CHECK(decodeGpio(r, p) == -1);
    }
    // addEntry refuses what decode would refuse.
    {
        ReadGpioReply r;
        CHECK(r.addEntry(5, mkTiming(1, 1, 0, 2)));
        CHECK(!r.addEntry(5, mkTiming(0, 0, 0, 0)));      // duplicate index
        CHECK(!r.addEntry(100, mkTiming(0, 0, 0, 0)));    // index out of range
        CHECK(!r.addEntry(6, mkTiming(2, 0, 0, 0)));      // pOn = 2
        CHECK(!r.addEntry(6, mkTiming(0, 0x8000, 0, 0))); // tOn out of range
        CHECK(r.entries().size() == 1);
        for (int i = 0; i < 100; ++i) {
            if (i != 5) CHECK(r.addEntry(static_cast<uint8_t>(i), mkTiming(0, 0, 0, 0)));
        }
        CHECK(r.entries().size() == 100);
        CHECK(!r.addEntry(0, mkTiming(0, 0, 0, 0)));      // full (and duplicate)
        CHECK(r.entries().size() == 100);
    }
}

TEST(dev_fixed_replies_roundtrip) {
    uint8_t buf[64];
    // READ_S25FL064L_ID: STATUS 0, mfgId 0x0001, memType 0x0060, memCapacity 0x0017.
    {
        ReadFlashIdReply r;
        r.set(0x0001, 0x0060, 0x0017);
        r.setTID(0x1122334455667788ULL);
        int n = r.encode(buf, sizeof(buf));
        REQUIRE(n == 21);
        stampWireLengthAndSeq(buf, n);
        CHECK(wireValueLength(buf) == 7);
        const uint8_t value[7] = {0x00, 0x00, 0x01, 0x00, 0x60, 0x00, 0x17};
        CHECK(buf[0] == 0x21 && buf[1] == 0x0B);
        CHECK(std::memcmp(buf + 14, value, 7) == 0);
        ReadFlashIdReply back;
        CHECK(back.decode(buf, static_cast<uint16_t>(n)) == 21);
        CHECK(back.ok());
        CHECK(back.mfgId() == 0x0001 && back.memType() == 0x0060 && back.memCapacity() == 0x0017);
        CHECK(back.getTID() == 0x1122334455667788ULL);
    }
    // READ_AD5270_RDAC: STATUS 0, rdac 0x0200.
    {
        ReadRdacReply r;
        r.set(0x0200);
        int n = r.encode(buf, sizeof(buf));
        REQUIRE(n == 17);
        stampWireLengthAndSeq(buf, n);
        CHECK(wireValueLength(buf) == 3);
        const uint8_t value[3] = {0x00, 0x02, 0x00};
        CHECK(buf[0] == 0x21 && buf[1] == 0x0C);
        CHECK(std::memcmp(buf + 14, value, 3) == 0);
        ReadRdacReply back;
        CHECK(back.decode(buf, static_cast<uint16_t>(n)) == 17);
        CHECK(back.rdac() == 0x0200);
    }
    // READ_MAX2871_DIE_ID: STATUS 0, reg6 0x60000006, readStatus 0, die 6, adc 0, adcv 0, vco 0.
    // [LLD INCONSISTENCY, see report] LLD 4.2 / D6 say "Length 9, data 8", but the listed fields
    // reg6(4) + readStatus + die + adc + adcv + vco (1 each) are 9 data bytes, so Length is 10.
    // This test follows the FIELD LIST (Length 10); change kMax2871Length if the LLD is fixed the other way.
    {
        const int kMax2871Length = 10;
        ReadMax2871Reply r;
        r.set(0x60000006u, 0, 6, 0, 0, 0);
        int n = r.encode(buf, sizeof(buf));
        REQUIRE(n == 14 + kMax2871Length);
        stampWireLengthAndSeq(buf, n);
        CHECK(wireValueLength(buf) == kMax2871Length);
        const uint8_t value[10] = {0x00, 0x60, 0x00, 0x00, 0x06, 0x00, 0x06, 0x00, 0x00, 0x00};
        CHECK(buf[0] == 0x21 && buf[1] == 0x0D);
        CHECK(std::memcmp(buf + 14, value, sizeof(value)) == 0);
        ReadMax2871Reply back;
        CHECK(back.decode(buf, static_cast<uint16_t>(n)) == n);
        CHECK(back.reg6() == 0x60000006u);
        CHECK(back.readStatus() == 0);
        CHECK(back.die() == 6);
        CHECK(back.adc() == 0 && back.adcv() == 0 && back.vco() == 0);
    }
}

TEST(dev_request_is_valid_domain) {
    // SET_GPIO: index, polarities and 15-bit times.
    {
        SetGpioRequest r;
        r.set(99, mkTiming(1, 0x7FFF, 1, 0x7FFF));
        CHECK(r.isValid());
        r.set(100, mkTiming(0, 0, 0, 0));
        CHECK(!r.isValid());
        r.set(5, mkTiming(2, 0, 0, 0));
        CHECK(!r.isValid());
        r.set(5, mkTiming(0, 0, 2, 0));
        CHECK(!r.isValid());
        r.set(5, mkTiming(0, 0x8000, 0, 0));
        CHECK(!r.isValid());
        r.set(5, mkTiming(0, 0, 0, 0x8000));
        CHECK(!r.isValid());
    }
    // DAC61416_SET: device 0..1, channel 0..15, range 0..7, code 0..4095.
    {
        Dac61416SetRequest r;
        r.set(1, 15, 7, 4095);
        CHECK(r.isValid());
        r.set(2, 15, 7, 4095);
        CHECK(!r.isValid());
        r.set(1, 16, 7, 4095);
        CHECK(!r.isValid());
        r.set(1, 15, 8, 4095);
        CHECK(!r.isValid());
        r.set(1, 15, 7, 4096);
        CHECK(!r.isValid());
    }
    // ADL4355_SET: channel 0..1, fastAttack 0..3; gainDb is not checked, the device clamps it.
    {
        Adl4355SetRequest r;
        r.set(1, 26, 3);
        CHECK(r.isValid());
        r.set(2, 0, 0);
        CHECK(!r.isValid());
        r.set(0, 0, 4);
        CHECK(!r.isValid());
        r.set(0, -128, 0);
        CHECK(r.isValid());
        CHECK(Adl4355SetRequest::clampGainDb(-128) == -9);
        CHECK(Adl4355SetRequest::clampGainDb(100) == 26);
        CHECK(Adl4355SetRequest::clampGainDb(-9) == -9);
        CHECK(Adl4355SetRequest::clampGainDb(26) == 26);
    }
    // MANUAL_TEST_GPIO: flag <= 1 (only the sender is restricted).
    {
        ManualTestGpioRequest r;
        r.setFlag(1);
        CHECK(r.isValid());
        r.setFlag(2);
        CHECK(!r.isValid());
    }
    // C10: decode of an out-of-domain request still succeeds; isValid() is the caller's job.
    {
        SetGpioRequest bad;
        bad.set(100, mkTiming(2, 0x8000, 2, 0x8000));
        CHECK(!bad.isValid());
        uint8_t buf[64];
        int n = bad.encode(buf, sizeof(buf));
        REQUIRE(n == 21);
        stampWireLengthAndSeq(buf, n);
        SetGpioRequest back;
        CHECK(back.decode(buf, static_cast<uint16_t>(n)) == 21);
        CHECK(!back.isValid());
        CHECK(back.index() == 100);
        CHECK(back.timing().tOn == 0x8000);
    }
}

TEST(dev_reserved_tags_not_registered) {
    const uint16_t reserved[] = {0x1108, 0x2108, 0x1110, 0x2110, 0x1100, 0x3101};
    for (uint16_t id : reserved) CHECK(makeDeviceMessage(id) == nullptr);
    for (uint16_t id : kDeviceMsgIds) {
        CHECK(makeDeviceMessage(id) != nullptr);
        uint8_t tag = static_cast<uint8_t>(id & 0xFF);
        CHECK(tag != 0x08);
        CHECK(tag != 0x10);
        CHECK((id & 0xFF00) == 0x1100 || (id & 0xFF00) == 0x2100);
    }
    // 15 requests and 15 replies, no id twice.
    int req = 0, rep = 0;
    for (size_t i = 0; i < 30; ++i) {
        if ((kDeviceMsgIds[i] & 0xFF00) == 0x1100) ++req; else ++rep;
        for (size_t j = i + 1; j < 30; ++j) CHECK(kDeviceMsgIds[i] != kDeviceMsgIds[j]);
    }
    CHECK(req == 15);
    CHECK(rep == 15);
}

TEST(dev_bad_value_length_dropped_by_router) {
    // Declared first so they outlive the router: the handler runs on the receive thread.
    DeviceSim sim;
    DevRouterSession router;
    REQUIRE(sim.start(testPort(39082)));

    // SET_GPIO with Length 5 (len 19 == 14 + Length): passes the router's length check,
    // fails SetGpioRequest::decode, so it is counted as droppedBadMessage and never reaches the handler.
    auto bad = devRawPacket(MSG_SET_GPIO_ID, 5, 19);
    REQUIRE(devSendRawUdp(testPort(39082), bad.data(), 19) == 19);
    CHECK(waitUntil([&] { return CCMessaging::MessageRouter::stats().droppedBadMessage == 1; }, 2000));
    CHECK(sim.received.load() == 0);
    CHECK(CCMessaging::MessageRouter::stats().droppedBadLength == 0);

    // Control: a well-formed request sent afterwards does reach the handler, and the bad one
    // was not delivered earlier (UDP on loopback keeps the order).
    auto good = devRawPacket(MSG_SET_GPIO_ID, 7, 21);
    REQUIRE(devSendRawUdp(testPort(39082), good.data(), 21) == 21);
    CHECK(waitUntil([&] { return sim.received.load() == 1; }, 2000));
    CHECK(CCMessaging::MessageRouter::stats().droppedBadMessage == 1);
    CHECK(CCMessaging::MessageRouter::stats().droppedBadLength == 0);
}

// Logs print the macro text of a message id; the macros are built from the MSG_BASE_* masks.
TEST(msg_id_name_is_macro_text) {
    using CCMessage::msgIdName;
    CHECK(MSG_SET_GPIO_ID == 0x1101);
    CHECK(MSG_SET_GPIO_REPLY_ID == 0x2101);
    CHECK(MSG_ADL4355_SET_ID == 0x1111);
    CHECK(MSG_FW_APPLY_NOTIFY_ID == 0x3204);
    CHECK(MSG_PERF_GET_REPLY_ID == 0x2301);
    CHECK(MSG_GET_DEVICE_INFO_ID == 0x1401);
    CHECK(MSG_HEARTBEAT_ID == 0x1001);
    CHECK(strcmp(msgIdName(0x1101), "MSG_SET_GPIO_ID") == 0);
    CHECK(strcmp(msgIdName(0x2101), "MSG_SET_GPIO_REPLY_ID") == 0);
    CHECK(strcmp(msgIdName(0x3204), "MSG_FW_APPLY_NOTIFY_ID") == 0);
    CHECK(strcmp(msgIdName(0x2001), "MSG_HEARTBEAT_REPLY_ID") == 0);
    CHECK(strcmp(msgIdName(0x1108), "MSG_UNKNOWN") == 0);   // reserved tag: no macro
    // Every registered device id has a name.
    for (size_t i = 0; i < 30; ++i)
        CHECK(strcmp(msgIdName(kDeviceMsgIds[i]), "MSG_UNKNOWN") != 0);
}
