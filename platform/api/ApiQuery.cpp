#include <string.h>
#include <array>
#include <memory>
#include <new>
#include <string>
#include <utility>

#include "ApiCall.h"
#include "ApiResult.h"
#include "ApiState.h"
#include "../command/FwUpdateCommand.h"
#include "../command/GetDeviceInfoCommand.h"
#include "../command/PerfGetCommand.h"
#include "../message/FwVersion.h"
#include "../message/PerfGetReply.h"
#include "../performancemgmt/PerfCounterIds.h"

namespace CCApi {
	namespace {
		static_assert(NEMGMT_PERF_MAX_COUNTERS >= CCMessage::kPerfReplyMaxEntries,
			"never raise NEMGMT_PERF_MAX_COUNTERS: it is ABI");
		static_assert(NEMGMT_PERF_ID_CPU == CCPerformance::kPerfCpuUsage
			&& NEMGMT_PERF_ID_RAM_USED == CCPerformance::kPerfRamUsed
			&& NEMGMT_PERF_ID_RAM_TOTAL == CCPerformance::kPerfRamTotal, "counter ids");

		using VersionText = std::array<char, NEMGMT_VERSION_TEXT_MAX>;

		// The report of a command that never ran.
		nemgmt_fw_report_t emptyReport(const VersionText& target) {
			nemgmt_fw_report_t report{};
			report.struct_size = sizeof(report);
			report.step = NEMGMT_FW_STEP_LOAD;
			memcpy(report.target_version, target.data(), sizeof(report.target_version));
			return report;
		}
	}
}

using namespace CCApi;

extern "C" int NEMGMT_API_getDeviceInfo(nemgmt_peer_t peer, nemgmt_device_info_cb cb, void* user) try {
	CallGate gate;                           // first: destroyed last, after every PeerPtr
	if (gate.error() != NEMGMT_OK) return gate.error();
	if (cb == nullptr) return NEMGMT_ERR_ARG;
	CCPeer::PeerPtr to = findPeer(peer);
	if (!to) return NEMGMT_ERR_BAD_PEER;
	auto state = std::make_shared<CallState>();
	auto ticket = std::make_shared<Ticket>(state, [cb, user](int r) { cb(r, nullptr, user); });
	const bool created = CCCommand::GetDeviceInfoCommand::create(std::move(to),
		[ticket = std::move(ticket), cb, user](CCCommand::DeviceInfoResult r, const CCCommand::DeviceInfo& info) {
			const int code = toResult(r);
			nemgmt_device_info_t out{};
			out.struct_size = sizeof(out);
			if (code == NEMGMT_OK && info.fwVersion != 0) {
				out.has_fw_version = 1;
				formatVersion(out.fw_version, info.fwVersion);
			}
			ticket->report([&] { cb(code, code == NEMGMT_OK ? &out : nullptr, user); });
		});
	if (!created) return NEMGMT_ERR_BUSY;
	// Keep accept() a statement of its own, after create(): see ApiDevice.cpp.
	return state->accept() ? NEMGMT_OK : NEMGMT_ERR_INTERNAL;
} catch (const std::bad_alloc&) {
	return NEMGMT_ERR_NO_MEMORY;
} catch (...) {
	return NEMGMT_ERR_INTERNAL;
}

extern "C" int NEMGMT_API_getPerformance(nemgmt_peer_t peer, nemgmt_perf_cb cb, void* user) try {
	CallGate gate;
	if (gate.error() != NEMGMT_OK) return gate.error();
	if (cb == nullptr) return NEMGMT_ERR_ARG;
	CCPeer::PeerPtr to = findPeer(peer);
	if (!to) return NEMGMT_ERR_BAD_PEER;
	auto state = std::make_shared<CallState>();
	auto ticket = std::make_shared<Ticket>(state, [cb, user](int r) { cb(r, nullptr, user); });
	const bool created = CCCommand::PerfGetCommand::create(std::move(to),
		[ticket = std::move(ticket), cb, user](CCCommand::PerfPollResult r, const CCCommand::PerfPollSample& sample) {
			const int code = toResult(r);
			nemgmt_perf_t out{};
			out.struct_size = sizeof(out);
			out.seq = sample.seq;
			out.age_ms = sample.ageMs;
			out.interval_ms = sample.intervalMs;
			for (const CCMessage::PerfEntry& e : sample.values) {
				if (out.counter_count < NEMGMT_PERF_MAX_COUNTERS) {
					out.counter_id[out.counter_count] = e.id;
					out.counter_value[out.counter_count] = e.value;
					++out.counter_count;
				}
				if (e.id == CCPerformance::kPerfCpuUsage) {
					out.has_cpu = 1;
					out.cpu_centi_percent = static_cast<uint32_t>(e.value);   // the command keeps 0..10000
				} else if (e.id == CCPerformance::kPerfRamUsed) {
					out.has_ram_used = 1;
					out.ram_used_kib = e.value;
				} else if (e.id == CCPerformance::kPerfRamTotal) {
					out.has_ram_total = 1;
					out.ram_total_kib = e.value;
				}
			}
			ticket->report([&] { cb(code, code == NEMGMT_OK ? &out : nullptr, user); });
		});
	if (!created) return NEMGMT_ERR_BUSY;
	// Keep accept() a statement of its own, after create(): see ApiDevice.cpp.
	return state->accept() ? NEMGMT_OK : NEMGMT_ERR_INTERNAL;
} catch (const std::bad_alloc&) {
	return NEMGMT_ERR_NO_MEMORY;
} catch (...) {
	return NEMGMT_ERR_INTERNAL;
}

extern "C" int NEMGMT_API_updateFirmware(nemgmt_peer_t peer, const char* image_path,
		const char* version, nemgmt_fw_cb cb, void* user) try {
	CallGate gate;
	if (gate.error() != NEMGMT_OK) return gate.error();
	if (cb == nullptr) return NEMGMT_ERR_ARG;
	CCPeer::PeerPtr to = findPeer(peer);
	if (!to) return NEMGMT_ERR_BAD_PEER;
	uint32_t target = 0;
	if (image_path == nullptr || image_path[0] == '\0' || version == nullptr
			|| !CCMessage::parseFwVersion(version, target) || target == 0)
		return NEMGMT_ERR_ARG;
	const ApiState& s = apiState();
	if (s.blockingThreads == 0) return NEMGMT_ERR_NO_BLOCKING_POOL;
	char text[NEMGMT_VERSION_TEXT_MAX] = {};
	formatVersion(text, target);
	VersionText targetText{};
	memcpy(targetText.data(), text, targetText.size());

	auto state = std::make_shared<CallState>();
	auto ticket = std::make_shared<Ticket>(state, [cb, user, targetText](int r) {
		const nemgmt_fw_report_t report = emptyReport(targetText);
		cb(r, &report, user);
	});
	const bool created = CCCommand::FwUpdateCommand::create(std::move(to), image_path, target, s.fwOptions,
		[ticket = std::move(ticket), cb, user](const CCCommand::FwReport& r) {
			const int code = toResult(r.outcome, apiState().stopping.load());
			nemgmt_fw_report_t out{};
			out.struct_size = sizeof(out);
			out.step = static_cast<int>(r.step);
			formatVersion(out.target_version, r.targetVersion);
			if (r.serverVersion != 0) formatVersion(out.server_version, r.serverVersion);
			out.has_code = r.hasResult ? 1 : 0;
			out.last_code = r.hasResult ? static_cast<int>(r.result) : 0;
			ticket->report([&] { cb(code, &out, user); });
		});
	if (!created) return NEMGMT_ERR_BUSY;
	// Keep accept() a statement of its own, after create(): see ApiDevice.cpp.
	return state->accept() ? NEMGMT_OK : NEMGMT_ERR_INTERNAL;
} catch (const std::bad_alloc&) {
	return NEMGMT_ERR_NO_MEMORY;
} catch (...) {
	return NEMGMT_ERR_INTERNAL;
}
