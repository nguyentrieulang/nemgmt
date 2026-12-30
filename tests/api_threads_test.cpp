// Threads and lifetime of the public API (LLD docs/LLD-api-cmdline.md, cases 36-42, 62, 63).
#include <algorithm>
#include <stdexcept>

#include "api_sim.h"
#include "message/FwMessages.h"
#include "worker/worker.h"

using namespace apitest;
using CCMessaging::MessageRouter;

namespace {
	// Blocks the worker inside the first callback until open().
	struct Gate {
		Results results;
		std::atomic<bool> entered{false}, opened{false};
		void open() { opened = true; }
	};
	void onGate(int r, void* user) {
		Gate* g = static_cast<Gate*>(user);
		g->entered = true;
		while (!g->opened) std::this_thread::sleep_for(std::chrono::milliseconds(1));
		g->results.add(r, false);
	}

	// Runs deinit on another thread while the gate holds the only worker, then opens the gate once
	// the platform is shutting the workers down.
	// Cases 36 (second part) and 62 also pass if the worker still runs a queued command instead of
	// dropping it: both paths say "cancelled". ~Ticket alone is checked by case 19.
	int deinitThroughGate(Gate& gate) {
		std::atomic<int> rc{-1};
		std::thread closer([&] { rc = NEMGMT_API_deinit(); });
		waitUntil([] { return CCWorker::WorkerManagement::getStats().empty(); }, 3000);
		std::this_thread::sleep_for(std::chrono::milliseconds(100));
		gate.open();
		closer.join();
		return rc;
	}

	struct Refused {
		std::atomic<int> calls{0}, deinitRc{0}, initRc{0};
		void record() {
			const nemgmt_config_t cfg = config();
			deinitRc = NEMGMT_API_deinit();
			initRc = NEMGMT_API_init(&cfg);
			++calls;
		}
		bool refused() const { return deinitRc == NEMGMT_ERR_WRONG_THREAD && initRc == NEMGMT_ERR_WRONG_THREAD; }
	};
	void onRefused(int, void* user) { static_cast<Refused*>(user)->record(); }
	void onRefusedNotify(int, const char*, void* user) { static_cast<Refused*>(user)->record(); }

	std::atomic<int> gThrown{0};
	void onThrow(int, void*) {
		++gThrown;
		throw std::runtime_error("from the application");
	}

	struct Counted {
		std::atomic<int> ok{0}, callbacks{0};
		std::atomic<bool> done{false};
	};
	void onCounted(int, const nemgmt_rdac_t*, void* user) { ++static_cast<Counted*>(user)->callbacks; }
}

TEST(api_deinit_cancels_pending) {
	const std::string image = writeFile("api_cancel.img", std::string(2000, 'x'));
	{
		Results r;
		ApiSession session(config());
		REQUIRE(session.rc == NEMGMT_OK);
		Sim sim;
		sim.state->mode = Sim::kSilent;
		nemgmt_peer_t p = 0;
		REQUIRE(NEMGMT_API_openPeer(nullptr, 0, &p) == NEMGMT_OK);
		for (int rc : callAll(p, r)) CHECK(rc == NEMGMT_OK);
		REQUIRE(NEMGMT_API_updateFirmware(p, image.c_str(), "2.0.0", onFw, &r) == NEMGMT_OK);
		REQUIRE(NEMGMT_API_deinit() == NEMGMT_OK);
		CHECK(r.count() == kAllCommands + 1);
		CHECK(r.countOf(NEMGMT_ERR_CANCELLED) == kAllCommands + 1);
		std::this_thread::sleep_for(std::chrono::milliseconds(100));
		CHECK(r.count() == kAllCommands + 1);
		std::lock_guard<std::mutex> g(r.m);
		CHECK(r.withData == 0 && r.fwReports == 1);
		CHECK(strcmp(r.fw.target_version, "2.0.0") == 0);
	}
	// A firmware update still in the queue of the worker: the report is there all the same (D1).
	Gate gate;
	Results r;
	const std::string ini = writeFile("api_one.ini", "[worker]\ncount = 1\n");
	const nemgmt_config_t cfg = config(ini.c_str());
	ApiSession session(cfg);
	REQUIRE(session.rc == NEMGMT_OK);
	Sim sim;
	nemgmt_peer_t p = 0;
	REQUIRE(NEMGMT_API_openPeer(nullptr, 0, &p) == NEMGMT_OK);
	REQUIRE(NEMGMT_API_saveGpio(p, onGate, &gate) == NEMGMT_OK);
	REQUIRE(waitUntil([&] { return gate.entered.load(); }, 3000));
	const int rc = NEMGMT_API_updateFirmware(p, image.c_str(), "2.1.0", onFw, &r);
	CHECK(rc == NEMGMT_OK);
	CHECK(deinitThroughGate(gate) == NEMGMT_OK);
	REQUIRE(r.count() == 1);
	CHECK(r.at(0) == NEMGMT_ERR_CANCELLED);
	std::lock_guard<std::mutex> g(r.m);
	CHECK(r.fwReports == 1 && r.fw.struct_size == sizeof(r.fw));
	CHECK(r.fw.step == NEMGMT_FW_STEP_LOAD && r.fw.has_code == 0);
	CHECK(strcmp(r.fw.target_version, "2.1.0") == 0 && r.fw.server_version[0] == '\0');
}

TEST(api_deinit_cancels_queued) {
	constexpr int kQueued = 20;
	Gate gate;
	Results r;
	const std::string ini = writeFile("api_one.ini", "[worker]\ncount = 1\n");
	const nemgmt_config_t cfg = config(ini.c_str());
	ApiSession session(cfg);
	REQUIRE(session.rc == NEMGMT_OK);
	Sim sim;
	nemgmt_peer_t p = 0;
	REQUIRE(NEMGMT_API_openPeer(nullptr, 0, &p) == NEMGMT_OK);
	REQUIRE(NEMGMT_API_saveGpio(p, onGate, &gate) == NEMGMT_OK);
	REQUIRE(waitUntil([&] { return gate.entered.load(); }, 3000));
	int accepted = 0;
	for (int i = 0; i < kQueued; ++i) accepted += readRdac(p, r) == NEMGMT_OK ? 1 : 0;
	CHECK(accepted == kQueued);
	CHECK(deinitThroughGate(gate) == NEMGMT_OK);
	CHECK(gate.results.count() == 1 && gate.results.at(0) == NEMGMT_OK);
	CHECK(r.count() == kQueued && r.countOf(NEMGMT_ERR_CANCELLED) == kQueued);
}

TEST(api_calls_during_deinit) {
	for (int round = 0; round < 5; ++round) {
		Counted c;
		ApiSession session(config());
		REQUIRE(session.rc == NEMGMT_OK);
		Sim sim;
		nemgmt_peer_t p = 0;
		REQUIRE(NEMGMT_API_openPeer(nullptr, 0, &p) == NEMGMT_OK);
		std::vector<std::thread> callers;
		for (int i = 0; i < 4; ++i)
			callers.emplace_back([&c, p] {
				while (!c.done) {
					const int rc = NEMGMT_API_readRdac(p, onCounted, &c);
					if (rc == NEMGMT_OK) ++c.ok;
					else if (rc != NEMGMT_ERR_BUSY) break;   // NOT_INIT or STOPPING
					std::this_thread::sleep_for(std::chrono::microseconds(200));
				}
			});
		std::this_thread::sleep_for(std::chrono::milliseconds(30));
		const int rc = NEMGMT_API_deinit();
		const int atReturn = c.callbacks;
		c.done = true;
		for (std::thread& t : callers) t.join();
		CHECK(rc == NEMGMT_OK);
		CHECK(c.ok > 0);
		CHECK(atReturn == c.ok);         // every accepted call, before deinit returned
		CHECK(c.callbacks == atReturn);  // and nothing after it
	}
}

TEST(api_openpeer_vs_deinit_reinit) {
	const nemgmt_config_t cfg = config();
	std::atomic<bool> done{false};
	std::mutex m;
	std::vector<nemgmt_peer_t> handles;
	REQUIRE(NEMGMT_API_init(&cfg) == NEMGMT_OK);
	std::thread opener([&] {
		for (int i = 0; !done; ++i) {
			nemgmt_peer_t p = 0;
			if (NEMGMT_API_openPeer(nullptr, 0, &p) == NEMGMT_OK) {
				{
					std::lock_guard<std::mutex> g(m);
					handles.push_back(p);
				}
				if (i % 4 != 0) NEMGMT_API_closePeer(p);
			}
			std::this_thread::sleep_for(std::chrono::microseconds(200));
		}
	});
	for (int round = 0; round < 10; ++round) {
		std::this_thread::sleep_for(std::chrono::milliseconds(10));
		std::vector<nemgmt_peer_t> old;
		{
			std::lock_guard<std::mutex> g(m);
			old = handles;
		}
		CHECK(NEMGMT_API_deinit() == NEMGMT_OK);
		CHECK(NEMGMT_API_init(&cfg) == NEMGMT_OK);
		for (nemgmt_peer_t p : old) {
			int online = 0;
			if (NEMGMT_API_isOnline(p, &online) != NEMGMT_ERR_BAD_PEER) {
				testReportFailure(__FILE__, __LINE__, "an old handle is still known");
				_failed = true;
				break;
			}
		}
	}
	done = true;
	opener.join();
	CHECK(NEMGMT_API_deinit() == NEMGMT_OK);
	std::vector<nemgmt_peer_t> sorted = handles;
	std::sort(sorted.begin(), sorted.end());
	CHECK(!sorted.empty());
	CHECK(std::adjacent_find(sorted.begin(), sorted.end()) == sorted.end());
}

TEST(api_double_init_deinit_threads) {
	const nemgmt_config_t cfg = config();
	for (int round = 0; round < 10; ++round) {
		std::atomic<bool> go{false};
		int rc[2] = {-1, -1};
		auto both = [&](auto call) {
			go = false;
			std::thread a([&] { while (!go) std::this_thread::yield(); rc[0] = call(); });
			std::thread b([&] { while (!go) std::this_thread::yield(); rc[1] = call(); });
			go = true;
			a.join();
			b.join();
		};
		both([&] { return NEMGMT_API_init(&cfg); });
		CHECK((rc[0] == NEMGMT_OK) != (rc[1] == NEMGMT_OK));
		CHECK(rc[0] == NEMGMT_ERR_ALREADY_INIT || rc[1] == NEMGMT_ERR_ALREADY_INIT);
		both([] { return NEMGMT_API_deinit(); });
		CHECK((rc[0] == NEMGMT_OK) != (rc[1] == NEMGMT_OK));
		const int other = rc[0] == NEMGMT_OK ? rc[1] : rc[0];
		CHECK(other == NEMGMT_ERR_STOPPING || other == NEMGMT_ERR_NOT_INIT);
	}
	NEMGMT_API_deinit();
}

TEST(api_callback_never_on_caller) {
	Results r;
	ApiSession session(config());
	REQUIRE(session.rc == NEMGMT_OK);
	Sim sim;
	nemgmt_peer_t p = 0;
	REQUIRE(NEMGMT_API_openPeer(nullptr, 0, &p) == NEMGMT_OK);
	for (int rc : callAll(p, r)) CHECK(rc == NEMGMT_OK);
	REQUIRE(r.wait(kAllCommands));
	sim.state->mode = Sim::kSilent;
	for (int rc : callAll(p, r)) CHECK(rc == NEMGMT_OK);
	std::thread closer([] { NEMGMT_API_deinit(); });
	closer.join();
	std::lock_guard<std::mutex> g(r.m);
	CHECK(r.codes.size() == 2 * kAllCommands);
	for (std::thread::id id : r.threads) CHECK(id != std::this_thread::get_id());
}

TEST(api_deinit_refused_in_callbacks) {
	Refused result, notify, dropped;
	nemgmt_config_t cfg = config();
	cfg.fw_notify = onRefusedNotify;
	cfg.fw_notify_user = &notify;
	ApiSession session(cfg);
	REQUIRE(session.rc == NEMGMT_OK);
	Sim sim;
	nemgmt_peer_t p = 0;
	REQUIRE(NEMGMT_API_openPeer(nullptr, 0, &p) == NEMGMT_OK);
	REQUIRE(NEMGMT_API_saveGpio(p, onRefused, &result) == NEMGMT_OK);
	REQUIRE(waitUntil([&] { return result.calls == 1; }, 3000));
	CHECK(result.refused());

	CCMessage::FwUpdateApplyNotify note;
	note.set(CCMessage::FwResult::Ok, CCMessage::fwVersion(1, 0, 0));
	MessageRouter::send(*MessageRouter::udpPeer(sim.channel, "127.0.0.1", testPort(kClientPort)), note);
	REQUIRE(waitUntil([&] { return notify.calls == 1; }, 3000));
	CHECK(notify.refused());

	sim.state->mode = Sim::kSilent;
	REQUIRE(NEMGMT_API_saveGpio(p, onRefused, &dropped) == NEMGMT_OK);
	CHECK(NEMGMT_API_deinit() == NEMGMT_OK);
	CHECK(dropped.calls == 1);
	CHECK(dropped.refused());
}

TEST(api_callback_throw) {
	Gate gate;
	Results r;
	gThrown = 0;
	const std::string ini = writeFile("api_one.ini", "[worker]\ncount = 1\n");
	const nemgmt_config_t cfg = config(ini.c_str());
	ApiSession session(cfg);
	REQUIRE(session.rc == NEMGMT_OK);
	Sim sim;
	nemgmt_peer_t p = 0;
	REQUIRE(NEMGMT_API_openPeer(nullptr, 0, &p) == NEMGMT_OK);
	REQUIRE(NEMGMT_API_saveGpio(p, onThrow, nullptr) == NEMGMT_OK);
	REQUIRE(waitUntil([] { return gThrown == 1; }, 3000));
	REQUIRE(readRdac(p, r) == NEMGMT_OK);     // the worker is still there
	REQUIRE(r.wait(1));
	CHECK(r.at(0) == NEMGMT_OK);
	// The callback of a command dropped by deinit.
	REQUIRE(NEMGMT_API_saveGpio(p, onGate, &gate) == NEMGMT_OK);
	REQUIRE(waitUntil([&] { return gate.entered.load(); }, 3000));
	REQUIRE(NEMGMT_API_saveGpio(p, onThrow, nullptr) == NEMGMT_OK);
	CHECK(deinitThroughGate(gate) == NEMGMT_OK);
	CHECK(gThrown == 2);
}

TEST(api_openclose_vs_commands) {
	Counted c;
	ApiSession session(config());
	REQUIRE(session.rc == NEMGMT_OK);
	Sim sim;
	nemgmt_peer_t stable = 0;
	REQUIRE(NEMGMT_API_openPeer(nullptr, 0, &stable) == NEMGMT_OK);
	std::atomic<nemgmt_peer_t> moving{0};
	std::thread sender([&] {
		while (!c.done) {
			const nemgmt_peer_t m = moving;
			for (nemgmt_peer_t p : {stable, m}) {
				const int rc = NEMGMT_API_readRdac(p, onCounted, &c);
				if (rc == NEMGMT_OK) ++c.ok;
				else if (rc != NEMGMT_ERR_BAD_PEER && rc != NEMGMT_ERR_BUSY) _failed = true;
			}
			std::this_thread::sleep_for(std::chrono::microseconds(500));
		}
	});
	int twice = 0;
	for (int i = 0; i < 100; ++i) {
		nemgmt_peer_t p = 0;
		if (NEMGMT_API_openPeer(nullptr, 0, &p) != NEMGMT_OK) continue;
		moving = p;
		std::this_thread::sleep_for(std::chrono::microseconds(500));
		int rc[2] = {-1, -1};
		std::thread other([&] { rc[1] = NEMGMT_API_closePeer(p); });
		rc[0] = NEMGMT_API_closePeer(p);
		other.join();
		if ((rc[0] == NEMGMT_OK && rc[1] == NEMGMT_ERR_BAD_PEER)
				|| (rc[1] == NEMGMT_OK && rc[0] == NEMGMT_ERR_BAD_PEER))
			++twice;
	}
	c.done = true;
	sender.join();
	CHECK(twice == 100);
	CHECK(c.ok > 0);
	CHECK(waitUntil([&] { return c.callbacks == c.ok; }, 8000));
	std::this_thread::sleep_for(std::chrono::milliseconds(100));
	CHECK(c.callbacks == c.ok);
}

// Added after the review of 2b: a full queue refuses the call, and nothing is lost.
TEST(api_queue_full_busy) {
	Gate gate;
	Results r;
	const std::string ini = writeFile("api_small.ini", "[worker]\ncount = 1\nqueue_limit = 8\n");
	const nemgmt_config_t cfg = config(ini.c_str());
	ApiSession session(cfg);
	REQUIRE(session.rc == NEMGMT_OK);
	Sim sim;
	nemgmt_peer_t p = 0;
	REQUIRE(NEMGMT_API_openPeer(nullptr, 0, &p) == NEMGMT_OK);
	REQUIRE(NEMGMT_API_saveGpio(p, onGate, &gate) == NEMGMT_OK);
	REQUIRE(waitUntil([&] { return gate.entered.load(); }, 3000));
	size_t accepted = 0;
	int rc = NEMGMT_OK;
	for (int i = 0; i < 1000 && rc == NEMGMT_OK; ++i) {
		rc = readRdac(p, r);
		if (rc == NEMGMT_OK) ++accepted;
	}
	CHECK(rc == NEMGMT_ERR_BUSY);
	CHECK(accepted > 0);
	// The heartbeat cannot be stopped either: the peer stays open.
	CHECK(NEMGMT_API_closePeer(p) == NEMGMT_ERR_BUSY);
	nemgmt_address_t a;
	memset(&a, 0, sizeof(a));
	a.struct_size = sizeof(a);
	CHECK(NEMGMT_API_getPeerAddress(p, &a) == NEMGMT_OK);
	CHECK(r.count() == 0);
	gate.open();
	CHECK(r.wait(accepted));
	CHECK(gate.results.wait(1));
	std::this_thread::sleep_for(std::chrono::milliseconds(100));
	CHECK(r.count() == accepted);          // none for the refused call
	CHECK(r.countOf(NEMGMT_OK) == accepted);
	CHECK(NEMGMT_API_closePeer(p) == NEMGMT_OK);
}
