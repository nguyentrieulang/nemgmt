// Step 2 server side: per-command hardware body + framing (D13, D14) and the responders over UDP (D15).
// LLD: docs/LLD-ban-tin-thiet-bi-step2.md (1.3) sections 4.8-4.9 and 7, with G12 as decided by Lang:
// every hardware message ends with 0D 0A (so each expected output below is TAG + VALUE + 0D 0A).
// Each command owns its encodeBody (VALUE only); frameDeviceHw adds TAG and 0D 0A.
// D13 and D14 are pure functions: no network, no worker. D15 ports: client 39083, server 39084.
#include "testlib.h"
#include "test_helpers.h"

#include <atomic>
#include <cstdint>
#include <cstring>
#include <mutex>
#include <string>
#include <vector>

#include "device_sim.h"
#include "command/DeviceResponderBase.h"
#include "command/SetGpioResponderCommand.h"
#include "command/SaveGpioResponderCommand.h"
#include "command/ReadGpioResponderCommand.h"
#include "command/ClearGpioResponderCommand.h"
#include "command/GpioReloadResponderCommand.h"
#include "command/ManualTestGpioResponderCommand.h"
#include "command/ManualGpioMaskResponderCommand.h"
#include "command/ResetSystemResponderCommand.h"
#include "command/SetGpioCmdResponderCommand.h"
#include "command/ReadFlashIdResponderCommand.h"
#include "command/ReadRdacResponderCommand.h"
#include "command/ReadMax2871ResponderCommand.h"
#include "command/DacSetFreqResponderCommand.h"
#include "command/Dac61416SetResponderCommand.h"
#include "command/Adl4355SetResponderCommand.h"
#include "message/DeviceMsgIds.h"
#include "message/DeviceReplies.h"
#include "message/DeviceReply.h"
#include "message/DeviceRequests.h"
#include "messaging/DeviceMessages.h"
#include "messaging/MessageRouter.h"

namespace {
using namespace CCCommand;

CCMessage::GpioTiming mkTiming(uint8_t pOn, uint16_t tOn, uint8_t pOff, uint16_t tOff) {
    CCMessage::GpioTiming t;
    t.pOn = pOn;
    t.tOn = tOn;
    t.pOff = pOff;
    t.tOff = tOff;
    return t;
}

// Full hardware message of a command with VALUE: C::encodeBody, then frameDeviceHw (LLD 4.8).
// Returns the hex string; n gets the framed size (0 when the body or the frame was refused).
template <class C, class Req>
std::string frameHex(const Req& req, size_t& n) {
    uint8_t body[kDevHwMaxValueLen];
    uint8_t out[kDevHwMaxLen];
    size_t b = C::encodeBody(req, body, sizeof(body));
    n = b == 0 ? 0 : frameDeviceHw(devHwTag(C::kRequestId), body, b, out, sizeof(out));
    return hwToHex(out, n);
}

// Full hardware message of a command without VALUE: no body, just TAG + CR LF.
template <class C>
std::string frameEmptyHex(size_t& n) {
    uint8_t out[kDevHwMaxLen];
    n = frameDeviceHw(devHwTag(C::kRequestId), nullptr, 0, out, sizeof(out));
    return hwToHex(out, n);
}

// True when C is registered for id and declares the expected read flag.
template <class C>
bool meta(uint16_t id, bool readCmd) {
    return C::kRequestId == id && C::kReadCommand == readCmd;
}

// Pre-fills out with 0xEE, calls encodeBody with cap, returns its result; out[0] shows if it wrote.
template <class C, class Req>
size_t bodyInto(const Req& req, uint8_t* out, size_t outSize, size_t cap) {
    std::memset(out, 0xEE, outSize);
    return C::encodeBody(req, out, cap);
}
}

TEST(dev_hw_encode_matches_uart_examples) {
    size_t n = 0;
    {
        CCMessage::SetGpioRequest r;
        r.set(5, mkTiming(1, 0x0001, 0, 0x0002));
        CHECK(frameHex<SetGpioResponderCommand>(r, n) == "01 05 80 01 00 02 0D 0A");
        CHECK(n == 8);
    }
    {
        CCMessage::DacSetFreqRequest r;
        r.setFreqMHz(434);
        CHECK(frameHex<DacSetFreqResponderCommand>(r, n) == "0E 00 00 01 B2 0D 0A");
        CHECK(n == 7);
    }
    {
        CCMessage::Dac61416SetRequest r;
        r.set(0, 0, 5, 0x0800);
        CHECK(frameHex<Dac61416SetResponderCommand>(r, n) == "0F 00 00 05 08 00 0D 0A");
        CHECK(n == 8);
    }
    {
        CCMessage::Dac61416SetRequest r;
        r.set(1, 15, 0, 0x0FFF);
        CHECK(frameHex<Dac61416SetResponderCommand>(r, n) == "0F 01 0F 00 0F FF 0D 0A");
        CHECK(n == 8);
    }
    {
        CCMessage::Adl4355SetRequest r;
        r.set(1, -5, 3);
        CHECK(frameHex<Adl4355SetResponderCommand>(r, n) == "11 01 FB 03 0D 0A");
        CHECK(n == 6);
    }
    {
        CCMessage::ManualGpioMaskRequest r;
        r.set(0xFFFFFFFFu, 0, 0);
        CHECK(frameHex<ManualGpioMaskResponderCommand>(r, n) == "07 FF FF FF FF 00 00 00 00 00 00 00 00 0D 0A");
        CHECK(n == 15);
    }
    {
        CCMessage::SetGpioCmdRequest r;
        r.set(0, 0x00001000u);
        CHECK(frameHex<SetGpioCmdResponderCommand>(r, n) == "0A 00 00 00 10 00 0D 0A");
        CHECK(n == 8);
    }
    {
        CCMessage::ManualTestGpioRequest r;
        r.setFlag(1);
        CHECK(frameHex<ManualTestGpioResponderCommand>(r, n) == "06 01 0D 0A");
        CHECK(n == 4);
    }
    // The eight commands without VALUE: TAG + CR LF.
    CHECK(frameEmptyHex<SaveGpioResponderCommand>(n) == "02 0D 0A");
    CHECK(n == 3);
    CHECK(frameEmptyHex<ReadGpioResponderCommand>(n) == "03 0D 0A");
    CHECK(frameEmptyHex<ClearGpioResponderCommand>(n) == "04 0D 0A");
    CHECK(frameEmptyHex<GpioReloadResponderCommand>(n) == "05 0D 0A");
    CHECK(n == 3);
    CHECK(frameEmptyHex<ResetSystemResponderCommand>(n) == "09 0D 0A");
    CHECK(frameEmptyHex<ReadFlashIdResponderCommand>(n) == "0B 0D 0A");
    CHECK(frameEmptyHex<ReadRdacResponderCommand>(n) == "0C 0D 0A");
    CHECK(frameEmptyHex<ReadMax2871ResponderCommand>(n) == "0D 0D 0A");
    CHECK(n == 3);
}

TEST(dev_hw_encode_bit_edges_and_rejects) {
    size_t n = 0;
    uint8_t out[16];
    // Largest and smallest legal timing: the only place where bits are really packed.
    {
        CCMessage::SetGpioRequest r;
        r.set(99, mkTiming(1, 0x7FFF, 1, 0x7FFF));
        CHECK(frameHex<SetGpioResponderCommand>(r, n) == "01 63 FF FF FF FF 0D 0A");
        CHECK(n == 8);
    }
    {
        CCMessage::SetGpioRequest r;
        r.set(0, mkTiming(0, 0, 0, 0));
        CHECK(frameHex<SetGpioResponderCommand>(r, n) == "01 00 00 00 00 00 0D 0A");
        CHECK(n == 8);
    }
    // tOn = 0x8000 would overflow into bit 31 (p_on): refused at encodeBody, nothing written.
    {
        CCMessage::SetGpioRequest r;
        r.set(5, mkTiming(0, 0x8000, 0, 0));
        CHECK(bodyInto<SetGpioResponderCommand>(r, out, sizeof(out), sizeof(out)) == 0);
        CHECK(out[0] == 0xEE);
        CHECK(hwToHex(out, 0).empty());
    }
    // tOff = 0x8000 would overflow into bit 15 (p_off); pOn = 2 / pOff = 2 would overflow the field.
    {
        CCMessage::SetGpioRequest r;
        r.set(5, mkTiming(0, 0, 0, 0x8000));
        CHECK(bodyInto<SetGpioResponderCommand>(r, out, sizeof(out), sizeof(out)) == 0);
        CHECK(out[0] == 0xEE);
    }
    {
        CCMessage::SetGpioRequest r;
        r.set(5, mkTiming(2, 0, 0, 0));
        CHECK(bodyInto<SetGpioResponderCommand>(r, out, sizeof(out), sizeof(out)) == 0);
        CHECK(out[0] == 0xEE);
    }
    {
        CCMessage::SetGpioRequest r;
        r.set(5, mkTiming(0, 0, 2, 0));
        CHECK(bodyInto<SetGpioResponderCommand>(r, out, sizeof(out), sizeof(out)) == 0);
        CHECK(out[0] == 0xEE);
    }
    // Index out of range (> 99) is refused too.
    {
        CCMessage::SetGpioRequest r;
        r.set(100, mkTiming(0, 0, 0, 0));
        CHECK(bodyInto<SetGpioResponderCommand>(r, out, sizeof(out), sizeof(out)) == 0);
        CHECK(out[0] == 0xEE);
    }
    // Another command's isValid is checked by its own encodeBody: DAC61416 device 2 does not exist.
    {
        CCMessage::Dac61416SetRequest r;
        r.set(2, 0, 0, 0);
        CHECK(bodyInto<Dac61416SetResponderCommand>(r, out, sizeof(out), sizeof(out)) == 0);
        CHECK(out[0] == 0xEE);
    }
    // encodeBody capacity: SET_GPIO body is 5 bytes (index + word); cap 4 refused, cap 5 accepted.
    {
        CCMessage::SetGpioRequest r;
        r.set(5, mkTiming(1, 0x0001, 0, 0x0002));
        CHECK(bodyInto<SetGpioResponderCommand>(r, out, sizeof(out), 4) == 0);
        CHECK(out[0] == 0xEE);
        CHECK(bodyInto<SetGpioResponderCommand>(r, out, sizeof(out), 5) == 5);
        CHECK(hwToHex(out, 5) == "05 80 01 00 02");
        // out == nullptr is refused as well.
        CHECK(SetGpioResponderCommand::encodeBody(r, nullptr, 16) == 0);
    }
    // frameDeviceHw capacity: the 5-byte body needs 1 + 5 + 2 = 8 bytes; cap 7 refused, cap 8 accepted.
    {
        const uint8_t body[5] = {0x05, 0x80, 0x01, 0x00, 0x02};
        std::memset(out, 0xEE, sizeof(out));
        CHECK(frameDeviceHw(0x01, body, 5, out, 7) == 0);
        CHECK(out[0] == 0xEE);
        CHECK(frameDeviceHw(0x01, body, 5, out, 8) == 8);
        CHECK(hwToHex(out, 8) == "01 05 80 01 00 02 0D 0A");
        // value == nullptr with valueLen > 0, and out == nullptr, are refused.
        CHECK(frameDeviceHw(0x01, nullptr, 5, out, sizeof(out)) == 0);
        CHECK(frameDeviceHw(0x01, body, 5, nullptr, 16) == 0);
        // valueLen 13 is above kDevHwMaxValueLen (12): refused even with a roomy buffer.
        uint8_t big[13] = {0};
        uint8_t room[32];
        std::memset(room, 0xEE, sizeof(room));
        CHECK(frameDeviceHw(0x07, big, 13, room, sizeof(room)) == 0);
        CHECK(room[0] == 0xEE);
        // valueLen 12 is the largest legal value.
        CHECK(frameDeviceHw(0x07, big, 12, room, sizeof(room)) == 15);
    }
    // Each command declares its own id and whether it is a read command (G14: reads reply STATUS 1).
    CHECK(meta<SetGpioResponderCommand>(0x1101, false));
    CHECK(meta<SaveGpioResponderCommand>(0x1102, false));
    CHECK(meta<ReadGpioResponderCommand>(0x1103, true));
    CHECK(meta<ClearGpioResponderCommand>(0x1104, false));
    CHECK(meta<GpioReloadResponderCommand>(0x1105, false));
    CHECK(meta<ManualTestGpioResponderCommand>(0x1106, false));
    CHECK(meta<ManualGpioMaskResponderCommand>(0x1107, false));
    CHECK(meta<ResetSystemResponderCommand>(0x1109, false));
    CHECK(meta<SetGpioCmdResponderCommand>(0x110A, false));
    CHECK(meta<ReadFlashIdResponderCommand>(0x110B, true));
    CHECK(meta<ReadRdacResponderCommand>(0x110C, true));
    CHECK(meta<ReadMax2871ResponderCommand>(0x110D, true));
    CHECK(meta<DacSetFreqResponderCommand>(0x110E, false));
    CHECK(meta<Dac61416SetResponderCommand>(0x110F, false));
    CHECK(meta<Adl4355SetResponderCommand>(0x1111, false));
    // kValueLen of the seven commands with VALUE matches the body encodeBody writes.
    CHECK(SetGpioResponderCommand::kValueLen == 5);
    CHECK(ManualTestGpioResponderCommand::kValueLen == 1);
    CHECK(ManualGpioMaskResponderCommand::kValueLen == 12);
    CHECK(SetGpioCmdResponderCommand::kValueLen == 5);
    CHECK(DacSetFreqResponderCommand::kValueLen == 4);
    CHECK(Dac61416SetResponderCommand::kValueLen == 5);
    CHECK(Adl4355SetResponderCommand::kValueLen == 3);
}

namespace {
// One reply as seen by the client command, copied on the worker thread.
struct SeenReply {
    uint64_t tid = 0;
    uint16_t msgId = 0;
    uint16_t length = 0;
    int status = -1;
};

struct ReplyLog {
    std::mutex mtx;
    std::vector<uint64_t> sentTids;   // from ctx.sendRequest, in the order SET ok, SET bad, READ ID
    std::vector<SeenReply> seen;
    size_t seenCount() {
        std::lock_guard<std::mutex> g(mtx);
        return seen.size();
    }
};
}

TEST(dev_responder_replies_over_udp) {
    // Declared before the sessions: hooks run on the worker thread and use them.
    ReplyLog log;
    DevRouterSession router;
    WorkerSession session(1);
    CCMessaging::registerDeviceMessages();
    CCMessaging::registerDeviceResponders();
    uint32_t server = CCMessaging::MessageRouter::openUdp("127.0.0.1", testPort(39084));
    uint32_t client = CCMessaging::MessageRouter::openUdp("127.0.0.1", testPort(39083));
    REQUIRE(server != 0);
    REQUIRE(client != 0);
    const CCPeer::PeerPtr to = CCMessaging::MessageRouter::udpPeer(client, "127.0.0.1", testPort(39084));

    auto probe = std::make_shared<Probe>();
    // `to` by value: it is declared after the worker session, so a late hook must not see a dead reference.
    probe->startHook = [&log, to](CCWorker::Context& ctx, const CCMessage::IMessage*) {
        auto good = std::make_unique<CCMessage::SetGpioRequest>();
        good->set(5, mkTiming(1, 0x0001, 0, 0x0002));
        uint64_t t1 = ctx.sendRequest(std::move(good), to, 2000);

        auto bad = std::make_unique<CCMessage::SetGpioRequest>();
        bad->set(100, mkTiming(0, 0, 0, 0));   // index out of range
        uint64_t t2 = ctx.sendRequest(std::move(bad), to, 2000);

        auto readId = std::make_unique<CCMessage::DeviceEmptyRequest>(MSG_READ_FLASH_ID);
        uint64_t t3 = ctx.sendRequest(std::move(readId), to, 2000);

        std::lock_guard<std::mutex> g(log.mtx);
        log.sentTids = {t1, t2, t3};
        return CMD_CONTINUE;
    };
    probe->msgHook = [&log](CCWorker::Context&, const CCMessage::IMessage& msg) {
        SeenReply s;
        if (const auto* ip = dynamic_cast<const CCMessage::IIPBaseMessage*>(&msg)) {
            s.tid = ip->getTID();
            s.msgId = ip->getMsgID();
            s.length = ip->getMsgLen();
        }
        if (const auto* rep = dynamic_cast<const CCMessage::DeviceReply*>(&msg)) s.status = rep->status();
        std::lock_guard<std::mutex> g(log.mtx);
        log.seen.push_back(s);
        return log.seen.size() >= 3 ? CMD_STOP : CMD_CONTINUE;
    };
    CCWorker::WorkerManagement::create<ProbeCmd>(nullptr, probe, CMD_CONTINUE, CMD_CONTINUE);
    REQUIRE(waitUntil([&] { return log.seenCount() >= 3; }, 2000));

    std::lock_guard<std::mutex> g(log.mtx);
    REQUIRE(log.sentTids.size() == 3);
    REQUIRE(log.seen.size() == 3);
    for (uint64_t t : log.sentTids) CHECK(t != 0);
    auto byTid = [&](uint64_t tid) -> const SeenReply* {
        for (const auto& s : log.seen) if (s.tid == tid) return &s;
        return nullptr;
    };
    const SeenReply* a = byTid(log.sentTids[0]);
    const SeenReply* b = byTid(log.sentTids[1]);
    const SeenReply* c = byTid(log.sentTids[2]);
    REQUIRE(a != nullptr);
    REQUIRE(b != nullptr);
    REQUIRE(c != nullptr);
    // (a) valid SET_GPIO: STATUS 0.
    CHECK(a->msgId == 0x2101);
    CHECK(a->status == 0);
    CHECK(a->length == 1);
    // (b) SET_GPIO with index 100: STATUS 1 (FAIL).
    CHECK(b->msgId == 0x2101);
    CHECK(b->status == 1);
    CHECK(b->length == 1);
    // (c) READ_S25FL064L_ID has no hardware yet: STATUS 1 and no data (G14 a).
    CHECK(c->msgId == 0x210B);
    CHECK(c->status == 1);
    CHECK(c->length == 1);
}
