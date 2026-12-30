#include "FirmwareIni.h"

#include <utility>

#include "../ini/IniSection.h"
#include "../message/FwVersion.h"

namespace CCMessaging {
	bool readFirmwareIni(const std::string& path, FirmwareConfig& cfg) {
		try {
			FirmwareConfig next = cfg;          // assigned only if everything parses
			const bool ok = CCIni::readSection(path, "firmware config", "fwupdate",
				[&next](const std::string& key, const std::string& value) {
					size_t n = 0;
					if (key == "enabled") return CCIni::parseBool(value, next.enabled);
					if (key == "allow_network") return CCIni::parseBool(value, next.allowNetwork);
					if (key == "dir") {
						if (value.empty() || value[0] != '/') return false;
						next.file.dir = value;
					} else if (key == "version") {
						return CCMessage::parseFwVersion(value, next.file.defaultVersion);
					} else if (key == "max_image_mb") {
						if (!CCIni::parseCount(value, 1024, n)) return false;
						next.maxImageSize = static_cast<uint32_t>(n) * 1024u * 1024u;   // at most 2^30
					} else if (key == "session_timeout_s") {
						if (!CCIni::parseCount(value, 86400, n)) return false;
						next.sessionTimeoutMs = static_cast<uint64_t>(n) * 1000u;
					} else if (key != "reply_timeout_ms" && key != "open_timeout_ms" && key != "busy_retries"
					           && key != "busy_retry_ms" && key != "max_resends" && key != "block_size") {
						LogPrint(WARN_LOG, "firmware config: [fwupdate] unknown key %s is ignored", key.c_str());
					}
					return true;
				});
			if (ok) cfg = std::move(next);
			return ok;
		} catch (...) {
			return false;
		}
	}
}
