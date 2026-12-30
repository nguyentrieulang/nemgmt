#include "NetworkIni.h"

#include <algorithm>
#include <string.h>
#include <arpa/inet.h>

#include "../ini/IniSection.h"

namespace CCMessaging {
	namespace {
		constexpr size_t kMaxAllowedClients = 32;

		// Address as inet_ntop writes it. false: not a numeric IPv4 address.
		bool canonicalIpv4(const std::string& text, std::string& out, uint32_t& hostOrder) {
			// An embedded NUL would cut the text short for inet_pton.
			if (strlen(text.c_str()) != text.size() || !parseIpv4(text.c_str(), hostOrder)) return false;
			const uint32_t net = htonl(hostOrder);
			char buf[INET_ADDRSTRLEN];
			if (inet_ntop(AF_INET, &net, buf, sizeof(buf)) == nullptr) return false;
			out = buf;
			return true;
		}

		bool parseUnicast(const std::string& text, std::string& out) {
			uint32_t a = 0;
			std::string ip;
			if (!canonicalIpv4(text, ip, a) || !isUnicastV4(a)) return false;
			out = ip;
			return true;
		}

		bool parsePort(const std::string& text, uint16_t& out) {
			size_t n = 0;
			if (!CCIni::parseCount(text, 65535, n)) return false;
			out = static_cast<uint16_t>(n);
			return true;
		}

		// Comma separated unicast addresses. An empty item (also an empty value) is an error.
		bool parseAllowList(const std::string& text, std::vector<std::string>& out) {
			std::vector<std::string> list;
			size_t items = 0;
			size_t start = 0;
			for (;;) {
				const size_t comma = text.find(',', start);
				const size_t end = comma == std::string::npos ? text.size() : comma;
				size_t first = start;
				size_t last = end;
				while (first < last && (text[first] == ' ' || text[first] == '\t')) ++first;
				while (last > first && (text[last - 1] == ' ' || text[last - 1] == '\t')) --last;
				std::string ip;
				if (++items > kMaxAllowedClients || !parseUnicast(text.substr(first, last - first), ip))
					return false;
				if (std::find(list.begin(), list.end(), ip) == list.end()) list.push_back(ip);
				if (comma == std::string::npos) break;
				start = comma + 1;
			}
			out = std::move(list);
			return true;
		}
	}

	bool parseIpv4(const char* text, uint32_t& hostOrder) {
		if (text == nullptr) return false;
		in_addr a;
		if (inet_pton(AF_INET, text, &a) != 1) return false;
		hostOrder = ntohl(a.s_addr);
		return true;
	}

	bool readNetworkIni(const std::string& path, NetworkConfig& cfg) {
		try {
			NetworkConfig next = cfg;           // assigned only if everything parses
			next.present = false;
			const bool ok = CCIni::readSection(path, "network config", "network",
				[&next](const std::string& key, const std::string& value) {
					if (key == "local_ip") {
						uint32_t a = 0;
						std::string ip;
						// 0.0.0.0 (all interfaces) is allowed here, with a warning.
						if (!canonicalIpv4(value, ip, a) || (a >> 24) >= 224) return false;
						if (a == 0) LogPrint(WARN_LOG, "network config: local_ip 0.0.0.0 listens on every interface");
						next.localIp = ip;
						return true;
					}
					if (key == "local_port") return parsePort(value, next.localPort);
					if (key == "server_ip") return parseUnicast(value, next.serverIp);
					if (key == "server_port") return parsePort(value, next.serverPort);
					if (key == "allowed_clients") return parseAllowList(value, next.allowedClients);
					// A misspelled key must not silently leave a default in place.
					LogPrint(ERROR_LOG, "network config: [network] unknown key %s", key.c_str());
					return false;
				},
				&next.present);
			if (ok) cfg = std::move(next);
			return ok;
		} catch (...) {
			LogPrint(ERROR_LOG, "network config: cannot read %s", path.c_str());
			return false;
		}
	}
}
