#include "testlib.h"
#include "test_helpers.h"

#include <arpa/inet.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <unistd.h>

#include <atomic>
#include <chrono>
#include <cstdint>
#include <cstring>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include "transport/IEndpoint.h"

// Step 7 transport: UdpEndpoint and FifoEndpoint.
// UDP ports 39021-39049; FIFO files from testFifoPath(), in this process's scratch directory.

namespace {
struct Rx {
    std::mutex mtx;
    std::vector<std::vector<uint8_t>> packets;
    std::vector<uint64_t> from;
    std::atomic<int> count{0};

    CCTransport::RxCallback cb() {
        return [this](const uint8_t* buf, int len, uint64_t addr) {
            std::lock_guard<std::mutex> g(mtx);
            packets.emplace_back(buf, buf + len);
            from.push_back(addr);
            count++;
        };
    }
};

void noRx(const uint8_t*, int, uint64_t) {}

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

bool pathExists(const std::string& p) {
    struct stat st;
    return stat(p.c_str(), &st) == 0;
}

long long elapsedMs(std::chrono::steady_clock::time_point start) {
    return std::chrono::duration_cast<std::chrono::milliseconds>(
        std::chrono::steady_clock::now() - start).count();
}

void sleepMs(int ms) { std::this_thread::sleep_for(std::chrono::milliseconds(ms)); }
}

TEST(udp_send_and_receive) {
    Rx rx;   // declared first: outlives the endpoints that call into it
    auto a = CCTransport::createUdpEndpoint("127.0.0.1", testPort(39021));
    auto b = CCTransport::createUdpEndpoint("127.0.0.1", testPort(39022));
    REQUIRE(a && b);
    CHECK(std::string(a->kind()) == "udp");
    REQUIRE(a->open(noRx));
    REQUIRE(b->open(rx.cb()));
    CHECK(a->open(noRx) == false);   // already open

    uint8_t msg[12];
    for (int i = 0; i < 12; ++i) msg[i] = static_cast<uint8_t>(i + 1);
    CHECK(a->sendTo(msg, 12, CCTransport::udpAddress("127.0.0.1", testPort(39022))) == 12);
    REQUIRE(waitUntil([&] { return rx.count.load() >= 1; }, 2000));
    std::lock_guard<std::mutex> g(rx.mtx);
    REQUIRE(rx.packets[0].size() == 12);
    CHECK(memcmp(rx.packets[0].data(), msg, 12) == 0);
    CHECK(rx.from[0] == CCTransport::udpAddress("127.0.0.1", testPort(39021)));
    CHECK(CCTransport::udpAddress("not-an-ip", 1) == 0);
}

TEST(udp_open_fails_on_busy_port_without_abort) {
    auto a = CCTransport::createUdpEndpoint("127.0.0.1", testPort(39023));
    auto b = CCTransport::createUdpEndpoint("127.0.0.1", testPort(39023));
    REQUIRE(a->open(noRx));
    CHECK(b->open(noRx) == false);
    b->close();
    auto bad = CCTransport::createUdpEndpoint("not-an-ip", testPort(39023));
    CHECK(bad->open(noRx) == false);
}

TEST(udp_close_stops_callbacks_and_joins) {
    Rx rx;
    auto ep = CCTransport::createUdpEndpoint("127.0.0.1", testPort(39024));
    REQUIRE(ep->open(rx.cb()));
    uint8_t msg[8] = {1, 2, 3, 4, 5, 6, 7, 8};
    REQUIRE(sendRawUdp(testPort(39024), msg, 8) == 8);
    REQUIRE(waitUntil([&] { return rx.count.load() == 1; }, 2000));

    auto start = std::chrono::steady_clock::now();
    ep->close();
    CHECK(elapsedMs(start) < 500);
    for (int i = 0; i < 3; ++i) sendRawUdp(testPort(39024), msg, 8);
    sleepMs(100);
    CHECK(rx.count.load() == 1);
    CHECK(ep->sendTo(msg, 8, CCTransport::udpAddress("127.0.0.1", testPort(39024))) < 0);
    ep->close();   // idempotent
    CHECK(ep->open(rx.cb()) == false);   // an endpoint is opened at most once
}

TEST(udp_oversized_dropped) {
    Rx rx;
    auto rxEp = CCTransport::createUdpEndpoint("127.0.0.1", testPort(39025));
    auto txEp = CCTransport::createUdpEndpoint("127.0.0.1", testPort(39026));
    REQUIRE(rxEp->open(rx.cb()));
    REQUIRE(txEp->open(noRx));
    std::vector<uint8_t> big(2200, 0x5A);
    CHECK(txEp->sendTo(big.data(), CCTransport::kMaxPayload + 1, CCTransport::udpAddress("127.0.0.1", testPort(39025))) == -1);
    CHECK(sendRawUdp(testPort(39025), big.data(), 2200) == 2200);
    uint8_t marker[3] = {7, 7, 7};
    CHECK(sendRawUdp(testPort(39025), marker, 3) == 3);   // queued after the oversized one
    REQUIRE(waitUntil([&] { return rx.count.load() >= 1; }, 2000));
    sleepMs(20);
    std::lock_guard<std::mutex> g(rx.mtx);
    REQUIRE(rx.packets.size() == 1);
    CHECK(rx.packets[0].size() == 3);
}

TEST(udp_close_from_callback_does_not_deadlock) {
    std::atomic<int> calls{0};
    std::atomic<bool> closed{false};
    auto ep = CCTransport::createUdpEndpoint("127.0.0.1", testPort(39027));
    CCTransport::IEndpoint* raw = ep.get();
    REQUIRE(ep->open([&](const uint8_t*, int, uint64_t) {
        calls++;
        raw->close();       // on the receive thread: marks the stop, does not join
        closed = true;
    }));
    uint8_t msg[4] = {1, 2, 3, 4};
    REQUIRE(sendRawUdp(testPort(39027), msg, 4) == 4);
    REQUIRE(waitUntil([&] { return closed.load(); }, 2000));
    sendRawUdp(testPort(39027), msg, 4);
    sleepMs(50);
    CHECK(calls.load() == 1);
    auto start = std::chrono::steady_clock::now();
    ep.reset();   // joins the receive thread, which has already left its loop
    CHECK(elapsedMs(start) < 500);
}

TEST(udp_many_endpoints) {
    constexpr int kCount = 20;
    std::atomic<int> hits[kCount];
    std::vector<std::unique_ptr<CCTransport::IEndpoint>> eps;
    for (int i = 0; i < kCount; ++i) {
        hits[i] = 0;
        eps.push_back(CCTransport::createUdpEndpoint("127.0.0.1", static_cast<uint16_t>(testPort(39030) + i)));
        std::atomic<int>* h = &hits[i];
        REQUIRE(eps.back()->open([h](const uint8_t*, int, uint64_t) { (*h)++; }));
    }
    uint8_t msg[4] = {9, 9, 9, 9};
    for (int i = 0; i < kCount; ++i) CHECK(sendRawUdp(static_cast<uint16_t>(testPort(39030) + i), msg, 4) == 4);
    CHECK(waitUntil([&] {
        for (int i = 0; i < kCount; ++i)
            if (hits[i].load() < 1) return false;
        return true;
    }, 2000));
    eps.clear();   // closes and joins all 20 receive threads
}

TEST(fifo_send_and_receive_with_sender_address) {
    std::string pathA = testFifoPath("fifo_a");
    std::string pathB = testFifoPath("fifo_b");
    Rx rxA;
    std::atomic<uint64_t> bFrom{0};
    auto a = CCTransport::createFifoEndpoint(pathA);
    auto b = CCTransport::createFifoEndpoint(pathB);
    CHECK(std::string(a->kind()) == "fifo");
    CCTransport::IEndpoint* rawB = b.get();
    REQUIRE(a->open(rxA.cb()));
    REQUIRE(b->open([&](const uint8_t* buf, int len, uint64_t from) {
        bFrom = from;
        // Answer from the receive callback to whoever sent it.
        std::vector<uint8_t> reply(buf, buf + len);
        reply.push_back('!');
        rawB->sendTo(reply.data(), static_cast<int>(reply.size()), from);
    }));

    const uint8_t hello[5] = {'h', 'e', 'l', 'l', 'o'};
    CHECK(a->sendTo(hello, 5, CCTransport::fifoAddress(pathB)) == 5);
    REQUIRE(waitUntil([&] { return rxA.count.load() >= 1; }, 2000));
    CHECK(bFrom.load() == CCTransport::fifoAddress(pathA));
    CHECK(CCTransport::fifoAddress(pathA) != 0);
    CHECK(CCTransport::fifoAddress(pathA) != CCTransport::fifoAddress(pathB));
    CHECK(CCTransport::fifoPath(CCTransport::fifoAddress(pathA)) == pathA);
    std::lock_guard<std::mutex> g(rxA.mtx);
    REQUIRE(rxA.packets[0].size() == 6);
    CHECK(memcmp(rxA.packets[0].data(), "hello!", 6) == 0);
    CHECK(rxA.from[0] == CCTransport::fifoAddress(pathB));
}

TEST(fifo_send_without_reader_fails) {
    std::string path = testFifoPath("fifo_c");
    auto ep = CCTransport::createFifoEndpoint(path);
    REQUIRE(ep->open(noRx));
    uint8_t msg[4] = {1, 2, 3, 4};
    CHECK(ep->sendTo(msg, 4, CCTransport::fifoAddress("/tmp/ccplatform-khong-ton-tai")) == -1);
    CHECK(ep->sendTo(msg, 4, 0) == -1);
    CHECK(ep->sendTo(msg, 4, 0xFFFFFFFFull) == -1);   // never registered
    // A FIFO that exists but has nobody reading it.
    std::string orphan = testFifoPath("fifo_orphan");
    REQUIRE(mkfifo(orphan.c_str(), 0600) == 0);
    CHECK(ep->sendTo(msg, 4, CCTransport::fifoAddress(orphan)) == -1);
    unlink(orphan.c_str());
    std::vector<uint8_t> big(CCTransport::kMaxPayload + 1, 1);
    CHECK(ep->sendTo(big.data(), CCTransport::kMaxPayload + 1, CCTransport::fifoAddress(path)) == -1);
}

TEST(fifo_many_frames_in_order) {
    std::string pathA = testFifoPath("fifo_order_a");
    std::string pathB = testFifoPath("fifo_order_b");
    Rx rx;
    auto a = CCTransport::createFifoEndpoint(pathA);
    auto b = CCTransport::createFifoEndpoint(pathB);
    REQUIRE(a->open(noRx));
    REQUIRE(b->open(rx.cb()));
    uint64_t to = CCTransport::fifoAddress(pathB);
    for (uint32_t i = 0; i < 200; ++i) {
        uint8_t buf[4];
        memcpy(buf, &i, 4);
        CHECK(a->sendTo(buf, 4, to) == 4);
    }
    REQUIRE(waitUntil([&] { return rx.count.load() >= 200; }, 2000));
    std::lock_guard<std::mutex> g(rx.mtx);
    REQUIRE(rx.packets.size() == 200);
    for (uint32_t i = 0; i < 200; ++i) {
        uint32_t v = 0;
        REQUIRE(rx.packets[i].size() == 4);
        memcpy(&v, rx.packets[i].data(), 4);
        CHECK(v == i);
    }
}

TEST(fifo_close_unlinks_and_stops) {
    std::string pathA = testFifoPath("fifo_close_a");
    std::string pathB = testFifoPath("fifo_close_b");
    Rx rx;
    auto a = CCTransport::createFifoEndpoint(pathA);
    auto b = CCTransport::createFifoEndpoint(pathB);
    REQUIRE(a->open(noRx));
    REQUIRE(b->open(rx.cb()));
    REQUIRE(pathExists(pathB));
    uint8_t msg[2] = {1, 2};
    uint64_t to = CCTransport::fifoAddress(pathB);
    CHECK(a->sendTo(msg, 2, to) == 2);
    REQUIRE(waitUntil([&] { return rx.count.load() == 1; }, 2000));
    auto start = std::chrono::steady_clock::now();
    b->close();
    CHECK(elapsedMs(start) < 500);
    CHECK(!pathExists(pathB));
    CHECK(a->sendTo(msg, 2, to) == -1);
    sleepMs(50);
    CHECK(rx.count.load() == 1);
    b->close();   // idempotent
}

TEST(fifo_rejects_regular_file_path) {
    std::string path = testFifoPath("fifo_regular");
    int fd = open(path.c_str(), O_CREAT | O_WRONLY, 0600);
    REQUIRE(fd >= 0);
    close(fd);
    auto ep = CCTransport::createFifoEndpoint(path);
    CHECK(ep->open(noRx) == false);
    ep->close();
    CHECK(pathExists(path));   // not ours: never unlinked
    unlink(path.c_str());
    auto tooLong = CCTransport::createFifoEndpoint(testFifoPath("x") + std::string(300, 'x'));
    CHECK(tooLong->open(noRx) == false);
}

TEST(fifo_corrupt_frame_resyncs) {
    std::string pathA = testFifoPath("fifo_bad_a");
    std::string pathB = testFifoPath("fifo_bad_b");
    Rx rx;
    auto a = CCTransport::createFifoEndpoint(pathA);
    auto b = CCTransport::createFifoEndpoint(pathB);
    REQUIRE(a->open(noRx));
    REQUIRE(b->open(rx.cb()));
    // frameLen 1 (< 2) is corrupt: the receiver drops what it has buffered.
    int fd = open(pathB.c_str(), O_WRONLY | O_NONBLOCK);
    REQUIRE(fd >= 0);
    const uint8_t junk[3] = {0x00, 0x01, 0xAA};
    CHECK(write(fd, junk, 3) == 3);
    close(fd);
    // A valid frame read together with the junk is dropped as well, so keep sending.
    uint8_t msg[3] = {'o', 'k', '!'};
    uint64_t to = CCTransport::fifoAddress(pathB);
    CHECK(waitUntil([&] {
        a->sendTo(msg, 3, to);
        sleepMs(10);
        return rx.count.load() >= 1;
    }, 2000));
    std::lock_guard<std::mutex> g(rx.mtx);
    REQUIRE(!rx.packets.empty());
    CHECK(rx.packets[0].size() == 3);
    CHECK(rx.from[0] == CCTransport::fifoAddress(pathA));
}

TEST(fifo_second_reader_on_same_path_fails) {
    std::string path = testFifoPath("fifo_busy");
    std::string pathS = testFifoPath("fifo_busy_sender");
    Rx rx;
    auto a = CCTransport::createFifoEndpoint(path);
    auto b = CCTransport::createFifoEndpoint(path);
    auto sender = CCTransport::createFifoEndpoint(pathS);
    REQUIRE(a->open(rx.cb()));
    REQUIRE(sender->open(noRx));
    CHECK(b->open(noRx) == false);   // a already reads it: like a busy UDP port
    b.reset();
    CHECK(pathExists(path));          // b did not create it, so it did not unlink it
    uint8_t msg[2] = {7, 8};
    CHECK(sender->sendTo(msg, 2, CCTransport::fifoAddress(path)) == 2);
    REQUIRE(waitUntil([&] { return rx.count.load() == 1; }, 2000));
}

TEST(fifo_reuses_stale_fifo_without_reader) {
    std::string path = testFifoPath("fifo_stale");
    REQUIRE(mkfifo(path.c_str(), 0600) == 0);   // left behind by a crash: nobody reads it
    auto ep = CCTransport::createFifoEndpoint(path);
    CHECK(ep->open(noRx));
    ep->close();
    CHECK(pathExists(path));   // not created by ep: not unlinked
    unlink(path.c_str());
}

TEST(fifo_rejects_symlink_and_open_mode) {
    std::string target = testFifoPath("fifo_link_target");
    std::string link = testFifoPath("fifo_link");
    REQUIRE(mkfifo(target.c_str(), 0600) == 0);
    REQUIRE(symlink(target.c_str(), link.c_str()) == 0);
    auto viaLink = CCTransport::createFifoEndpoint(link);
    CHECK(viaLink->open(noRx) == false);
    unlink(link.c_str());
    REQUIRE(chmod(target.c_str(), 0666) == 0);   // other users could read or inject
    auto wide = CCTransport::createFifoEndpoint(target);
    CHECK(wide->open(noRx) == false);
    unlink(target.c_str());
}

TEST(fifo_max_payload_round_trip) {
    std::string pathA = testFifoPath("fifo_max_a");
    std::string pathB = testFifoPath("fifo_max_b");
    Rx rx;
    auto a = CCTransport::createFifoEndpoint(pathA);
    auto b = CCTransport::createFifoEndpoint(pathB);
    REQUIRE(a->open(noRx));
    REQUIRE(b->open(rx.cb()));
    std::vector<uint8_t> big(CCTransport::kMaxPayload, 0x5A);
    big.back() = 0x01;
    CHECK(a->sendTo(big.data(), static_cast<int>(big.size()), CCTransport::fifoAddress(pathB))
          == static_cast<int>(big.size()));
    REQUIRE(waitUntil([&] { return rx.count.load() == 1; }, 2000));
    std::lock_guard<std::mutex> g(rx.mtx);
    CHECK(rx.packets[0] == big);
}

TEST(udp_max_payload_round_trip) {
    Rx rx;
    auto a = CCTransport::createUdpEndpoint("127.0.0.1", testPort(39065));
    auto b = CCTransport::createUdpEndpoint("127.0.0.1", testPort(39066));
    REQUIRE(a->open(noRx));
    REQUIRE(b->open(rx.cb()));
    std::vector<uint8_t> big(CCTransport::kMaxPayload, 0xA5);
    big.back() = 0x02;
    CHECK(a->sendTo(big.data(), static_cast<int>(big.size()), CCTransport::udpAddress("127.0.0.1", testPort(39066)))
          == static_cast<int>(big.size()));
    REQUIRE(waitUntil([&] { return rx.count.load() == 1; }, 2000));
    std::lock_guard<std::mutex> g(rx.mtx);
    CHECK(rx.packets[0] == big);
}
