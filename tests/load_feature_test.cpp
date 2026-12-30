// The load function of the performance feature (platform/messaging: loadPerformance) and its
// ini reader. Design: docs/DE-XUAT-KT-module-load.md.
#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>

#include <atomic>
#include <chrono>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <memory>
#include <string>
#include <thread>
#include <vector>

#include "testlib.h"
#include "test_helpers.h"
#include "message/PerfGetReply.h"
#include "message/PerfGetRequest.h"
#include "messaging/MessageRouter.h"
#include "messaging/PerformanceFeature.h"
#include "messaging/PerformanceIni.h"
#include "performancemgmt/PerfMgmtConfig.h"
#include "performancemgmt/PerformanceMgmt.h"

using CCMessaging::LoadResult;
using CCMessaging::MessageRouter;
using CCMessaging::PerformanceConfig;
using CCPerformance::PerformanceMgmt;
using CCWorker::WorkerManagement;

namespace {
	struct LoadDir {
		std::string path;
		LoadDir() {
			char tmpl[] = "/tmp/ccload-XXXXXX";
			if (mkdtemp(tmpl)) path = tmpl;
		}
		~LoadDir() {
			std::error_code ec;
			if (!path.empty()) std::filesystem::remove_all(path, ec);
		}
	};

	// The application around the load functions: worker, router, and the stop order of server.cpp.
	struct LoadRig {
		LoadRig() {
			PerformanceMgmt::Reset();
			CCWorker::WorkerConfig wc;
			wc.numberWorker = 1;
			wc.blockingThreads = 2;
			WorkerManagement::Init(wc);
			MessageRouter::Reset();
			MessageRouter::Init();
		}
		~LoadRig() {
			MessageRouter::Stop();
			CCMessaging::stopPerformance();
			WorkerManagement::Shutdown();
			MessageRouter::Close();
			CCMessaging::unloadPerformance();
			PerformanceMgmt::Reset();
			MessageRouter::Reset();
		}
		LoadRig(const LoadRig&) = delete;
		LoadRig& operator=(const LoadRig&) = delete;
	};

	// A client that is only a socket.
	struct UdpAsk {
		int fd = -1;
		sockaddr_in server{};
		uint64_t tid = 100;
		explicit UdpAsk(uint16_t port) {
			fd = ::socket(AF_INET, SOCK_DGRAM, 0);
			timeval tv{2, 0};
			::setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));
			server.sin_family = AF_INET;
			server.sin_port = htons(port);
			::inet_pton(AF_INET, "127.0.0.1", &server.sin_addr);
		}
		~UdpAsk() { if (fd >= 0) ::close(fd); }
		template <class Rsp> bool ask(CCMessage::IIPBaseMessage& req, Rsp& rsp) {
			req.setTID(++tid);
			uint8_t out[64];
			const int n = req.encode(out, sizeof(out));
			CCMessage::stampWireLengthAndSeq(out, n);
			if (::sendto(fd, out, n, 0, reinterpret_cast<sockaddr*>(&server), sizeof(server)) != n) return false;
			uint8_t in[2048];
			const ssize_t got = ::recv(fd, in, sizeof(in), 0);
			return got > 0 && rsp.decode(in, static_cast<uint16_t>(got)) == got && rsp.getTID() == tid;
		}
	};

	class OneCounter : public CCPerformance::ICounterSource {
		public:
			explicit OneCounter(uint16_t id) : mId(id) {}
			const char* name() const override { return "one"; }
			std::vector<uint16_t> ids() const override { return {mId}; }
			void collect(std::vector<CCPerformance::PerfValue>& out) override {
				out[0].valid = true;
				out[0].value = 4242;
			}
		private:
			const uint16_t mId;
	};

	PerformanceConfig perfConfig(std::initializer_list<uint16_t> ids) {
		PerformanceConfig cfg;
		cfg.module.intervalMs = 10;
		for (uint16_t id : ids) cfg.module.sources.push_back(std::make_unique<OneCounter>(id));
		return cfg;
	}

	uint32_t perfSeq() {
		const auto s = PerformanceMgmt::latest();
		return s ? s->seq : 0;
	}
}

TEST(load_perf_on_off_twice) {
	LoadRig rig;
	PerformanceConfig off = perfConfig({1});
	off.enabled = false;
	CHECK(CCMessaging::loadPerformance(std::move(off)) == LoadResult::kOff);
	CHECK(!PerformanceMgmt::latest());

	CHECK(CCMessaging::loadPerformance(perfConfig({5, 5})) == LoadResult::kFailed);   // same id twice
	CHECK(!PerformanceMgmt::latest());

	REQUIRE(CCMessaging::loadPerformance(perfConfig({1})) == LoadResult::kOn);
	CHECK(CCMessaging::loadPerformance(perfConfig({2})) == LoadResult::kFailed);      // already loaded
	PerformanceConfig offAgain = perfConfig({2});
	offAgain.enabled = false;
	CHECK(CCMessaging::loadPerformance(std::move(offAgain)) == LoadResult::kOff);
	// The running one was not disturbed.
	const uint32_t seq = perfSeq();
	CHECK(waitUntil([&] { return perfSeq() >= seq + 2; }));

	REQUIRE(MessageRouter::openUdp("127.0.0.1", testPort(39086)) != 0);
	UdpAsk client(testPort(39086));
	CCMessage::PerfGetRequest q;
	CCMessage::PerfGetReply rsp;
	REQUIRE(client.ask(q, rsp));
	REQUIRE(rsp.entries().size() == 1);
	CHECK(rsp.entries()[0].id == 1 && rsp.entries()[0].value == 4242);

	MessageRouter::Stop();
	CCMessaging::stopPerformance();
	CCMessaging::unloadPerformance();
	CHECK(!PerformanceMgmt::latest());
	CHECK(CCMessaging::loadPerformance(perfConfig({3})) == LoadResult::kOn);          // loads again
}

TEST(load_stop_without_load) {
	// Nothing at all: harmless, twice.
	for (int i = 0; i < 2; ++i) {
		CCMessaging::stopPerformance();
		CCMessaging::unloadPerformance();
	}
	// A module that the application set up itself is not taken down, not even after a load that
	// was refused because of it.
	LoadRig rig;
	PerformanceConfig p = perfConfig({1});
	REQUIRE(PerformanceMgmt::Init(std::move(p.module)));

	for (int i = 0; i < 2; ++i) {
		CCMessaging::stopPerformance();
		CCMessaging::unloadPerformance();
		CHECK(CCMessaging::loadPerformance(perfConfig({2})) == LoadResult::kFailed);
	}
	REQUIRE(PerformanceMgmt::latest() != nullptr);                // neither stopped nor reset
	const uint32_t seq = perfSeq();
	CHECK(waitUntil([&] { return perfSeq() >= seq + 2; }));
}

TEST(load_perf_ini) {
	LoadDir tmp;
	REQUIRE(!tmp.path.empty());
	const std::string ini = tmp.path + "/app.ini";
	auto read = [&ini](const std::string& text, bool& enabled, uint32_t& intervalMs) {
		std::ofstream os(ini.c_str(), std::ios::binary | std::ios::trunc);
		os << text;
		os.close();
		return CCMessaging::readPerformanceIni(ini, enabled, intervalMs);
	};
	const PerformanceConfig defaults;
	CHECK(defaults.enabled && defaults.module.intervalMs == 30000);

	bool enabled = true;
	uint32_t ms = 60000;
	CHECK(read("[log]\nlevel = info\n", enabled, ms));
	CHECK(enabled && ms == 60000);                            // the caller's default stays
	CHECK(read("[performance]\nenabled = false\n", enabled, ms));
	CHECK(!enabled && ms == 60000);
	CHECK(read("[performance]\nenabled = true\ninterval_s = 7\n", enabled, ms));
	CHECK(enabled && ms == 7000);
	CHECK(read("[performance]\ninterval_s = 1\n", enabled, ms));
	CHECK(ms == 1000);
	CHECK(read("[performance]\ninterval_s = 86400\n", enabled, ms));
	CHECK(ms == 86400000u);
	CHECK(read("[performance]\nintreval_s = 5\n", enabled, ms));
	CHECK(ms == 86400000u);
	// A value the file does not give must not be rounded or rewritten.
	ms = 1500;
	CHECK(read("[performance]\nenabled = true\n", enabled, ms));
	CHECK(ms == 1500);

	for (const char* line : { "interval_s = 0", "interval_s = 86401", "interval_s = -1", "interval_s = abc",
			"interval_s = 1.5", "interval_s =", "interval_s = 30s", "interval_s = 99999999999999999999",
			"enabled = maybe", "enabled = false\ninterval_s = 0" }) {
		enabled = true;
		ms = 30000;
		const bool ok = read(std::string("[performance]\n") + line + "\n", enabled, ms);
		if (ok) std::printf("  accepted: %s\n", line);
		CHECK(!ok);
		CHECK(enabled && ms == 30000);
	}
	std::remove(ini.c_str());
	CHECK(!CCMessaging::readPerformanceIni(ini, enabled, ms));
	CHECK(!CCMessaging::readPerformanceIni(tmp.path, enabled, ms));
	CHECK(enabled && ms == 30000);
}
