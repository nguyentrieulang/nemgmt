// Tests of the built-in counter sources of platform/performancemgmt (CPU, memory).
// The sources read a path given to the constructor, so the tests feed them sample files.
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <fstream>
#include <initializer_list>
#include <string>
#include <thread>
#include <vector>

#include "performancemgmt/CpuUsageSource.h"
#include "performancemgmt/MemorySource.h"
#include "performancemgmt/PerfMgmtConfig.h"
#include "performancemgmt/PerformanceMgmt.h"
#include "test_helpers.h"

using namespace CCPerformance;

namespace {
	constexpr uint16_t kCpuId = 1;
	constexpr uint16_t kRamUsedId = 2;
	constexpr uint16_t kRamTotalId = 3;

	void writeSample(const std::string& path, const std::string& text) {
		std::ofstream os(path.c_str(), std::ios::binary | std::ios::trunc);
		os.write(text.data(), static_cast<std::streamsize>(text.size()));
	}

	// One round of a source, prepared the way the collector does it. A throw counts as "nothing read".
	std::vector<PerfValue> readSource(ICounterSource& src) {
		std::vector<PerfValue> out;
		for (uint16_t id : src.ids()) {
			PerfValue v;
			v.id = id;
			out.push_back(v);
		}
		try {
			src.collect(out);
		} catch (...) {
			for (PerfValue& v : out) { v.valid = false; v.value = 0; }
		}
		return out;
	}

	// user nice system idle iowait irq softirq steal guest guest_nice, plus a per core line that
	// must not be used.
	std::string statText(std::initializer_list<uint64_t> cols) {
		std::string s = "cpu ";
		for (uint64_t c : cols) s += " " + std::to_string(c);
		s += "\ncpu0 1 1 1 1 1 1 1 1 1 1\nintr 5\nctxt 7\n";
		return s;
	}

	struct CpuRig {
		std::string path;
		CpuUsageSource src;
		explicit CpuRig(const char* name) : path(testScratchDir() + name), src(path) {
			std::remove(path.c_str());
		}
		PerfValue read(const std::string& text) {
			writeSample(path, text);
			return readSource(src).at(0);
		}
		PerfValue read(std::initializer_list<uint64_t> cols) { return read(statText(cols)); }
		PerfValue readMissing() {
			std::remove(path.c_str());
			return readSource(src).at(0);
		}
		// Two good reads with a known result, whatever came before them.
		bool recovers() {
			read({1000, 0, 0, 1000, 0, 0, 0, 0, 0, 0});
			const PerfValue v = read({1250, 0, 0, 1750, 0, 0, 0, 0, 0, 0});
			return v.valid && v.value == 2500;
		}
	};
}

TEST(perf_cpu_from_two_reads) {
	CpuRig rig("perf_stat_two");
	CHECK(rig.src.ids() == std::vector<uint16_t>{kCpuId});

	const PerfValue first = rig.read({1000, 10, 500, 8000, 500, 20, 30, 40, 100, 5});
	CHECK(!first.valid);
	CHECK(first.value == 0);

	// Deltas: user 200, nice 10, system 100, idle 500, iowait 100, irq 20, softirq 30, steal 40:
	// total 1000, idle 600. guest (+200) is already part of user and must not be added again.
	const PerfValue second = rig.read({1200, 20, 600, 8500, 600, 40, 60, 80, 300, 5});
	REQUIRE(second.valid);
	CHECK(second.id == kCpuId);
	CHECK(second.value == 4000);

	// Measured against the previous read, not against the first one.
	const PerfValue busy = rig.read({2200, 20, 600, 8500, 600, 40, 60, 80, 300, 5});
	CHECK(busy.valid);
	CHECK(busy.value == 10000);
	const PerfValue idle = rig.read({2200, 20, 600, 9500, 600, 40, 60, 80, 300, 5});
	CHECK(idle.valid);
	CHECK(idle.value == 0);
}

TEST(perf_cpu_odd_input) {
	// File missing from the start.
	{
		CpuRig rig("perf_stat_missing");
		CHECK(!rig.readMissing().valid);
		CHECK(rig.recovers());
	}
	CpuRig rig("perf_stat_odd");

	// iowait going back: the idle delta is clamped to 0, not wrapped around.
	rig.read({1000, 0, 0, 1000, 500, 0, 0, 0, 0, 0});
	const PerfValue clamped = rig.read({1600, 0, 0, 1000, 400, 0, 0, 0, 0, 0});
	CHECK(clamped.valid);
	CHECK(clamped.value == 10000);

	// Total not moving, then total going back.
	rig.read({1000, 0, 0, 1000, 0, 0, 0, 0, 0, 0});
	const PerfValue same = rig.read({1000, 0, 0, 1000, 0, 0, 0, 0, 0, 0});
	CHECK(!same.valid);
	CHECK(same.value == 0);
	// Such a read was still a read: the next one is measured against it.
	const PerfValue afterSame = rig.read({1100, 0, 0, 1300, 0, 0, 0, 0, 0, 0});
	CHECK(afterSame.valid);
	CHECK(afterSame.value == 2500);
	rig.read({5000, 0, 0, 5000, 0, 0, 0, 0, 0, 0});
	CHECK(!rig.read({4000, 0, 0, 4000, 0, 0, 0, 0, 0, 0}).valid);
	const PerfValue afterBack = rig.read({4100, 0, 0, 4300, 0, 0, 0, 0, 0, 0});
	CHECK(afterBack.valid);
	CHECK(afterBack.value == 2500);

	// The sum of the columns overflows 64 bit (it would wrap to a small number).
	rig.read({1000, 0, 0, 1000, 0, 0, 0, 0, 0, 0});
	CHECK(!rig.read({UINT64_MAX - 5, 0, 3000, 1000, 0, 0, 0, 0, 0, 0}).valid);
	CHECK(rig.recovers());

	// A delta too big to be multiplied by 10000; one just under the limit is still computed.
	rig.read({1000, 0, 0, 1000, 0, 0, 0, 0, 0, 0});
	CHECK(!rig.read({2000000000000000ull, 0, 0, 1000, 0, 0, 0, 0, 0, 0}).valid);
	CHECK(rig.recovers());
	rig.read({1000, 0, 0, 1000, 0, 0, 0, 0, 0, 0});
	const PerfValue large = rig.read({1000000000001000ull, 0, 0, 1000, 0, 0, 0, 0, 0, 0});
	CHECK(large.valid);
	CHECK(large.value == 10000);

	// A failed read drops the previous one: the next good read has no CPU yet, the one after has.
	CHECK(rig.recovers());
	CHECK(!rig.readMissing().valid);
	CHECK(!rig.read({3000, 0, 0, 3000, 0, 0, 0, 0, 0, 0}).valid);
	const PerfValue back = rig.read({3100, 0, 0, 3300, 0, 0, 0, 0, 0, 0});
	CHECK(back.valid);
	CHECK(back.value == 2500);

	// Wrong shape.
	const std::string bad[] = {
		"",
		"cpu0 1000 0 0 1000 0 0 0 0 0 0\n",
		"cpu  5000 0 0\n",
		"cpu  abc 0 0 5000 0 0 0 0 0 0\n",
		"cpu  5000 0 0 -5 0 0 0 0 0 0\n",
		"cpu  5000 0 0 5000x 0 0 0 0 0 0\n",
		"cpu  99999999999999999999999 0 0 5000 0 0 0 0 0 0\n",
	};
	for (const std::string& text : bad) {
		CHECK(rig.recovers());
		const PerfValue v = rig.read(text);
		if (v.valid) std::fprintf(stderr, "accepted: \"%s\"\n", text.c_str());
		CHECK(!v.valid);
		CHECK(v.value == 0);
		CHECK(!rig.read({9000, 0, 0, 9000, 0, 0, 0, 0, 0, 0}).valid);
	}
	CHECK(rig.recovers());
}

TEST(perf_mem_values) {
	const std::string path = testScratchDir() + "perf_meminfo";
	std::remove(path.c_str());
	MemorySource src(path);
	CHECK((src.ids() == std::vector<uint16_t>{kRamUsedId, kRamTotalId}));

	auto read = [&](const std::string& text) {
		writeSample(path, text);
		return readSource(src);
	};
	const std::string good =
		"MemTotal:       16000000 kB\nMemFree:          100000 kB\nMemAvailable:    6000000 kB\n"
		"Buffers:           12345 kB\nCached:          2000000 kB\n";
	auto checkGood = [&](const std::vector<PerfValue>& v) {
		CHECK(v.at(0).id == kRamUsedId);
		CHECK(v.at(0).valid);
		CHECK(v.at(0).value == 10000000);
		CHECK(v.at(1).id == kRamTotalId);
		CHECK(v.at(1).valid);
		CHECK(v.at(1).value == 16000000);
	};
	// No difference of two reads: valid from the first one.
	checkGood(read(good));

	const std::vector<PerfValue> allFree = read("MemTotal: 2000 kB\nMemAvailable: 2000 kB\n");
	CHECK(allFree.at(0).valid);
	CHECK(allFree.at(0).value == 0);

	// No MemAvailable (old kernel): the used value is not guessed from MemFree.
	const std::vector<PerfValue> old = read("MemTotal: 16000000 kB\nMemFree: 100000 kB\nCached: 5 kB\n");
	CHECK(!old.at(0).valid);
	CHECK(old.at(0).value == 0);
	CHECK(!old.at(1).valid || old.at(1).value == 16000000);

	const std::vector<PerfValue> over = read("MemTotal: 1000 kB\nMemAvailable: 1001 kB\n");
	CHECK(!over.at(0).valid);
	CHECK(over.at(0).value == 0);

	const std::vector<PerfValue> noTotal = read("MemFree: 100000 kB\nMemAvailable: 6000000 kB\n");
	CHECK(!noTotal.at(0).valid);
	CHECK(!noTotal.at(1).valid);

	const std::vector<PerfValue> junk = read("MemTotal: abc kB\nMemAvailable: -5 kB\n");
	CHECK(!junk.at(0).valid);
	CHECK(!junk.at(1).valid);

	std::remove(path.c_str());
	const std::vector<PerfValue> gone = readSource(src);
	CHECK(!gone.at(0).valid);
	CHECK(!gone.at(1).valid);

	checkGood(read(good));
}

TEST(perf_real_proc_smoke) {
	MemorySource mem("/proc/meminfo");
	const std::vector<PerfValue> m = readSource(mem);
	REQUIRE(m.size() == 2);
	CHECK(m[0].valid);
	CHECK(m[1].valid);
	CHECK(m[1].value > 0);
	CHECK(m[0].value <= m[1].value);

	CpuUsageSource cpu("/proc/stat");
	CHECK(!readSource(cpu).at(0).valid);
	PerfValue c;
	for (int i = 0; i < 50 && !c.valid; ++i) {
		std::this_thread::sleep_for(std::chrono::milliseconds(30));
		c = readSource(cpu).at(0);
	}
	CHECK(c.valid);
	CHECK(c.value <= 10000);

	// The built-in list of the module (no sources given): all three counters, in this order.
	PerformanceMgmt::Reset();
	PerfMgmtConfig cfg;
	cfg.intervalMs = 50;
	REQUIRE(PerformanceMgmt::Init(std::move(cfg)));
	CHECK(waitUntil([] {
		const auto s = PerformanceMgmt::latest();
		return s && s->values.size() == 3 && s->values[0].valid;
	}));
	const auto s = PerformanceMgmt::latest();
	CHECK(s && s->values.size() == 3 && s->values[0].id == kCpuId && s->values[1].id == kRamUsedId
		&& s->values[2].id == kRamTotalId && s->values[1].valid && s->values[2].valid);
	PerformanceMgmt::Reset();
}
