#include "PeerIni.h"

#include <stdint.h>

#include "../command/HeartbeatCommand.h"
#include "../ini/IniSection.h"
#include "../message/FwVersion.h"

namespace CCMessaging {
	namespace {
		// 1..4294967295. Not CCIni::parseCount: with a 32-bit size_t it overflows before the check.
		bool parseU32(const std::string& text, uint32_t& out) {
			uint64_t v = 0;
			for (char c : text) {
				if (c < '0' || c > '9') return false;
				v = v * 10 + static_cast<uint64_t>(c - '0');
				if (v > UINT32_MAX) return false;
			}
			if (v == 0) return false;   // empty or zero
			out = static_cast<uint32_t>(v);
			return true;
		}
	}

	bool readPeerIni(const std::string& path, PeerConfig& cfg) {
		try {
			PeerConfig next = cfg;           // assigned only if everything parses
			const bool ok = CCIni::readSection(path, "peer config", "peer",
				[&next](const std::string& key, const std::string& value) {
					size_t n = 0;
					if (key == "peer_id") return parseU32(value, next.peerId);
					if (key == "fw_version") return CCMessage::parseFwVersion(value, next.fwVersion);
					if (key == "heartbeat_period_s") {
						// Longer than the reply wait, the same rule as loadPeerMgmt().
						if (!CCIni::parseCount(value, 3600, n) || n * 1000 <= CCCommand::kHeartbeatReplyTimeoutMs)
							return false;
						next.module.periodMs = static_cast<uint32_t>(n * 1000);
					} else if (key == "max_peers") {
						if (!CCIni::parseCount(value, 4096, n)) return false;
						next.module.maxPeers = n;
					} else {
						LogPrint(WARN_LOG, "peer config: [peer] unknown key %s is ignored", key.c_str());
					}
					return true;
				});
			if (ok) cfg = next;
			return ok;
		} catch (...) {
			return false;
		}
	}
}
