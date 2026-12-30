#ifndef NETWORK_INI_H_NEMGMT
#define NETWORK_INI_H_NEMGMT
#include <stdint.h>
#include <string>
#include <vector>

namespace CCMessaging {
	// Addresses of section [network]. The reader only fills this in: who may talk to whom is
	// decided by the application.
	struct NetworkConfig {
		std::string localIp = "127.0.0.1";
		uint16_t    localPort = 0;                 // the app sets its default before reading
		std::string serverIp = "127.0.0.1";
		uint16_t    serverPort = 3388;
		std::vector<std::string> allowedClients;   // canonical dotted text, no duplicates
		bool        present = false;               // the file has a [network] section
	};

	// Same contract as readPeerIni, except that an unknown key is an error: an absent section or
	// key keeps the value. false (reason logged, cfg unchanged): the file cannot be read, a key is
	// unknown or a value is invalid. Never throws.
	bool readNetworkIni(const std::string& path, NetworkConfig& cfg);

	// Numeric IPv4 only (inet_pton). false on nullptr or any other text.
	bool parseIpv4(const char* text, uint32_t& hostOrder);
	inline bool isLoopbackV4(uint32_t a) { return (a >> 24) == 127; }
	// Not 0.0.0.0, not multicast, not reserved or broadcast.
	inline bool isUnicastV4(uint32_t a) { return a != 0 && (a >> 24) < 224; }
}
#endif
