// Tests of the PerformanceMgmt module (platform/performancemgmt) with fake counter sources.
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <memory>
#include <mutex>
#include <stdexcept>
#include <thread>
#include <vector>

#include "performancemgmt/PerfCounterIds.h"
#include "performancemgmt/PerfMgmtConfig.h"
#include "performancemgmt/PerformanceMgmt.h"
#include "test_helpers.h"

using namespace CCPerformance;

namespace {
	enum FakeMode { kOk, kThrowStd, kThrowInt, kGrow, kShrink, kRewriteId };

	// What a test sees of a fake source after the module has taken the source itself.
	struct FakeState {
		std::atomic<int> calls{0};
		std::atomic<int> mode{kOk};
		std::mutex m;
		std::condition_variable cv;
		bool held = false;                        // collect() waits while true

		void hold(bool h) {
			{
				std::lock_guard<std::mutex> g(m);
				held = h;
			}
			cv.notify_all();
		}
	};

	// Value of counter i in round n (first round: 1) is i * 1000000 + n.
	class FakeSource : public ICounterSource {
		public:
			FakeSource(std::vector<uint16_t> ids, std::shared_ptr<FakeState> st) : ids_(std::move(ids)), st_(std::move(st)) {}
			const char* name() const override { return "fake"; }
			std::vector<uint16_t> ids() const override { return ids_; }
			void collect(std::vector<PerfValue>& out) override {
				const int n = ++st_->calls;
				{
					// Bounded, so that a failed test cannot hang Stop().
					std::unique_lock<std::mutex> g(st_->m);
					st_->cv.wait_for(g, std::chrono::seconds(5), [this] { return !st_->held; });
				}
				const int mode = st_->mode.load();
				for (size_t i = 0; i < out.size(); ++i) {
					out[i].valid = true;
					out[i].value = static_cast<uint64_t>(i) * 1000000 + static_cast<uint64_t>(n);
				}
				if (mode == kThrowStd) throw std::runtime_error("fake source failed");
				if (mode == kThrowInt) throw 1;
				if (mode == kGrow) out.push_back(PerfValue());
				if (mode == kShrink) out.pop_back();
				if (mode == kRewriteId) out[0].id = 999;
			}
		private:
			std::vector<uint16_t> ids_;
			std::shared_ptr<FakeState> st_;
	};

	std::shared_ptr<FakeState> addSource(PerfMgmtConfig& cfg, std::vector<uint16_t> ids) {
		auto st = std::make_shared<FakeState>();
		cfg.sources.push_back(std::make_unique<FakeSource>(std::move(ids), st));
		return st;
	}

	// Starts clean and leaves nothing behind, also when a REQUIRE returns early.
	struct PerfGuard {
		std::vector<std::shared_ptr<FakeState>> held;
		PerfGuard() { PerformanceMgmt::Reset(); }
		~PerfGuard() {
			for (auto& s : held) s->hold(false);
			PerformanceMgmt::Reset();
		}
	};

	uint32_t seqNow() {
		const auto s = PerformanceMgmt::latest();
		return s ? s->seq : 0;
	}
	bool waitSeq(uint32_t n, int timeoutMs = 2000) {
		return waitUntil([n] { return seqNow() >= n; }, timeoutMs);
	}
	// A round that started after this call has been published.
	bool waitNewRounds() { return waitSeq(seqNow() + 2); }

	std::vector<uint16_t> idsOf(const PerfSnapshot& s) {
		std::vector<uint16_t> ids;
		for (const PerfValue& v : s.values) ids.push_back(v.id);
		return ids;
	}

	bool initOneSource(std::vector<uint16_t> ids) {
		PerfMgmtConfig cfg;
		cfg.intervalMs = 20;
		addSource(cfg, std::move(ids));
		return PerformanceMgmt::Init(std::move(cfg));
	}

	std::vector<uint16_t> idRange(size_t n) {
		std::vector<uint16_t> ids;
		for (size_t i = 0; i < n; ++i) ids.push_back(static_cast<uint16_t>(100 + i));
		return ids;
	}
}

TEST(perfmgmt_init_rejects_bad_config) {
	PerfGuard guard;
	CHECK(!PerformanceMgmt::latest());
	CHECK(PerformanceMgmt::history().empty());
	PerformanceMgmt::Stop();                                  // before Init: nothing to do

	CHECK(!initOneSource({5, 5}));                            // same id twice in one source
	CHECK(!PerformanceMgmt::latest());
	{
		PerfMgmtConfig cfg;                                   // same id in two sources
		addSource(cfg, {5, 6});
		addSource(cfg, {7, 5});
		CHECK(!PerformanceMgmt::Init(std::move(cfg)));
		CHECK(!PerformanceMgmt::latest());
	}
	CHECK(!initOneSource({}));                                // no id at all
	CHECK(!PerformanceMgmt::latest());
	{
		PerfMgmtConfig cfg;                                   // a null source in the list
		addSource(cfg, {5});
		cfg.sources.push_back(nullptr);
		CHECK(!PerformanceMgmt::Init(std::move(cfg)));
		CHECK(!PerformanceMgmt::latest());
	}
	static_assert(kPerfMaxCounters == 64, "limit of the design");
	CHECK(!initOneSource(idRange(65)));
	CHECK(!PerformanceMgmt::latest());
	CHECK(PerformanceMgmt::history().empty());

	REQUIRE(initOneSource(idRange(64)));                      // the limit itself is accepted
	CHECK(waitSeq(1));
	CHECK(!initOneSource({1}));                               // already initialised
	CHECK(waitNewRounds());                                   // the first one keeps running
	const auto s = PerformanceMgmt::latest();
	REQUIRE(s != nullptr);
	CHECK(s->values.size() == 64);

	PerformanceMgmt::Reset();
	CHECK(!PerformanceMgmt::latest());
	CHECK(PerformanceMgmt::history().empty());
}

TEST(perfmgmt_collects_periodically) {
	PerfGuard guard;
	{
		PerfMgmtConfig cfg;
		cfg.intervalMs = 20;
		addSource(cfg, {30, 7});
		addSource(cfg, {12});
		REQUIRE(PerformanceMgmt::Init(std::move(cfg)));
		REQUIRE(PerformanceMgmt::latest() != nullptr);        // at once, maybe still empty
		REQUIRE(waitSeq(1));
		const auto a = PerformanceMgmt::latest();
		REQUIRE(waitSeq(a->seq + 3));
		const auto b = PerformanceMgmt::latest();
		const std::vector<uint16_t> order{30, 7, 12};         // order of the sources, not sorted
		CHECK(idsOf(*a) == order);
		CHECK(idsOf(*b) == order);
		CHECK(a->intervalMs == 20);
		CHECK(b->sampledAt > a->sampledAt);
		CHECK(a->values[0].valid && a->values[0].value == a->seq);
		CHECK(a->values[1].valid && a->values[1].value == 1000000 + a->seq);
		CHECK(a->values[2].valid && a->values[2].value == a->seq);
		CHECK(b->values[0].value == b->seq);
		PerformanceMgmt::Reset();
	}
	// With a long interval the second round still comes early (it is what gives the first CPU value).
	PerfMgmtConfig cfg;
	cfg.intervalMs = 30000;
	addSource(cfg, {1});
	REQUIRE(PerformanceMgmt::Init(std::move(cfg)));
	CHECK(waitSeq(2, 5000));
	CHECK(PerformanceMgmt::latest()->intervalMs == 30000);
	PerformanceMgmt::Reset();

	PerfMgmtConfig zero;                                      // 0: the default interval
	zero.intervalMs = 0;
	addSource(zero, {1});
	REQUIRE(PerformanceMgmt::Init(std::move(zero)));
	CHECK(waitSeq(1));
	CHECK(PerformanceMgmt::latest()->intervalMs == 30000);
}

TEST(perfmgmt_source_failure_isolated) {
	PerfGuard guard;
	PerfMgmtConfig cfg;
	cfg.intervalMs = 10;
	auto bad = addSource(cfg, {10, 11});
	addSource(cfg, {20});
	REQUIRE(PerformanceMgmt::Init(std::move(cfg)));
	const std::vector<uint16_t> order{10, 11, 20};

	// The source sets its values and only then throws or damages the vector.
	const int modes[] = {kThrowStd, kThrowInt, kGrow, kShrink};
	for (int mode : modes) {
		bad->mode = mode;
		REQUIRE(waitNewRounds());
		const auto s = PerformanceMgmt::latest();
		REQUIRE(s->values.size() == 3);
		CHECK(idsOf(*s) == order);
		CHECK(!s->values[0].valid && s->values[0].value == 0);
		CHECK(!s->values[1].valid && s->values[1].value == 0);
		CHECK(s->values[2].valid && s->values[2].value == s->seq);

		bad->mode = kOk;
		REQUIRE(waitNewRounds());
		const auto ok = PerformanceMgmt::latest();
		CHECK(ok->values[0].valid && ok->values[0].value == ok->seq);
		CHECK(ok->values[1].valid);
	}

	// An id written by the source is ignored.
	bad->mode = kRewriteId;
	REQUIRE(waitNewRounds());
	const auto s = PerformanceMgmt::latest();
	CHECK(idsOf(*s) == order);
	CHECK(s->values[0].valid && s->values[0].value == s->seq);
}

TEST(perfmgmt_snapshot_immutable) {
	PerfGuard guard;
	PerfMgmtConfig cfg;
	cfg.intervalMs = 5;
	cfg.historySize = 4;
	addSource(cfg, {10, 11});
	REQUIRE(PerformanceMgmt::Init(std::move(cfg)));
	REQUIRE(waitSeq(1));

	const std::shared_ptr<const PerfSnapshot> held = PerformanceMgmt::latest();
	const uint32_t seq = held->seq;
	const auto at = held->sampledAt;
	auto unchanged = [&] {
		return held->seq == seq && held->sampledAt == at && held->values.size() == 2
			&& held->values[0].id == 10 && held->values[0].valid && held->values[0].value == seq
			&& held->values[1].id == 11 && held->values[1].valid && held->values[1].value == 1000000 + seq;
	};
	CHECK(unchanged());
	REQUIRE(waitSeq(seq + 8));                                // twice round the history
	CHECK(unchanged());
	CHECK(PerformanceMgmt::latest() != held);
	PerformanceMgmt::Reset();
	CHECK(unchanged());
}

TEST(perfmgmt_history_keeps_last_16) {
	PerfGuard guard;
	PerfMgmtConfig cfg;                                       // historySize: the default, 16
	cfg.intervalMs = 5;
	addSource(cfg, {10});
	REQUIRE(PerformanceMgmt::Init(std::move(cfg)));
	REQUIRE(waitSeq(40));
	PerformanceMgmt::Stop();                                  // no new round; the history stays

	const auto h = PerformanceMgmt::history();
	const auto last = PerformanceMgmt::latest();
	REQUIRE(last != nullptr);
	REQUIRE(h.size() == 16);
	CHECK(h.back() == last);
	CHECK(h.front()->seq == last->seq - 15);
	for (size_t i = 0; i < h.size(); ++i) {
		CHECK(h[i]->seq == h.front()->seq + i);
		CHECK(h[i]->values.size() == 1 && h[i]->values[0].value == h[i]->seq);
		if (i) CHECK(h[i]->sampledAt > h[i - 1]->sampledAt);
	}
}

TEST(perfmgmt_history_size_and_empty) {
	PerfGuard guard;
	CHECK(PerformanceMgmt::history().empty());                // before Init
	{
		PerfMgmtConfig cfg;
		cfg.intervalMs = 30000;                               // rounds: at once and about 1 s later
		auto src = addSource(cfg, {10});
		guard.held.push_back(src);
		src->hold(true);
		REQUIRE(PerformanceMgmt::Init(std::move(cfg)));
		REQUIRE(waitUntil([&] { return src->calls.load() == 1; }));
		const auto empty = PerformanceMgmt::latest();         // nothing collected yet
		REQUIRE(empty != nullptr);
		CHECK(empty->seq == 0);
		CHECK(empty->values.empty());
		CHECK(PerformanceMgmt::history().empty());

		src->hold(false);
		REQUIRE(waitSeq(2, 5000));
		const auto h = PerformanceMgmt::history();            // fewer than 16: just what there is
		REQUIRE(h.size() == 2);
		CHECK(h[0]->seq == 1);
		CHECK(h[1]->seq == 2);
		PerformanceMgmt::Reset();
		CHECK(PerformanceMgmt::history().empty());
	}
	const uint32_t sizes[] = {1, 3, 0};                       // 0: the default, 16
	for (uint32_t size : sizes) {
		const size_t want = size ? size : 16;
		PerfMgmtConfig cfg;
		cfg.intervalMs = 5;
		cfg.historySize = size;
		addSource(cfg, {10});
		REQUIRE(PerformanceMgmt::Init(std::move(cfg)));
		REQUIRE(waitSeq(20));
		PerformanceMgmt::Stop();
		const auto h = PerformanceMgmt::history();
		REQUIRE(h.size() == want);
		CHECK(h.back() == PerformanceMgmt::latest());
		CHECK(h.front()->seq + want - 1 == h.back()->seq);
		PerformanceMgmt::Reset();
		CHECK(PerformanceMgmt::history().empty());
	}
	PerfMgmtConfig huge;                                      // above 1024: cut down, not refused
	huge.intervalMs = 5;
	huge.historySize = UINT32_MAX;
	addSource(huge, {10});
	REQUIRE(PerformanceMgmt::Init(std::move(huge)));
	CHECK(waitSeq(3));
}

TEST(perfmgmt_stop_is_fast) {
	PerfGuard guard;
	// The bound only has to tell "woken" from "slept through the 1 s first wait or the 30 s interval".
	auto stopMs = [] {
		const auto t0 = std::chrono::steady_clock::now();
		PerformanceMgmt::Stop();
		return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - t0).count();
	};
	auto start = [] {
		PerfMgmtConfig cfg;
		cfg.intervalMs = 30000;
		addSource(cfg, {10});
		return PerformanceMgmt::Init(std::move(cfg));
	};

	REQUIRE(start());                                         // at once, maybe before the first round
	CHECK(stopMs() < 900);
	CHECK(stopMs() < 900);                                    // twice is fine
	PerformanceMgmt::Reset();

	REQUIRE(start());                                         // in the short first wait
	REQUIRE(waitSeq(1));
	CHECK(stopMs() < 500);                                    // the next round is about 1 s away
	PerformanceMgmt::Reset();

	REQUIRE(start());                                         // in the 30 s wait
	REQUIRE(waitSeq(2, 5000));
	CHECK(stopMs() < 900);
	PerformanceMgmt::Reset();

	REQUIRE(start());                                         // Reset() alone stops too
	REQUIRE(waitSeq(2, 5000));
	const auto t0 = std::chrono::steady_clock::now();
	PerformanceMgmt::Reset();
	CHECK(std::chrono::steady_clock::now() - t0 < std::chrono::milliseconds(900));
}

TEST(perfmgmt_latest_while_collecting) {
	PerfGuard guard;
	PerfMgmtConfig cfg;
	cfg.intervalMs = 5;
	auto src = addSource(cfg, {10, 11});
	guard.held.push_back(src);
	REQUIRE(PerformanceMgmt::Init(std::move(cfg)));
	REQUIRE(waitSeq(3));

	// The collector is stuck inside a source: readers must not wait for it.
	src->hold(true);
	const int calls = src->calls.load();
	REQUIRE(waitUntil([&] { return src->calls.load() > calls; }));
	std::atomic<bool> done{false};
	std::shared_ptr<const PerfSnapshot> seen;
	size_t kept = 0;
	std::thread reader([&] {
		for (int i = 0; i < 100; ++i) {
			seen = PerformanceMgmt::latest();
			kept = PerformanceMgmt::history().size();
		}
		done = true;
	});
	const bool returned = waitUntil([&] { return done.load(); }, 2000);
	src->hold(false);
	reader.join();
	CHECK(returned);
	CHECK(seen && seen->seq >= 3);
	CHECK(kept >= 3);

	// Readers against the running collector (mainly for tsan).
	std::atomic<bool> stop{false};
	std::atomic<int> wrong{0};
	std::vector<std::thread> readers;
	for (int t = 0; t < 4; ++t) {
		readers.emplace_back([&] {
			uint32_t prev = 0;
			while (!stop.load()) {
				const auto s = PerformanceMgmt::latest();
				if (!s || s->seq < prev) { wrong++; continue; }
				prev = s->seq;
				if (s->seq && (s->values.size() != 2 || s->values[0].value > s->values[1].value)) wrong++;
				const auto h = PerformanceMgmt::history();
				for (size_t i = 1; i < h.size(); ++i)
					if (h[i]->seq != h[i - 1]->seq + 1) wrong++;
			}
		});
	}
	CHECK(waitSeq(seqNow() + 40, 5000));
	stop = true;
	for (auto& t : readers) t.join();
	CHECK(wrong.load() == 0);
}
