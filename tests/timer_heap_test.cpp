#include "testlib.h"
#include "worker/TimerHeap.h"

#include <chrono>
#include <cstdint>
#include <vector>

using CCWorker::TimerHeap;

namespace {
using Clock = TimerHeap::Clock;
auto ms(int n) { return std::chrono::milliseconds(n); }
}

TEST(heap_ids_start_at_1_and_increase) {
    TimerHeap h;
    Clock::time_point t0 = Clock::now();
    CHECK(h.add(1, t0, 10) == 1);
    CHECK(h.add(1, t0, 10) == 2);
    CHECK(h.add(1, t0, 10) == 3);
}

TEST(heap_collects_in_deadline_order) {
    TimerHeap h;
    Clock::time_point t0 = Clock::now();
    uint64_t a = h.add(1, t0, 30);
    uint64_t b = h.add(1, t0, 10);
    uint64_t c = h.add(1, t0, 20);
    std::vector<TimerHeap::Fired> out;
    h.collectExpired(t0 + ms(30), out);
    REQUIRE(out.size() == 3);
    CHECK(out[0].timerId == b);
    CHECK(out[1].timerId == c);
    CHECK(out[2].timerId == a);
}

TEST(heap_equal_deadlines_ordered_by_id) {
    TimerHeap h;
    Clock::time_point t0 = Clock::now();
    uint64_t a = h.add(1, t0, 10);
    uint64_t b = h.add(1, t0, 10);
    uint64_t c = h.add(1, t0, 10);
    std::vector<TimerHeap::Fired> out;
    h.collectExpired(t0 + ms(10), out);
    REQUIRE(out.size() == 3);
    CHECK(out[0].timerId == a);
    CHECK(out[1].timerId == b);
    CHECK(out[2].timerId == c);
}

TEST(heap_collects_only_expired) {
    TimerHeap h;
    Clock::time_point t0 = Clock::now();
    h.add(1, t0, 10);
    h.add(1, t0, 50);
    std::vector<TimerHeap::Fired> out;
    h.collectExpired(t0 + ms(15), out);
    CHECK(out.size() == 1);
    CHECK(h.activeCount() == 2);
}

TEST(heap_take_once) {
    TimerHeap h;
    Clock::time_point t0 = Clock::now();
    uint64_t id = h.add(1, t0, 10);
    std::vector<TimerHeap::Fired> out;
    h.collectExpired(t0 + ms(10), out);
    REQUIRE(out.size() == 1);
    CHECK(h.take(id) == true);
    CHECK(h.take(id) == false);
    CHECK(h.activeCount() == 0);
}

TEST(heap_cancel_semantics) {
    TimerHeap h;
    Clock::time_point t0 = Clock::now();
    uint64_t id = h.add(1, t0, 10);
    CHECK(h.cancel(1, id) == true);
    CHECK(h.cancel(1, id) == false);
    CHECK(h.cancel(1, 999) == false);
    uint64_t taken = h.add(1, t0, 10);
    std::vector<TimerHeap::Fired> out;
    h.collectExpired(t0 + ms(10), out);
    CHECK(h.take(taken) == true);
    CHECK(h.cancel(1, taken) == false);
}

TEST(heap_cancel_by_other_cmd_rejected) {
    TimerHeap h;
    Clock::time_point t0 = Clock::now();
    uint64_t id = h.add(1, t0, 10);
    CHECK(h.cancel(2, id) == false);
    CHECK(h.activeCount() == 1);
}

TEST(heap_cancel_after_collect_before_take) {
    TimerHeap h;
    Clock::time_point t0 = Clock::now();
    uint64_t id = h.add(1, t0, 10);
    std::vector<TimerHeap::Fired> out;
    h.collectExpired(t0 + ms(10), out);
    REQUIRE(out.size() == 1);
    CHECK(h.cancel(1, id) == true);
    CHECK(h.take(id) == false);
}

TEST(heap_cancelAll_only_that_command) {
    TimerHeap h;
    Clock::time_point t0 = Clock::now();
    h.add(1, t0, 10);
    h.add(1, t0, 20);
    uint64_t keep = h.add(2, t0, 15);
    h.cancelAll(1);
    CHECK(h.activeCount() == 1);
    std::vector<TimerHeap::Fired> out;
    h.collectExpired(t0 + ms(1000000), out);
    REQUIRE(out.size() == 1);
    CHECK(out[0].timerId == keep);
    CHECK(out[0].cmd == 2);
}

TEST(heap_nextDeadline_skips_cancelled) {
    TimerHeap h;
    Clock::time_point t0 = Clock::now();
    uint64_t early = h.add(1, t0, 10);
    h.add(1, t0, 20);
    CHECK(h.cancel(1, early) == true);
    TimerHeap::Clock::time_point out;
    CHECK(h.nextDeadline(out) == true);
    CHECK(out == t0 + ms(20));
    h.cancelAll(1);
    CHECK(h.nextDeadline(out) == false);
}

TEST(huge_ms_is_clamped_not_overflowed) {
    TimerHeap h;
    Clock::time_point t0 = Clock::now();
    h.add(1, t0, UINT64_MAX);
    TimerHeap::Clock::time_point out;
    CHECK(h.nextDeadline(out) == true);
    CHECK(out == t0 + std::chrono::milliseconds(
        static_cast<std::chrono::milliseconds::rep>(TimerHeap::kMaxTimerMs)));
    std::vector<TimerHeap::Fired> fired;
    h.collectExpired(t0 + std::chrono::hours(1), fired);
    CHECK(fired.empty());
}

TEST(heap_zero_ms_expires_at_now) {
    TimerHeap h;
    Clock::time_point t0 = Clock::now();
    uint64_t id = h.add(1, t0, 0);
    std::vector<TimerHeap::Fired> out;
    h.collectExpired(t0, out);
    REQUIRE(out.size() == 1);
    CHECK(out[0].timerId == id);
}

TEST(heap_compacts_after_mass_cancel) {
    TimerHeap h;
    Clock::time_point t0 = Clock::now();
    for (int i = 0; i < 10000; i++) h.add(1, t0, 3600000);
    h.cancelAll(1);
    CHECK(h.heapSize() <= TimerHeap::kCompactSlack);
    CHECK(h.activeCount() == 0);
}

TEST(heap_cancel_does_not_touch_reply_timeout) {
    TimerHeap h;
    Clock::time_point t0 = Clock::now();
    uint64_t user = h.add(1, t0, 10);
    uint64_t reply = h.add(1, t0, 10, CCWorker::TimerKind::ReplyTimeout, 42);
    CHECK(h.cancel(1, reply) == false);
    CHECK(h.cancel(1, user) == true);
    CHECK(h.activeCount() == 1);
    std::vector<TimerHeap::Fired> out;
    h.collectExpired(t0 + ms(10), out);
    REQUIRE(out.size() == 1);
    CHECK(out[0].timerId == reply);
    CHECK(out[0].kind == CCWorker::TimerKind::ReplyTimeout);
    CHECK(out[0].arg == 42);
    CHECK(h.take(reply) == true);
}

TEST(heap_cancelAll_removes_reply_timeouts) {
    TimerHeap h;
    Clock::time_point t0 = Clock::now();
    h.add(1, t0, 10);
    h.add(1, t0, 10, CCWorker::TimerKind::ReplyTimeout, 7);
    h.add(2, t0, 10, CCWorker::TimerKind::ReplyTimeout, 8);
    h.cancelAll(1);
    CHECK(h.activeCount() == 1);
    std::vector<TimerHeap::Fired> out;
    h.collectExpired(t0 + ms(10), out);
    REQUIRE(out.size() == 1);
    CHECK(out[0].cmd == 2);
    CHECK(out[0].arg == 8);
}

TEST(heap_fired_carries_kind_and_arg) {
    TimerHeap h;
    Clock::time_point t0 = Clock::now();
    uint64_t id = h.add(1, t0, 10, CCWorker::TimerKind::ReplyTimeout, 77);
    std::vector<TimerHeap::Fired> out;
    h.collectExpired(t0 + ms(10), out);
    REQUIRE(out.size() == 1);
    CHECK(out[0].timerId == id);
    CHECK(out[0].kind == CCWorker::TimerKind::ReplyTimeout);
    CHECK(out[0].arg == 77);
}

TEST(heap_compaction_keeps_kind_arg) {
    TimerHeap h;
    Clock::time_point t0 = Clock::now();
    uint64_t keep = h.add(2, t0, 10, CCWorker::TimerKind::ReplyTimeout, 5);
    for (int i = 0; i < 3000; i++) {
        uint64_t id = h.add(1, t0, 3600000);
        CHECK(h.cancel(1, id));
    }
    CHECK(h.activeCount() == 1);
    std::vector<TimerHeap::Fired> out;
    h.collectExpired(t0 + ms(10), out);
    REQUIRE(out.size() == 1);
    CHECK(out[0].timerId == keep);
    CHECK(out[0].kind == CCWorker::TimerKind::ReplyTimeout);
    CHECK(out[0].arg == 5);
}
