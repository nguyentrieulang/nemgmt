// The commands of the public API against a server played in the same process (LLD
// docs/LLD-api-cmdline.md, cases 29-33 and 43).
#include <algorithm>

#include "api_sim.h"
#include "firmwaremgmt/IFirmwareStore.h"
#include "messaging/FirmwareFeature.h"
#include "peermgmt/RemotePeerMgmt.h"

using namespace apitest;
using CCMessaging::MessageRouter;

namespace {
	struct MemoryStore : CCFirmware::IFirmwareStore {
		std::mutex m;
		std::vector<uint8_t> bytes;
		uint32_t applied = 0;
		CCFirmware::FwStoreResult begin(uint32_t length) override {
			std::lock_guard<std::mutex> g(m);
			bytes.assign(length, 0);
			return CCFirmware::FwStoreResult::kOk;
		}
		CCFirmware::FwStoreResult write(uint32_t offset, const uint8_t* data, size_t len) override {
			std::lock_guard<std::mutex> g(m);
			if (offset > bytes.size() || len > bytes.size() - offset) return CCFirmware::FwStoreResult::kIoError;
			std::copy(data, data + len, bytes.begin() + offset);
			return CCFirmware::FwStoreResult::kOk;
		}
		CCFirmware::FwStoreResult verify(uint32_t, uint32_t, const std::atomic<bool>&) override {
			return CCFirmware::FwStoreResult::kOk;
		}
		CCFirmware::FwStoreResult apply(uint32_t version) override {
			std::lock_guard<std::mutex> g(m);
			applied = version;
			return CCFirmware::FwStoreResult::kOk;
		}
		CCFirmware::FwStoreResult discard() override { return CCFirmware::FwStoreResult::kOk; }
		uint32_t runningVersion() override {
			std::lock_guard<std::mutex> g(m);
			return applied != 0 ? applied : CCMessage::fwVersion(1, 0, 0);
		}
	};

	struct Notified {
		std::mutex m;
		int count = 0, status = -1;
		std::string version;
	};
	void onNotify(int status, const char* version, void* user) {
		Notified* n = static_cast<Notified*>(user);
		std::lock_guard<std::mutex> g(n->m);
		++n->count;
		n->status = status;
		n->version = version;
	}

	// Calls the next command from the callback of the one before.
	struct Chain {
		Results results;
		nemgmt_peer_t peer = 0;
		std::atomic<int> nextRc{-1};
	};
	void onFirst(int r, void* user) {
		Chain* c = static_cast<Chain*>(user);
		c->nextRc = readRdac(c->peer, c->results);
		c->results.add(r, false);
	}
}

TEST(api_all_device_commands) {
	Results r, failed;
	ApiSession session(config());
	REQUIRE(session.rc == NEMGMT_OK);
	Sim sim;
	nemgmt_peer_t p = 0;
	REQUIRE(NEMGMT_API_openPeer(nullptr, 0, &p) == NEMGMT_OK);
	const std::vector<int> rcs = callAll(p, r);
	for (int rc : rcs) CHECK(rc == NEMGMT_OK);
	REQUIRE(r.wait(kAllCommands));
	CHECK(r.countOf(NEMGMT_OK) == kAllCommands);
	for (uint16_t id : kDeviceRequestIds) CHECK(sim.state->count(id) == 1);
	{
		std::lock_guard<std::mutex> g(r.m);
		CHECK(r.withData == 6);      // gpio list, flash id, rdac, max2871, info, performance
		CHECK(r.gpio.struct_size == sizeof(r.gpio) && r.gpio.count == 2 && r.entries.size() == 2);
		if (r.entries.size() == 2) {
			CHECK(r.entries[0].index == 5 && r.entries[0].p_on == 1 && r.entries[0].t_off == 4);
			CHECK(r.entries[1].index == 6 && r.entries[1].t_on == 12 && r.entries[1].p_off == 1);
		}
		CHECK(r.flash.mfg_id == 0x20 && r.flash.mem_type == 0xBA && r.flash.mem_capacity == 0x19);
		CHECK(r.rdac.struct_size == sizeof(r.rdac) && r.rdac.value == 513);
		CHECK(r.max.reg6 == 0x12345678 && r.max.read_status == 1 && r.max.die == 2 && r.max.adc == 3
			&& r.max.adcv == 4 && r.max.vco == 5);
	}
	// The parameters reach the wire: the last bytes of the request are its VALUE.
	const std::vector<uint8_t> mask = sim.state->bytes(MSG_MANUAL_GPIO_MASK_ID);
	REQUIRE(mask.size() >= 12);
	CHECK(mask[mask.size() - 9] == 1 && mask[mask.size() - 5] == 2 && mask[mask.size() - 1] == 3);
	const std::vector<uint8_t> freq = sim.state->bytes(MSG_DAC_SET_FREQ_ID);
	REQUIRE(!freq.empty());
	CHECK(freq.back() == 100);

	// The device refuses, and answers with the wrong kind of reply.
	sim.state->status = 1;
	REQUIRE(NEMGMT_API_saveGpio(p, onStatus, &failed) == NEMGMT_OK);
	REQUIRE(failed.wait(1));
	CHECK(failed.at(0) == NEMGMT_ERR_DEVICE_FAIL);
	REQUIRE(readRdac(p, failed) == NEMGMT_OK);
	REQUIRE(failed.wait(2));
	CHECK(failed.at(1) == NEMGMT_ERR_DEVICE_FAIL);
	sim.state->status = 2;
	REQUIRE(NEMGMT_API_readGpio(p, onGpio, &failed) == NEMGMT_OK);
	REQUIRE(failed.wait(3));
	CHECK(failed.at(2) == NEMGMT_ERR_DEVICE_FORMAT);
	sim.state->status = 0;
	sim.state->mode = Sim::kWrongType;
	REQUIRE(readRdac(p, failed) == NEMGMT_OK);
	REQUIRE(failed.wait(4));
	CHECK(failed.at(3) == NEMGMT_ERR_BAD_REPLY);
	std::lock_guard<std::mutex> g(failed.m);
	CHECK(failed.withData == 0);
}

TEST(api_info_and_perf) {
	Results r;
	ApiSession session(config());
	REQUIRE(session.rc == NEMGMT_OK);
	Sim sim;
	nemgmt_peer_t p = 0;
	REQUIRE(NEMGMT_API_openPeer(nullptr, 0, &p) == NEMGMT_OK);
	REQUIRE(NEMGMT_API_getDeviceInfo(p, onData<nemgmt_device_info_t, &Results::info>, &r) == NEMGMT_OK);
	REQUIRE(r.wait(1));
	REQUIRE(NEMGMT_API_getPerformance(p, onData<nemgmt_perf_t, &Results::perf>, &r) == NEMGMT_OK);
	REQUIRE(r.wait(2));
	std::lock_guard<std::mutex> g(r.m);
	CHECK(r.codes[0] == NEMGMT_OK && r.codes[1] == NEMGMT_OK && r.withData == 2);
	CHECK(r.info.struct_size == sizeof(r.info) && r.info.has_fw_version == 1);
	CHECK(strcmp(r.info.fw_version, "1.2.3") == 0);
	CHECK(r.perf.struct_size == sizeof(r.perf) && r.perf.seq == 7 && r.perf.age_ms == 10
		&& r.perf.interval_ms == 1000);
	CHECK(r.perf.has_cpu == 1 && r.perf.cpu_centi_percent == 2500);
	CHECK(r.perf.has_ram_used == 1 && r.perf.ram_used_kib == 1111);
	CHECK(r.perf.has_ram_total == 1 && r.perf.ram_total_kib == 2222);
	REQUIRE(r.perf.counter_count == 3);
	CHECK(r.perf.counter_id[0] == NEMGMT_PERF_ID_CPU && r.perf.counter_value[0] == 2500);
	CHECK(r.perf.counter_id[1] == NEMGMT_PERF_ID_RAM_USED && r.perf.counter_value[1] == 1111);
	CHECK(r.perf.counter_id[2] == NEMGMT_PERF_ID_RAM_TOTAL && r.perf.counter_value[2] == 2222);
}

// A counter the public header cannot name reaches the application, and a full sample fits.
TEST(api_perf_counter_list) {
	Results r;
	ApiSession session(config());
	REQUIRE(session.rc == NEMGMT_OK);
	Sim sim;
	using CCMessaging::MessageRouter;
	MessageRouter::registerHandler(MSG_PERF_GET_ID,
		[](std::unique_ptr<CCMessage::IMessage> msg, CCPeer::PeerPtr from) {
			auto* in = dynamic_cast<CCMessage::IIPBaseMessage*>(msg.get());
			if (in == nullptr) return;
			CCMessage::PerfGetReply out;
			out.setSample(8, 0, 1000);
			out.add(NEMGMT_PERF_ID_CPU, 100);
			for (uint16_t i = 1; i < NEMGMT_PERF_MAX_COUNTERS; ++i) out.add(900 + i, (1ull << 40) + i);
			out.setTID(in->getTID());
			MessageRouter::send(*from, out);
		});
	nemgmt_peer_t p = 0;
	REQUIRE(NEMGMT_API_openPeer(nullptr, 0, &p) == NEMGMT_OK);
	REQUIRE(NEMGMT_API_getPerformance(p, onData<nemgmt_perf_t, &Results::perf>, &r) == NEMGMT_OK);
	REQUIRE(r.wait(1));
	std::lock_guard<std::mutex> g(r.m);
	REQUIRE(r.codes[0] == NEMGMT_OK && r.withData == 1);
	CHECK(r.perf.has_cpu == 1 && r.perf.has_ram_used == 0 && r.perf.has_ram_total == 0);
	REQUIRE(r.perf.counter_count == NEMGMT_PERF_MAX_COUNTERS);
	CHECK(r.perf.counter_id[0] == NEMGMT_PERF_ID_CPU && r.perf.counter_value[0] == 100);
	CHECK(r.perf.counter_id[1] == 901 && r.perf.counter_value[1] == (1ull << 40) + 1);
	CHECK(r.perf.counter_id[63] == 963 && r.perf.counter_value[63] == (1ull << 40) + 63);
}

// A value that cannot be true is neither in its own field nor in the list.
TEST(api_perf_implausible_dropped) {
	Results r;
	ApiSession session(config());
	REQUIRE(session.rc == NEMGMT_OK);
	Sim sim;
	using CCMessaging::MessageRouter;
	MessageRouter::registerHandler(MSG_PERF_GET_ID,
		[](std::unique_ptr<CCMessage::IMessage> msg, CCPeer::PeerPtr from) {
			auto* in = dynamic_cast<CCMessage::IIPBaseMessage*>(msg.get());
			if (in == nullptr) return;
			CCMessage::PerfGetReply out;
			out.setSample(9, 0, 1000);
			out.add(NEMGMT_PERF_ID_CPU, 10001);
			out.add(NEMGMT_PERF_ID_RAM_USED, 1111);
			out.setTID(in->getTID());
			MessageRouter::send(*from, out);
		});
	nemgmt_peer_t p = 0;
	REQUIRE(NEMGMT_API_openPeer(nullptr, 0, &p) == NEMGMT_OK);
	REQUIRE(NEMGMT_API_getPerformance(p, onData<nemgmt_perf_t, &Results::perf>, &r) == NEMGMT_OK);
	REQUIRE(r.wait(1));
	std::lock_guard<std::mutex> g(r.m);
	REQUIRE(r.codes[0] == NEMGMT_OK && r.withData == 1);
	CHECK(r.perf.has_cpu == 0 && r.perf.has_ram_used == 1);
	REQUIRE(r.perf.counter_count == 1);
	CHECK(r.perf.counter_id[0] == NEMGMT_PERF_ID_RAM_USED && r.perf.counter_value[0] == 1111);
}

TEST(api_firmware_e2e) {
	Results r;
	Notified notified;
	std::vector<uint8_t> image;
	for (int i = 0; i < 3000; ++i) image.push_back(static_cast<uint8_t>(i * 11 + 3));
	const std::string path = writeFile("api_fw.img", std::string(image.begin(), image.end()));
	auto store = std::make_shared<MemoryStore>();

	// Torn down in the order of an application: stop the firmware module, deinit, unload.
	struct Unload { ~Unload() { CCMessaging::unloadFirmware(); } } unload;
	nemgmt_config_t cfg = config();
	cfg.fw_notify = onNotify;
	cfg.fw_notify_user = &notified;
	ApiSession session(cfg);
	REQUIRE(session.rc == NEMGMT_OK);
	struct Stop { ~Stop() { CCMessaging::stopFirmware(); } } stop;
	Sim sim(kServerPort, false);
	CCMessaging::FirmwareConfig fw;
	fw.store = store;
	REQUIRE(CCMessaging::loadFirmware(fw) == CCMessaging::LoadResult::kOn);
	nemgmt_peer_t p = 0;
	REQUIRE(NEMGMT_API_openPeer(nullptr, 0, &p) == NEMGMT_OK);
	// The notify goes to the peers that are online.
	CCPeer::RemotePeerMgmt::heartbeatSeen(100,
		MessageRouter::udpPeer(sim.channel, "127.0.0.1", testPort(kClientPort)));

	REQUIRE(NEMGMT_API_updateFirmware(p, path.c_str(), "2.0.0", onFw, &r) == NEMGMT_OK);
	REQUIRE(r.wait(1, 30000));
	REQUIRE(waitUntil([&] {
		std::lock_guard<std::mutex> g(notified.m);
		return notified.count > 0;
	}, 10000));
	{
		std::lock_guard<std::mutex> g(r.m);
		CHECK(r.codes[0] == NEMGMT_OK && r.fwReports == 1);
		CHECK(r.fw.struct_size == sizeof(r.fw));
		CHECK(strcmp(r.fw.target_version, "2.0.0") == 0);
		CHECK(strcmp(r.fw.server_version, "2.0.0") == 0);
	}
	{
		std::lock_guard<std::mutex> g(notified.m);
		CHECK(notified.status == 0 && notified.version == "2.0.0");
	}
	std::lock_guard<std::mutex> g(store->m);
	CHECK(store->bytes == image && store->applied == CCMessage::fwVersion(2, 0, 0));
}

TEST(api_close_pending_still_called) {
	Results r;
	ApiSession session(config());
	REQUIRE(session.rc == NEMGMT_OK);
	Sim sim;
	sim.state->mode = Sim::kSilent;
	nemgmt_peer_t p = 0;
	REQUIRE(NEMGMT_API_openPeer(nullptr, 0, &p) == NEMGMT_OK);
	REQUIRE(readRdac(p, r) == NEMGMT_OK);
	REQUIRE(NEMGMT_API_closePeer(p) == NEMGMT_OK);
	REQUIRE(r.wait(1));
	std::this_thread::sleep_for(std::chrono::milliseconds(200));
	CHECK(r.count() == 1 && r.at(0) == NEMGMT_ERR_TIMEOUT);
}

TEST(api_two_peers_same_addr) {
	Results r;
	ApiSession session(config());
	REQUIRE(session.rc == NEMGMT_OK);
	Sim sim;
	nemgmt_peer_t a = 0, b = 0;
	REQUIRE(NEMGMT_API_openPeer(nullptr, 0, &a) == NEMGMT_OK);
	REQUIRE(NEMGMT_API_openPeer(nullptr, 0, &b) == NEMGMT_OK);
	CHECK(a != b);
	REQUIRE(NEMGMT_API_closePeer(a) == NEMGMT_OK);
	REQUIRE(readRdac(b, r) == NEMGMT_OK);
	REQUIRE(r.wait(1));
	CHECK(r.at(0) == NEMGMT_OK);
}

TEST(api_call_from_callback) {
	Chain chain;
	ApiSession session(config());
	REQUIRE(session.rc == NEMGMT_OK);
	Sim sim;
	REQUIRE(NEMGMT_API_openPeer(nullptr, 0, &chain.peer) == NEMGMT_OK);
	REQUIRE(NEMGMT_API_saveGpio(chain.peer, onFirst, &chain) == NEMGMT_OK);
	REQUIRE(chain.results.wait(2));
	CHECK(chain.nextRc == NEMGMT_OK);
	CHECK(chain.results.countOf(NEMGMT_OK) == 2);
}
