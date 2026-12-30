// Step 2 client commands SetGpioCommand and ReadFlashIdCommand against the server simulator (D9-D11).
// LLD: docs/LLD-ban-tin-thiet-bi-step2.md section 7. Ports: client 39081, simulated server 39082.
#include "testlib.h"
#include "test_helpers.h"

#include <atomic>
#include <chrono>
#include <cstdint>
#include <mutex>
#include <vector>

#include "device_sim.h"
#include "command/DeviceCommandTypes.h"
#include "command/ReadFlashIdCommand.h"
#include "command/SetGpioCommand.h"
#include "message/DeviceRequests.h"
#include "messaging/MessageRouter.h"

using CCCommand::DeviceResult;

namespace {
CCMessage::GpioTiming mkTiming(uint8_t pOn, uint16_t tOn, uint8_t pOff, uint16_t tOff) {
    CCMessage::GpioTiming t;
    t.pOn = pOn;
    t.tOn = tOn;
    t.pOff = pOff;
    t.tOff = tOff;
    return t;
}

// What the callbacks saw. Written on the worker thread, read by the test thread.
struct DoneLog {
    std::mutex mtx;
    std::vector<DeviceResult> results;
    std::vector<CCCommand::FlashId> ids;
    void add(DeviceResult r) {
        std::lock_guard<std::mutex> g(mtx);
        results.push_back(r);
    }
    void add(DeviceResult r, const CCCommand::FlashId& id) {
        std::lock_guard<std::mutex> g(mtx);
        ids.push_back(id);
        results.push_back(r);   // last: the test waits on results.size()
    }
    size_t count() {
        std::lock_guard<std::mutex> g(mtx);
        return results.size();
    }
    DeviceResult at(size_t i) {
        std::lock_guard<std::mutex> g(mtx);
        return results.at(i);
    }
    CCCommand::FlashId idAt(size_t i) {
        std::lock_guard<std::mutex> g(mtx);
        return ids.at(i);
    }
};

const char* kLoop = "127.0.0.1";
const uint16_t kClientPort = testPort(39081);
const uint16_t kServerPort = testPort(39082);
}

TEST(dev_set_gpio_command_ok_and_fail) {
    // Declared before the router/worker sessions: callbacks run on other threads and use them.
    DeviceSim sim;
    DoneLog log;
    DevRouterSession router;
    WorkerSession session(1);
    REQUIRE(sim.start(kServerPort));
    uint32_t client = CCMessaging::MessageRouter::openUdp(kLoop, kClientPort);
    REQUIRE(client != 0);
    const CCPeer::PeerPtr to = CCMessaging::MessageRouter::udpPeer(client, kLoop, kServerPort);
    CCCommand::SetGpioCommand::ResultCallback done = [&log](DeviceResult r) { log.add(r); };

    // 1st call: the server answers STATUS 0.
    sim.replyStatus = 0;
    CCCommand::SetGpioCommand::create(to, static_cast<uint8_t>(5), mkTiming(1, 0x0001, 0, 0x0002), done);
    REQUIRE(waitUntil([&] { return log.count() >= 1; }, 2000));
    CHECK(log.at(0) == DeviceResult::Ok);
    CHECK(sim.received.load() == 1);
    CHECK(sim.gotIndex.load() == 5);
    CHECK(sim.gotPOn.load() == 1);
    CHECK(sim.gotTOn.load() == 0x0001);
    CHECK(sim.gotPOff.load() == 0);
    CHECK(sim.gotTOff.load() == 0x0002);
    uint64_t firstTid = sim.lastReqTid.load();
    CHECK(firstTid != 0);   // a reply with another TID would not reach the command: callback(Ok) proves same TID

    // 2nd call: the server answers STATUS 1.
    sim.replyStatus = 1;
    CCCommand::SetGpioCommand::create(to, static_cast<uint8_t>(7), mkTiming(0, 0x7FFF, 1, 0x0100), done);
    REQUIRE(waitUntil([&] { return log.count() >= 2; }, 2000));
    CHECK(log.at(1) == DeviceResult::DeviceFail);
    CHECK(sim.received.load() == 2);
    CHECK(sim.gotIndex.load() == 7);
    CHECK(sim.gotPOn.load() == 0);
    CHECK(sim.gotTOn.load() == 0x7FFF);
    CHECK(sim.gotPOff.load() == 1);
    CHECK(sim.gotTOff.load() == 0x0100);
    CHECK(sim.lastReqTid.load() != firstTid);

    // The callback runs exactly once per command: no late extra call.
    CHECK(log.count() == 2);
}

TEST(dev_read_flash_id_command_and_timeout) {
    DeviceSim sim;
    DoneLog log;
    DevRouterSession router;
    WorkerSession session(1);
    REQUIRE(sim.start(kServerPort));
    uint32_t client = CCMessaging::MessageRouter::openUdp(kLoop, kClientPort);
    REQUIRE(client != 0);
    const CCPeer::PeerPtr to = CCMessaging::MessageRouter::udpPeer(client, kLoop, kServerPort);
    CCCommand::ReadFlashIdCommand::ResultCallback done =
        [&log](DeviceResult r, const CCCommand::FlashId& id) { log.add(r, id); };

    // The server answers with the example ID of the UART doc.
    sim.flashMfg = 0x0001;
    sim.flashType = 0x0060;
    sim.flashCap = 0x0017;
    CCCommand::ReadFlashIdCommand::create(to, done, static_cast<uint64_t>(1000));
    REQUIRE(waitUntil([&] { return log.count() >= 1; }, 2000));
    CHECK(log.at(0) == DeviceResult::Ok);
    CCCommand::FlashId id = log.idAt(0);
    CHECK(id.mfgId == 0x0001);
    CHECK(id.memType == 0x0060);
    CHECK(id.memCapacity == 0x0017);

    // The server stays silent: Timeout within about a second, FlashId left empty.
    sim.silent = true;
    auto t0 = std::chrono::steady_clock::now();
    CCCommand::ReadFlashIdCommand::create(to, done, static_cast<uint64_t>(200));
    REQUIRE(waitUntil([&] { return log.count() >= 2; }, 2000));
    auto elapsedMs = std::chrono::duration_cast<std::chrono::milliseconds>(
        std::chrono::steady_clock::now() - t0).count();
    CHECK(log.at(1) == DeviceResult::Timeout);
    CHECK(elapsedMs <= 1500);
    CCCommand::FlashId empty = log.idAt(1);
    CHECK(empty.mfgId == 0);
    CHECK(empty.memType == 0);
    CHECK(empty.memCapacity == 0);
    CHECK(sim.received.load() == 2);   // the silent server did see the request
    CHECK(log.count() == 2);
}

TEST(dev_command_invalid_argument_not_sent) {
    DeviceSim sim;
    DoneLog log;
    DevRouterSession router;
    WorkerSession session(1);
    REQUIRE(sim.start(kServerPort));
    uint32_t client = CCMessaging::MessageRouter::openUdp(kLoop, kClientPort);
    REQUIRE(client != 0);
    const CCPeer::PeerPtr to = CCMessaging::MessageRouter::udpPeer(client, kLoop, kServerPort);
    CCCommand::SetGpioCommand::ResultCallback done = [&log](DeviceResult r) { log.add(r); };

    // index 100 is out of range.
    CCCommand::SetGpioCommand::create(to, static_cast<uint8_t>(100), mkTiming(0, 0, 0, 0), done);
    REQUIRE(waitUntil([&] { return log.count() >= 1; }, 2000));
    CHECK(log.at(0) == DeviceResult::InvalidArgument);

    // tOn = 0x8000 would spill into the p_on bit of the hardware word.
    CCCommand::SetGpioCommand::create(to, static_cast<uint8_t>(5), mkTiming(0, 0x8000, 0, 0), done);
    REQUIRE(waitUntil([&] { return log.count() >= 2; }, 2000));
    CHECK(log.at(1) == DeviceResult::InvalidArgument);

    // Control without sleeping: a valid command goes out after the two invalid ones. If either
    // invalid one had been sent, the server would have counted it before this one (loopback order).
    sim.replyStatus = 0;
    CCCommand::SetGpioCommand::create(to, static_cast<uint8_t>(5), mkTiming(0, 1, 0, 2), done);
    REQUIRE(waitUntil([&] { return log.count() >= 3; }, 2000));
    CHECK(log.at(2) == DeviceResult::Ok);
    CHECK(sim.received.load() == 1);
    CHECK(sim.gotTOn.load() == 1);
}
