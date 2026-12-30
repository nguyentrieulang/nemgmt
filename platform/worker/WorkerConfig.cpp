#include "WorkerConfig.h"
#include <errno.h>
#include <stdlib.h>
#include <exception>
#include <fstream>
#include <limits>
#include "../ini/inicpp.h"
#include "../log/ILog.h"

namespace CCWorker {
	namespace {
		std::string trimmed(const std::string& s) {
			size_t b = s.find_first_not_of(" \t\r\n");
			if (b == std::string::npos) return std::string();
			size_t e = s.find_last_not_of(" \t\r\n");
			return s.substr(b, e - b + 1);
		}

		// Whole string must be a decimal number <= maxValue.
		bool parseUnsigned(const std::string& text, unsigned long long maxValue, unsigned long long& out) {
			std::string s = trimmed(text);
			if (s.empty()) return false;
			for (char c : s)
				if (c < '0' || c > '9') return false;
			errno = 0;
			char* end = nullptr;
			unsigned long long v = strtoull(s.c_str(), &end, 10);
			if (errno != 0 || end == nullptr || *end != '\0' || v > maxValue) return false;
			out = v;
			return true;
		}

		// Reads key from section into out if present. false if present but not a valid number.
		template <class T>
		bool readNumber(ini::IniFile& file, const char* section, const char* key, T& out) {
			auto sec = file.find(section);
			if (sec == file.end()) return true;
			auto field = sec->second.find(key);
			if (field == sec->second.end()) return true;
			unsigned long long v = 0;
			if (!parseUnsigned(field->second.as<std::string>(), std::numeric_limits<T>::max(), v)) {
				LogPrint(ERROR_LOG, "worker config: [%s] %s is not a valid number", section, key);
				return false;
			}
			out = static_cast<T>(v);
			return true;
		}

		bool parseIndices(const std::string& text, std::vector<uint16_t>& out) {
			out.clear();
			size_t pos = 0;
			for (;;) {
				size_t comma = text.find(',', pos);
				std::string item = text.substr(pos, comma == std::string::npos ? std::string::npos : comma - pos);
				unsigned long long v = 0;
				if (!parseUnsigned(item, std::numeric_limits<uint16_t>::max(), v)) return false;
				out.push_back(static_cast<uint16_t>(v));
				if (comma == std::string::npos) return true;
				pos = comma + 1;
			}
		}
	}

	bool loadWorkerConfig(const std::string& path, WorkerConfig& cfg) {
		try {
			std::ifstream is(path.c_str());
			if (!is.is_open()) {
				LogPrint(ERROR_LOG, "worker config: cannot open %s", path.c_str());
				return false;
			}
			ini::IniFile file;
			file.decode(is);
			WorkerConfig next = cfg;              // assigned to cfg only if everything parses
			if (!readNumber(file, "worker", "count", next.numberWorker)) return false;
			if (!readNumber(file, "worker", "blocking_threads", next.blockingThreads)) return false;
			if (!readNumber(file, "worker", "blocking_queue_limit", next.blockingQueueLimit)) return false;
			if (!readNumber(file, "worker", "queue_limit", next.queueLimit)) return false;
			if (!readNumber(file, "worker", "drop_warn_interval_ms", next.dropWarnIntervalMs)) return false;
			if (!readNumber(file, "worker", "slow_callback_ms", next.slowCallbackMs)) return false;
			if (!readNumber(file, "worker", "late_timer_ms", next.lateTimerMs)) return false;
			if (!readNumber(file, "worker", "monitor_interval_ms", next.monitorIntervalMs)) return false;
			if (!readNumber(file, "worker", "stuck_worker_ms", next.stuckWorkerMs)) return false;
			if (!readNumber(file, "worker", "stats_log_interval_ms", next.statsLogIntervalMs)) return false;
			auto groups = file.find("worker.groups");
			if (groups != file.end()) {
				next.groups.clear();
				for (const auto& field : groups->second) {
					std::vector<uint16_t> indices;
					if (!parseIndices(field.second.as<std::string>(), indices)) {
						LogPrint(ERROR_LOG, "worker config: [worker.groups] %s is not a list of worker indices",
						         field.first.c_str());
						return false;
					}
					next.groups[field.first] = std::move(indices);
				}
			}
			cfg = std::move(next);
			return true;
		} catch (const std::exception& e) {
			LogPrint(ERROR_LOG, "worker config: cannot read %s: %s", path.c_str(), e.what());
			return false;
		} catch (...) {
			LogPrint(ERROR_LOG, "worker config: cannot read %s", path.c_str());
			return false;
		}
	}
}
