#include "testlib.h"

#include <cstdio>
#include <string>
#include <vector>

#include "messaging/NetworkIni.h"

namespace {
// Writes text to a file of this process and returns its path.
std::string iniFile(const std::string& text) {
	const std::string path = testScratchDir() + "net.ini";
	FILE* f = std::fopen(path.c_str(), "w");
	if (f == nullptr) return std::string();
	std::fwrite(text.data(), 1, text.size(), f);
	std::fclose(f);
	return path;
}

bool readText(const std::string& text, CCMessaging::NetworkConfig& cfg) {
	return CCMessaging::readNetworkIni(iniFile(text), cfg);
}

// Fails and leaves cfg as it was.
bool rejected(const std::string& line) {
	CCMessaging::NetworkConfig cfg;
	cfg.localPort = 3400;
	if (readText("[network]\nlocal_ip = 127.0.0.9\n" + line + "\n", cfg)) return false;
	return cfg.localIp == "127.0.0.1" && cfg.serverIp == "127.0.0.1" && cfg.localPort == 3400
		&& cfg.serverPort == 3388 && cfg.allowedClients.empty() && !cfg.present;
}
}

TEST(net_ini_defaults_and_values) {
	const char* absent[] = {"", "[log]\nlevel = error\n", "[netwrok]\nserver_ip = 192.0.2.1\n"};
	for (const char* text : absent) {
		CCMessaging::NetworkConfig cfg;
		cfg.localPort = 3399;
		REQUIRE(readText(text, cfg));
		CHECK(!cfg.present);
		CHECK(cfg.localIp == "127.0.0.1" && cfg.serverIp == "127.0.0.1");
		CHECK(cfg.localPort == 3399 && cfg.serverPort == 3388);
		CHECK(cfg.allowedClients.empty());
	}

	CCMessaging::NetworkConfig empty;
	REQUIRE(readText("[network]\n; local_ip = 192.0.2.10\n", empty));
	CHECK(empty.present);
	CHECK(empty.localIp == "127.0.0.1");

	CCMessaging::NetworkConfig cfg;
	REQUIRE(readText("[network]\n"
		"local_ip = 192.0.2.10   ; comment\n"
		"local_port = 65535\n"
		"server_ip = 192.0.2.20\n"
		"server_port = 1\n"
		"allowed_clients = 192.0.2.10, 192.0.2.11\n", cfg));
	CHECK(cfg.present);
	CHECK(cfg.localIp == "192.0.2.10" && cfg.localPort == 65535);
	CHECK(cfg.serverIp == "192.0.2.20" && cfg.serverPort == 1);
	CHECK(cfg.allowedClients == (std::vector<std::string>{"192.0.2.10", "192.0.2.11"}));

	CCMessaging::NetworkConfig any;
	REQUIRE(readText("[network]\nlocal_ip = 0.0.0.0\n", any));
	CHECK(any.localIp == "0.0.0.0");

	CCMessaging::NetworkConfig missing;
	CHECK(!CCMessaging::readNetworkIni(testScratchDir() + "no-such-file.ini", missing));
}

TEST(net_ini_unknown_key_fails) {
	CHECK(rejected("server_lp = 192.0.2.20"));
	CHECK(rejected("allowed_client = 192.0.2.20"));
	CHECK(rejected("Server_ip = 192.0.2.20"));
}

TEST(net_ini_bad_address) {
	const char* bad[] = {"127.0.0.1x", "localhost", "", "::1", "127.0.0.1/8", "1.2.3", "256.0.0.1"};
	for (const char* v : bad) {
		CHECK(rejected(std::string("local_ip = ") + v));
		CHECK(rejected(std::string("server_ip = ") + v));
	}
	const char* notUnicast[] = {"224.0.0.1", "255.255.255.255"};
	for (const char* v : notUnicast) {
		CHECK(rejected(std::string("local_ip = ") + v));
		CHECK(rejected(std::string("server_ip = ") + v));
	}
	CHECK(rejected("server_ip = 0.0.0.0"));
	const char* ports[] = {"0", "65536", "", "-1", "3400x", "99999999999999999999"};
	for (const char* v : ports) {
		CHECK(rejected(std::string("local_port = ") + v));
		CHECK(rejected(std::string("server_port = ") + v));
	}

	uint32_t a = 0;
	CHECK(!CCMessaging::parseIpv4(nullptr, a));
	CHECK(CCMessaging::parseIpv4("127.0.0.2", a) && a == 0x7F000002u);
	CHECK(CCMessaging::isLoopbackV4(a) && CCMessaging::isUnicastV4(a));
	CHECK(!CCMessaging::isLoopbackV4(0) && !CCMessaging::isUnicastV4(0));
	CHECK(!CCMessaging::isUnicastV4(0xE0000001u) && CCMessaging::isUnicastV4(0xDFFFFFFFu));
}

TEST(net_ini_allowed_list) {
	CCMessaging::NetworkConfig cfg;
	REQUIRE(readText("[network]\nallowed_clients =   192.0.2.11 ,192.0.2.10,\t192.0.2.11  \n", cfg));
	CHECK(cfg.allowedClients == (std::vector<std::string>{"192.0.2.11", "192.0.2.10"}));

	const char* bad[] = {"", "192.0.2.1,", ",192.0.2.1", "192.0.2.1,,192.0.2.2", "192.0.2.1 192.0.2.2",
		"192.0.2.0/24", "fe80::1", "board1", "0.0.0.0", "224.0.0.1", "192.0.2.1, 255.255.255.255"};
	for (const char* v : bad) CHECK(rejected(std::string("allowed_clients = ") + v));

	std::string list = "192.0.2.1";
	for (int i = 2; i <= 32; ++i) list += ",192.0.2." + std::to_string(i);
	CCMessaging::NetworkConfig full;
	REQUIRE(readText("[network]\nallowed_clients = " + list + "\n", full));
	CHECK(full.allowedClients.size() == 32);
	CHECK(rejected("allowed_clients = " + list + ",192.0.2.33"));
}
