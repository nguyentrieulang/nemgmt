// init/deinit, peers and argument checks of the public API (LLD docs/LLD-api-cmdline.md, cases
// 21-28, 34, 35).
#include "api_sim.h"
#include "peermgmt/LocalPeerMgmt.h"
#include "worker/worker.h"

using namespace apitest;
using CCMessaging::MessageRouter;

namespace {
	// A UDP socket of the test that keeps a port busy.
	struct BoundSocket {
		int fd;
		bool ok = false;
		explicit BoundSocket(uint16_t port) : fd(socket(AF_INET, SOCK_DGRAM, 0)) {
			sockaddr_in a{};
			a.sin_family = AF_INET;
			a.sin_port = htons(port);
			a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
			ok = fd >= 0 && bind(fd, reinterpret_cast<sockaddr*>(&a), sizeof(a)) == 0;
		}
		~BoundSocket() { if (fd >= 0) close(fd); }
	};
}

TEST(api_before_init) {
	Results r;
	nemgmt_peer_t p = 7;
	int online = 0;
	nemgmt_address_t a;
	memset(&a, 0, sizeof(a));
	a.struct_size = sizeof(a);
	for (int rc : callAll(1, r)) CHECK(rc == NEMGMT_ERR_NOT_INIT);
	CHECK(NEMGMT_API_updateFirmware(1, "x", "1.0.0", onFw, &r) == NEMGMT_ERR_NOT_INIT);
	CHECK(NEMGMT_API_openPeer(nullptr, 0, &p) == NEMGMT_ERR_NOT_INIT);
	CHECK(NEMGMT_API_closePeer(1) == NEMGMT_ERR_NOT_INIT);
	CHECK(NEMGMT_API_isOnline(1, &online) == NEMGMT_ERR_NOT_INIT);
	CHECK(NEMGMT_API_getPeerAddress(1, &a) == NEMGMT_ERR_NOT_INIT);
	CHECK(NEMGMT_API_getLocalAddress(&a) == NEMGMT_ERR_NOT_INIT);
	CHECK(NEMGMT_API_deinit() == NEMGMT_ERR_NOT_INIT);
	CHECK(strcmp(NEMGMT_API_getVersion(), "") != 0);
	// The names of LLD 4.9: the command line prints them and its test compares them.
	const std::pair<int, const char*> names[] = {
		{NEMGMT_OK, "ok"}, {NEMGMT_ERR_NOT_INIT, "not initialised"},
		{NEMGMT_ERR_ALREADY_INIT, "already initialised"}, {NEMGMT_ERR_STOPPING, "stopping"},
		{NEMGMT_ERR_ARG, "invalid argument"}, {NEMGMT_ERR_BAD_PEER, "unknown peer"},
		{NEMGMT_ERR_BIND, "cannot open port"}, {NEMGMT_ERR_CONFIG, "configuration error"},
		{NEMGMT_ERR_WRONG_THREAD, "wrong thread"}, {NEMGMT_ERR_NO_MEMORY, "out of memory"},
		{NEMGMT_ERR_NOT_ALLOWED, "not allowed"}, {NEMGMT_ERR_NO_BLOCKING_POOL, "no blocking pool"},
		{NEMGMT_ERR_BUSY, "busy"}, {NEMGMT_ERR_TOO_MANY_PEERS, "too many peers"},
		{NEMGMT_ERR_INTERNAL, "internal error"}, {NEMGMT_ERR_TIMEOUT, "timeout"},
		{NEMGMT_ERR_SEND, "send failed"}, {NEMGMT_ERR_BAD_REPLY, "bad reply"},
		{NEMGMT_ERR_DEVICE_FAIL, "device fail"}, {NEMGMT_ERR_DEVICE_FORMAT, "device bad format"},
		{NEMGMT_ERR_CANCELLED, "cancelled"}, {NEMGMT_ERR_FW_IMAGE, "image error"},
		{NEMGMT_ERR_FW_VERSION_REFUSED, "version refused"}, {NEMGMT_ERR_FW_REJECTED, "rejected"},
		{NEMGMT_ERR_FW_SERVER_BUSY, "server busy"}, {NEMGMT_ERR_FW_UNVERIFIED, "unverified"},
		{NEMGMT_ERR_FW_TRANSFER, "transfer failed"}, {NEMGMT_ERR_FW_APPLY, "apply failed"},
		{NEMGMT_ERR_FW_VERSION_MISMATCH, "version mismatch"}, {NEMGMT_ERR_FW_NO_REPLY, "no reply"},
		{NEMGMT_ERR_FW_RESULT_TIMEOUT, "result timeout"}, {12345, "unknown"},
	};
	for (const auto& name : names) CHECK(strcmp(NEMGMT_API_resultName(name.first), name.second) == 0);
	CHECK(r.count() == 0);
}

TEST(api_init_twice_and_reinit) {
	Results r;
	const nemgmt_config_t cfg = config();
	nemgmt_peer_t first = 0, second = 0;
	{
		ApiSession session(cfg);
		REQUIRE(session.rc == NEMGMT_OK);
		CHECK(NEMGMT_API_init(&cfg) == NEMGMT_ERR_ALREADY_INIT);
		Sim sim;
		REQUIRE(sim.channel != 0);
		REQUIRE(NEMGMT_API_openPeer(nullptr, 0, &first) == NEMGMT_OK);
		REQUIRE(readRdac(first, r) == NEMGMT_OK);
		REQUIRE(r.wait(1));
		CHECK(r.at(0) == NEMGMT_OK);
	}
	ApiSession session(cfg);
	REQUIRE(session.rc == NEMGMT_OK);
	Sim sim;
	REQUIRE(sim.channel != 0);
	REQUIRE(NEMGMT_API_openPeer(nullptr, 0, &second) == NEMGMT_OK);
	CHECK(second != first && second > first);
	CHECK(readRdac(first, r) == NEMGMT_ERR_BAD_PEER);
	REQUIRE(readRdac(second, r) == NEMGMT_OK);
	REQUIRE(r.wait(2));
	CHECK(r.at(1) == NEMGMT_OK);
}

TEST(api_init_port_busy_cleans_up) {
	nemgmt_config_t cfg = config();
	cfg.local_port = testPort(kBusyPort);
	BoundSocket busy(cfg.local_port);
	REQUIRE(busy.ok);
	CHECK(NEMGMT_API_init(&cfg) == NEMGMT_ERR_BIND);
	CHECK(CCWorker::WorkerManagement::getStats().empty());
	CHECK(CCPeer::LocalPeerMgmt::peerId() == 0);
	CHECK(NEMGMT_API_deinit() == NEMGMT_ERR_NOT_INIT);
	ApiSession session(config());
	CHECK(session.rc == NEMGMT_OK);
}

TEST(api_init_bad_config) {
	nemgmt_config_t cfg = config();
	CHECK(NEMGMT_API_init(nullptr) == NEMGMT_ERR_ARG);
	cfg.struct_size = sizeof(cfg) - 1;
	CHECK(NEMGMT_API_init(&cfg) == NEMGMT_ERR_ARG);
	cfg.struct_size = sizeof(cfg) + 8;
	CHECK(NEMGMT_API_init(&cfg) == NEMGMT_ERR_ARG);
	cfg = config("");
	CHECK(NEMGMT_API_init(&cfg) == NEMGMT_ERR_ARG);
	cfg = config();
	cfg.server_ip = "0.0.0.0";
	CHECK(NEMGMT_API_init(&cfg) == NEMGMT_ERR_ARG);
	cfg.server_ip = "224.0.0.1";
	CHECK(NEMGMT_API_init(&cfg) == NEMGMT_ERR_ARG);
	cfg.server_ip = nullptr;
	cfg.local_ip = "localhost";
	CHECK(NEMGMT_API_init(&cfg) == NEMGMT_ERR_ARG);

	const char* const bad[] = {
		"[peer]\nheartbeat_period_s = 1\n",
		"[network]\nlocal_prot = 1\n",
		"[network]\nserver_ip = 255.255.255.255\n",
		"[worker]\ncount = many\n",
		"[log]\nlevel = loud\n",
		"[fwupdate]\nblock_size = x\n",
	};
	for (const char* text : bad) {
		const std::string ini = writeFile("api_bad.ini", text);
		cfg = config(ini.c_str());
		cfg.server_ip = nullptr;
		const int rc = NEMGMT_API_init(&cfg);
		if (rc != NEMGMT_ERR_CONFIG) testReportFailure(__FILE__, __LINE__, text);
		CHECK(rc == NEMGMT_ERR_CONFIG);
		CHECK(CCWorker::WorkerManagement::getStats().empty());
		CHECK(CCPeer::LocalPeerMgmt::peerId() == 0);
	}
	cfg = config("/nonexistent/nemgmt.ini");
	CHECK(NEMGMT_API_init(&cfg) == NEMGMT_ERR_CONFIG);

	// The application already runs workers: refused, and they keep running.
	CCWorker::WorkerManagement::Init(1);
	cfg = config();
	CHECK(NEMGMT_API_init(&cfg) == NEMGMT_ERR_NOT_ALLOWED);
	CHECK(!CCWorker::WorkerManagement::getStats().empty());
	CCWorker::WorkerManagement::Shutdown();
	ApiSession session(cfg);
	CHECK(session.rc == NEMGMT_OK);
}

TEST(api_bad_args_no_callback) {
	Results r;
	ApiSession session(config());
	REQUIRE(session.rc == NEMGMT_OK);
	Sim sim;
	nemgmt_peer_t p = 0;
	REQUIRE(NEMGMT_API_openPeer(nullptr, 0, &p) == NEMGMT_OK);
	nemgmt_gpio_timing_t t = timing();
	void* u = &r;
	CHECK(NEMGMT_API_setGpio(p, 1, &t, nullptr, u) == NEMGMT_ERR_ARG);
	CHECK(NEMGMT_API_readGpio(p, nullptr, u) == NEMGMT_ERR_ARG);
	CHECK(NEMGMT_API_readRdac(p, nullptr, u) == NEMGMT_ERR_ARG);
	CHECK(NEMGMT_API_getDeviceInfo(p, nullptr, u) == NEMGMT_ERR_ARG);
	CHECK(NEMGMT_API_getPerformance(p, nullptr, u) == NEMGMT_ERR_ARG);
	CHECK(NEMGMT_API_updateFirmware(p, "x", "1.0.0", nullptr, u) == NEMGMT_ERR_ARG);
	CHECK(NEMGMT_API_setGpio(p, 1, nullptr, onStatus, u) == NEMGMT_ERR_ARG);
	t.struct_size = sizeof(t) - 1;
	CHECK(NEMGMT_API_setGpio(p, 1, &t, onStatus, u) == NEMGMT_ERR_ARG);
	t.struct_size = sizeof(t);
	CHECK(NEMGMT_API_setGpio(p, 100, &t, onStatus, u) == NEMGMT_ERR_ARG);
	CHECK(NEMGMT_API_manualTestGpio(p, 2, onStatus, u) == NEMGMT_ERR_ARG);
	CHECK(NEMGMT_API_setDac61416(p, 0, 0, 0, 4096, onStatus, u) == NEMGMT_ERR_ARG);
	CHECK(NEMGMT_API_updateFirmware(p, "x", "1.x", onFw, u) == NEMGMT_ERR_ARG);
	CHECK(NEMGMT_API_updateFirmware(p, "x", "0.0.0", onFw, u) == NEMGMT_ERR_ARG);
	CHECK(NEMGMT_API_updateFirmware(p, "x", nullptr, onFw, u) == NEMGMT_ERR_ARG);
	CHECK(NEMGMT_API_updateFirmware(p, "", "1.0.0", onFw, u) == NEMGMT_ERR_ARG);
	CHECK(NEMGMT_API_updateFirmware(p, nullptr, "1.0.0", onFw, u) == NEMGMT_ERR_ARG);
	CHECK(NEMGMT_API_openPeer(nullptr, 0, nullptr) == NEMGMT_ERR_ARG);
	CHECK(NEMGMT_API_isOnline(p, nullptr) == NEMGMT_ERR_ARG);
	// The handle is checked before the parameters.
	for (int rc : callAll(p + 1000, r)) CHECK(rc == NEMGMT_ERR_BAD_PEER);
	CHECK(NEMGMT_API_setGpio(0, 100, nullptr, onStatus, u) == NEMGMT_ERR_BAD_PEER);
	CHECK(NEMGMT_API_closePeer(p + 1000) == NEMGMT_ERR_BAD_PEER);
	std::this_thread::sleep_for(std::chrono::milliseconds(100));
	CHECK(r.count() == 0);
	for (uint16_t id : kDeviceRequestIds) CHECK(sim.state->count(id) == 0);
}

TEST(api_addresses) {
	const std::string ini = writeFile("api_net.ini",
		"[network]\nlocal_port = " + std::to_string(testPort(kAltPort))
		+ "\nserver_ip = 127.0.0.2\nserver_port = " + std::to_string(testPort(kOtherPort)) + "\n");
	nemgmt_config_t cfg = config(ini.c_str());
	cfg.server_ip = nullptr;     // from the ini file
	cfg.server_port = 0;
	ApiSession session(cfg);     // local_port: the argument wins over the ini file
	REQUIRE(session.rc == NEMGMT_OK);

	nemgmt_address_t a;
	memset(&a, 0, sizeof(a));
	CHECK(NEMGMT_API_getLocalAddress(&a) == NEMGMT_ERR_ARG);
	CHECK(NEMGMT_API_getLocalAddress(nullptr) == NEMGMT_ERR_ARG);
	a.struct_size = sizeof(a);
	REQUIRE(NEMGMT_API_getLocalAddress(&a) == NEMGMT_OK);
	CHECK(strcmp(a.ip, "127.0.0.1") == 0 && a.port == testPort(kClientPort));

	nemgmt_peer_t p = 0;
	REQUIRE(NEMGMT_API_openPeer(nullptr, 0, &p) == NEMGMT_OK);
	REQUIRE(NEMGMT_API_getPeerAddress(p, &a) == NEMGMT_OK);
	CHECK(strcmp(a.ip, "127.0.0.2") == 0 && a.port == testPort(kOtherPort));
	REQUIRE(NEMGMT_API_openPeer("127.0.0.3", 1234, &p) == NEMGMT_OK);
	REQUIRE(NEMGMT_API_getPeerAddress(p, &a) == NEMGMT_OK);
	CHECK(strcmp(a.ip, "127.0.0.3") == 0 && a.port == 1234);
	CHECK(NEMGMT_API_getPeerAddress(p, nullptr) == NEMGMT_ERR_ARG);

	const char* const bad[] = {"1.2.3", "0.0.0.0", "224.0.0.1", "255.255.255.255", "localhost", ""};
	for (const char* ip : bad) {
		nemgmt_peer_t out = 77;
		CHECK(NEMGMT_API_openPeer(ip, 1234, &out) == NEMGMT_ERR_ARG);
		CHECK(out == 0);
	}
	nemgmt_peer_t out = 77;
	CHECK(NEMGMT_API_openPeer("127.0.0.1", 0, &out) == NEMGMT_ERR_ARG && out == 0);
	CHECK(NEMGMT_API_openPeer(nullptr, 1234, &out) == NEMGMT_ERR_ARG && out == 0);
	CHECK(NEMGMT_API_openPeer("192.0.2.1", 1234, &out) == NEMGMT_ERR_CONFIG && out == 0);
}

TEST(api_no_blocking_pool) {
	Results r;
	const std::string ini = writeFile("api_nopool.ini", "[worker]\nblocking_threads = 0\n");
	const nemgmt_config_t cfg = config(ini.c_str());
	ApiSession session(cfg);
	REQUIRE(session.rc == NEMGMT_OK);
	Sim sim;
	nemgmt_peer_t p = 0;
	REQUIRE(NEMGMT_API_openPeer(nullptr, 0, &p) == NEMGMT_OK);
	CHECK(NEMGMT_API_updateFirmware(p, "x", "1.0.0", onFw, &r) == NEMGMT_ERR_NO_BLOCKING_POOL);
	REQUIRE(readRdac(p, r) == NEMGMT_OK);
	REQUIRE(r.wait(1));
	CHECK(r.at(0) == NEMGMT_OK);
}

TEST(api_peer_limit_and_close) {
	ApiSession session(config());
	REQUIRE(session.rc == NEMGMT_OK);
	std::vector<nemgmt_peer_t> peers;
	for (int i = 0; i < NEMGMT_MAX_PEERS; ++i) {
		nemgmt_peer_t p = 0;
		REQUIRE(NEMGMT_API_openPeer(nullptr, 0, &p) == NEMGMT_OK);
		peers.push_back(p);
	}
	nemgmt_peer_t extra = 9;
	CHECK(NEMGMT_API_openPeer(nullptr, 0, &extra) == NEMGMT_ERR_TOO_MANY_PEERS);
	CHECK(extra == 0);
	CHECK(NEMGMT_API_closePeer(peers[0]) == NEMGMT_OK);
	CHECK(NEMGMT_API_closePeer(peers[0]) == NEMGMT_ERR_BAD_PEER);
	CHECK(NEMGMT_API_openPeer(nullptr, 0, &extra) == NEMGMT_OK);
	CHECK(extra > peers.back());
}

TEST(api_close_last_blocks_source) {
	ApiSession session(config());
	REQUIRE(session.rc == NEMGMT_OK);
	Sim sim;
	REQUIRE(sim.channel != 0);
	const CCPeer::PeerPtr client = MessageRouter::udpPeer(sim.channel, "127.0.0.1", testPort(kClientPort));
	REQUIRE(client != nullptr);
	const CCMessage::HeartbeatMsg packet(MSG_HEARTBEAT_REPLY_ID, 4242);
	const uint64_t before = MessageRouter::stats().droppedSource;

	// Nothing is allowed before the first openPeer.
	MessageRouter::send(*client, packet);
	CHECK(waitUntil([&] { return MessageRouter::stats().droppedSource == before + 1; }, 2000));

	nemgmt_peer_t p = 0;
	REQUIRE(NEMGMT_API_openPeer(nullptr, 0, &p) == NEMGMT_OK);
	MessageRouter::send(*client, packet);
	std::this_thread::sleep_for(std::chrono::milliseconds(100));
	CHECK(MessageRouter::stats().droppedSource == before + 1);

	REQUIRE(NEMGMT_API_closePeer(p) == NEMGMT_OK);
	MessageRouter::send(*client, packet);
	CHECK(waitUntil([&] { return MessageRouter::stats().droppedSource >= before + 2; }, 2000));
}

TEST(api_online) {
	const std::string ini = writeFile("api_online.ini", "[peer]\nheartbeat_period_s = 3\n");
	const nemgmt_config_t cfg = config(ini.c_str());
	ApiSession session(cfg);
	REQUIRE(session.rc == NEMGMT_OK);
	Sim sim;
	nemgmt_peer_t up = 0, down = 0;
	REQUIRE(NEMGMT_API_openPeer(nullptr, 0, &up) == NEMGMT_OK);
	REQUIRE(NEMGMT_API_openPeer("127.0.0.1", testPort(kOtherPort), &down) == NEMGMT_OK);
	int online = -1;
	CHECK(waitUntil([&] { return NEMGMT_API_isOnline(up, &online) == NEMGMT_OK && online == 1; }, 8000));
	REQUIRE(NEMGMT_API_isOnline(down, &online) == NEMGMT_OK);
	CHECK(online == 0);
}
