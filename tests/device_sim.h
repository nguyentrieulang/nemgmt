#pragma once
// Server-side simulator for client <-> server device messages (LLD step 2, decision QD-034).
// It plays the SERVER: it receives messages with separate logical fields and answers them.
// It does NOT simulate the FPGA and does not build any hardware format.
//
// Lifetime rule (review step 1, R1): the handlers below run on the endpoint receive thread and
// capture `this`, so a DeviceSim must be declared BEFORE the DevRouterSession that opens its
// endpoint, and so must every variable a callback / hook captures by reference.
#include <atomic>
#include <cstdint>
#include <cstring>
#include <memory>
#include <vector>
#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>

#include "command/CommandTypes.h"
#include "message/DeviceMsgIds.h"
#include "message/DeviceReplies.h"
#include "message/DeviceRequests.h"
#include "messaging/DeviceMessages.h"
#include "messaging/MessageRouter.h"

// Reset + Init on construction, Reset on destruction (same idea as RouterSession in router_test.cpp).
struct DevRouterSession {
    DevRouterSession() {
        CCMessaging::MessageRouter::Reset();
        CCMessaging::MessageRouter::Init();
    }
    ~DevRouterSession() { CCMessaging::MessageRouter::Reset(); }
    DevRouterSession(const DevRouterSession&) = delete;
    DevRouterSession& operator=(const DevRouterSession&) = delete;
};

// Raw packet: MsgID and Length as given (big-endian), the rest zero, `total` bytes long.
inline std::vector<uint8_t> devRawPacket(uint16_t id, uint16_t length, size_t total) {
    std::vector<uint8_t> p(total, 0);
    p[0] = static_cast<uint8_t>(id >> 8);
    p[1] = static_cast<uint8_t>(id);
    p[2] = static_cast<uint8_t>(length >> 8);
    p[3] = static_cast<uint8_t>(length);
    return p;
}

// Raw packet whose Length is value.size() and whose VALUE is `value` (TID and SEQ zero).
inline std::vector<uint8_t> devPacket(uint16_t id, const std::vector<uint8_t>& value) {
    std::vector<uint8_t> p = devRawPacket(id, static_cast<uint16_t>(value.size()), 14 + value.size());
    for (size_t i = 0; i < value.size(); ++i) p[14 + i] = value[i];
    return p;
}

// One UDP datagram from a throw-away socket (the router has no raw-byte send path).
inline int devSendRawUdp(uint16_t port, const uint8_t* buf, int len) {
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

struct DeviceSim {
    // Configuration (any thread).
    std::atomic<int>  replyStatus{0};      // STATUS of the next replies when the request is valid
    std::atomic<bool> silent{false};       // true: count the request but never answer
    std::atomic<int>  flashMfg{0x0001};
    std::atomic<int>  flashType{0x0060};
    std::atomic<int>  flashCap{0x0017};

    // Observations. Fields are stored BEFORE `received` is incremented: a test waits on
    // `received` and then reads the fields.
    std::atomic<int>      received{0};     // requests seen by any handler
    std::atomic<int>      gotIndex{-1};
    std::atomic<int>      gotPOn{-1};
    std::atomic<int>      gotTOn{-1};
    std::atomic<int>      gotPOff{-1};
    std::atomic<int>      gotTOff{-1};
    std::atomic<uint64_t> lastReqTid{0};
    uint32_t channel = 0;                  // set by start(), read by the test thread only

    // Call after the router is Init()ed. Registers the device messages, the two handlers
    // (SET_GPIO 0x1101, READ_S25FL064L_ID 0x110B), then opens UDP on 127.0.0.1:port.
    bool start(uint16_t port) {
        CCMessaging::registerDeviceMessages();
        bool ok = CCMessaging::MessageRouter::registerHandler(
            MSG_SET_GPIO_ID,
            [this](std::unique_ptr<CCMessage::IMessage> m, CCPeer::PeerPtr from) { onSetGpio(std::move(m), from); });
        ok = CCMessaging::MessageRouter::registerHandler(
            MSG_READ_FLASH_ID,
            [this](std::unique_ptr<CCMessage::IMessage> m, CCPeer::PeerPtr from) { onReadFlashId(std::move(m), from); })
            && ok;
        if (!ok) return false;
        channel = CCMessaging::MessageRouter::openUdp("127.0.0.1", port);
        return channel != 0;
    }

private:
    // Runs on the endpoint receive thread: short, no waiting.
    void onSetGpio(std::unique_ptr<CCMessage::IMessage> m, CCPeer::PeerPtr from) {
        const auto* req = dynamic_cast<const CCMessage::SetGpioRequest*>(m.get());
        if (req == nullptr) return;
        gotIndex = req->index();
        gotPOn   = req->timing().pOn;
        gotTOn   = req->timing().tOn;
        gotPOff  = req->timing().pOff;
        gotTOff  = req->timing().tOff;
        lastReqTid = req->getTID();
        // A real server must refuse out-of-domain fields before packing them.
        uint8_t status = req->isValid() ? static_cast<uint8_t>(replyStatus.load()) : 1;
        uint64_t tid = req->getTID();
        received++;
        if (silent.load()) return;
        CCMessage::DeviceStatusReply rsp(MSG_SET_GPIO_REPLY_ID);
        rsp.setStatus(status);
        rsp.setTID(tid);
        CCMessaging::MessageRouter::send(*from, rsp);
    }

    void onReadFlashId(std::unique_ptr<CCMessage::IMessage> m, CCPeer::PeerPtr from) {
        const auto* req = dynamic_cast<const CCMessage::DeviceEmptyRequest*>(m.get());
        if (req == nullptr) return;
        uint64_t tid = req->getTID();
        lastReqTid = tid;
        uint8_t status = static_cast<uint8_t>(replyStatus.load());
        received++;
        if (silent.load()) return;
        CCMessage::ReadFlashIdReply rsp;
        rsp.set(static_cast<uint16_t>(flashMfg.load()), static_cast<uint16_t>(flashType.load()),
                static_cast<uint16_t>(flashCap.load()));
        rsp.setStatus(status);   // STATUS != 0 encodes without data (C8)
        rsp.setTID(tid);
        CCMessaging::MessageRouter::send(*from, rsp);
    }
};
