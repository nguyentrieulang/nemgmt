#include "FwClientIni.h"

#include <stddef.h>
#include <stdint.h>

#include "../ini/IniSection.h"
#include "../message/FwMsgIds.h"

namespace CCMessaging {
	namespace {
		constexpr size_t kMinTimeMs = 100, kMaxTimeMs = 600000, kMaxRetries = 100;

		bool parseTime(const std::string& value, uint64_t& out) {
			size_t n = 0;
			if (!CCIni::parseCount(value, kMaxTimeMs, n) || n < kMinTimeMs) return false;
			out = n;
			return true;
		}

		bool parseRetries(const std::string& value, uint32_t& out) {
			size_t n = 0;                        // "0" is allowed, parseCount refuses it
			if (value != "0" && !CCIni::parseCount(value, kMaxRetries, n)) return false;
			out = static_cast<uint32_t>(n);
			return true;
		}
	}

	bool readFwClientIni(const std::string& path, CCCommand::FwUpdateOptions& options) {
		CCCommand::FwUpdateOptions next = options;   // assigned only if everything parses
		const bool ok = CCIni::readSection(path, "firmware config", "fwupdate",
			[&next](const std::string& key, const std::string& value) {
				if (key == "reply_timeout_ms") return parseTime(value, next.replyTimeoutMs);
				if (key == "open_timeout_ms")  return parseTime(value, next.openTimeoutMs);
				if (key == "busy_retry_ms")    return parseTime(value, next.busyRetryMs);
				if (key == "busy_retries")     return parseRetries(value, next.busyRetries);
				if (key == "max_resends")      return parseRetries(value, next.maxResends);
				if (key == "block_size") {
					size_t n = 0;
					if (!CCIni::parseCount(value, CCMessage::kFwMaxBlockData, n)) return false;
					next.blockSize = static_cast<uint32_t>(n);
				} else if (key != "enabled" && key != "dir" && key != "version" && key != "max_image_mb"
				           && key != "session_timeout_s" && key != "allow_network") {   // the server's keys
					LogPrint(WARN_LOG, "firmware config: [fwupdate] unknown key %s is ignored", key.c_str());
				}
				return true;
			});
		if (ok) options = next;
		return ok;
	}
}
