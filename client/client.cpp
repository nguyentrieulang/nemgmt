#include <signal.h>
#include <stdio.h>
#include <stdint.h>
#include <string.h>
#include <unistd.h>
#include <atomic>
#include <chrono>
#include <memory>
#include <string>
#include "../include/app_log_config.h"
#include "nemgmt.h"
#include "command/FwUpdateCommand.h"
#include "command/GetDeviceInfoCommand.h"
#include "command/HeartbeatCommand.h"
#include "command/PerfPollCommand.h"
#include "command/SamplePeriodicRequestCommand.h"
#include "message/FwVersion.h"
#include "message/sample_msg.h"
#include "log/ILog.h"
#include "command/SetGpioCommand.h"
#include "messaging/DeviceMessages.h"
#include "messaging/FwClientIni.h"
#include "messaging/FwUpdateMessages.h"
#include "messaging/MessageRouter.h"
#include "messaging/NetworkIni.h"
#include "messaging/PeerFeature.h"
#include "messaging/PeerIni.h"
#include "messaging/PerfMessages.h"
#include "messaging/PerformanceIni.h"
#include "performancemgmt/PerfCounterIds.h"
#include "peermgmt/RemotePeerMgmt.h"

namespace {
	std::atomic<bool> gStop{false};

	void onStopSignal(int) {
		gStop.store(true);
	}

	const char* resultName(CCCommand::DeviceResult r) {
		switch (r) {
			case CCCommand::DeviceResult::Ok:              return "ok";
			case CCCommand::DeviceResult::DeviceFail:      return "device fail";
			case CCCommand::DeviceResult::DeviceBadFormat: return "device bad format";
			case CCCommand::DeviceResult::Timeout:         return "timeout";
			case CCCommand::DeviceResult::SendFailed:      return "send failed";
			case CCCommand::DeviceResult::InvalidArgument: return "invalid argument";
			default:                                       return "bad reply";
		}
	}

	// The answer to getdeviceinfo. Only the parsed version is printed. Runs on a worker.
	void printServerVersion(CCCommand::DeviceInfoResult result, const CCCommand::DeviceInfo& info) {
		std::string text;
		switch (result) {
			case CCCommand::DeviceInfoResult::Ok:
				text = info.fwVersion != 0 ? CCMessage::formatFwVersion(info.fwVersion) : std::string("unknown");
				break;
			case CCCommand::DeviceInfoResult::Timeout:    text = "timeout"; break;
			case CCCommand::DeviceInfoResult::SendFailed: text = "send failed"; break;
			default:                                      text = "bad reply"; break;
		}
		printf("[client] server fwVersion %s\n", text.c_str());
		fflush(stdout);
	}

	// One line per poll; "n/a" for a counter the reply does not have. Runs on a worker.
	void printPerf(CCCommand::PerfPollResult result, const CCCommand::PerfPollSample& sample) {
		if (result != CCCommand::PerfPollResult::Ok) {
			LogPrint(WARN_LOG, "perf: %s", result == CCCommand::PerfPollResult::Timeout ? "timeout"
				: result == CCCommand::PerfPollResult::SendFailed ? "send failed" : "bad reply");
			return;
		}
		const CCMessage::PerfEntry* cpu = nullptr;
		const CCMessage::PerfEntry* used = nullptr;
		const CCMessage::PerfEntry* total = nullptr;
		for (const CCMessage::PerfEntry& e : sample.values) {
			if (e.id == CCPerformance::kPerfCpuUsage) cpu = &e;
			else if (e.id == CCPerformance::kPerfRamUsed) used = &e;
			else if (e.id == CCPerformance::kPerfRamTotal) total = &e;
		}
		char cpuText[32] = "n/a";
		if (cpu != nullptr)
			snprintf(cpuText, sizeof(cpuText), "%u.%02u %%", static_cast<unsigned>(cpu->value / 100),
				static_cast<unsigned>(cpu->value % 100));
		char ramText[64] = "n/a";
		if (used != nullptr && total != nullptr)
			snprintf(ramText, sizeof(ramText), "%llu/%llu MiB", static_cast<unsigned long long>(used->value / 1024),
				static_cast<unsigned long long>(total->value / 1024));
		LogPrint(INFO_LOG, "perf #%u (age %u s): cpu %s, ram %s", static_cast<unsigned>(sample.seq),
			static_cast<unsigned>(sample.ageMs / 1000), cpuText, ramText);
	}

	// The last FwUpdateApplyNotify not printed yet: bit 63 set, status in 32..39, version below.
	// Written on a receive thread, printed by main().
	using NotifySlot = std::shared_ptr<std::atomic<uint64_t>>;
	constexpr uint64_t kNotifyPresent = 1ull << 63;

	void registerNotify(const NotifySlot& slot) {
		CCMessaging::registerFwUpdateClient([slot](CCMessage::FwResult status, uint32_t version) {
			slot->store(kNotifyPresent | (static_cast<uint64_t>(static_cast<uint8_t>(status)) << 32) | version);
		});
	}

	// Display only: the outcome of an update never depends on the notify. true: one was printed.
	bool printNotify(const NotifySlot& slot) {
		const uint64_t word = slot->exchange(0);
		if (word == 0) return false;
		printf("[client] firmware notify: %s, version %s\n",
			CCMessage::fwResultName(static_cast<CCMessage::FwResult>(static_cast<uint8_t>(word >> 32))),
			CCMessage::formatFwVersion(static_cast<uint32_t>(word)).c_str());
		fflush(stdout);
		return true;
	}

	// The shutdown order, used by every way out of main() once the platform is up.
	void stopAll() {
		CCMessaging::MessageRouter::Stop();          // 1. no new events from the network
		CCMessaging::stopPeerMgmt();                 //    join the checker
		CCWorker::WorkerManagement::Shutdown();      // 2. monitor, pool, workers (onShutdown, destroy)
		CCMessaging::MessageRouter::Close();         // 3. close the endpoints, join their receive threads
		CCMessaging::unloadPeerMgmt();
		CCLog::LogClose();                           // 4. every platform thread has been joined
	}

	// Written once by the callback on a worker; report is read only after ready is true.
	struct FwResultSlot {
		CCCommand::FwReport report;
		std::atomic<bool> ready{false};
	};

	// Exit codes of --fw.
	constexpr int kExitFwFailed      = 2;      // 1 = cannot start, or the image cannot be used
	constexpr int kExitFwUnverified  = 3;
	constexpr int kExitFwInterrupted = 130;

	int exitCodeOf(CCCommand::FwOutcome outcome) {
		switch (outcome) {
			case CCCommand::FwOutcome::Success:    return 0;
			case CCCommand::FwOutcome::ImageError: return 1;
			case CCCommand::FwOutcome::Unverified: return kExitFwUnverified;
			default:                               return kExitFwFailed;
		}
	}

	void printReport(const CCCommand::FwReport& r) {
		const std::string server = r.serverVersion != 0 ? CCMessage::formatFwVersion(r.serverVersion) : "unknown";
		// The code is the last status received, not necessarily the reason of the outcome.
		printf("[client] firmware result: %s (target %s, server %s, step %s, last code %s)\n",
			CCCommand::fwOutcomeName(r.outcome), CCMessage::formatFwVersion(r.targetVersion).c_str(),
			server.c_str(), CCCommand::fwStepName(r.step),
			r.hasResult ? CCMessage::fwResultName(r.result) : "none");
		if (r.outcome == CCCommand::FwOutcome::VersionRefused)
			printf("[client] the server already runs this version or a newer one\n");
		fflush(stdout);
	}

	// --fw: one FwUpdateCommand, then wait for its result or a stop signal. Returns the exit code;
	// the caller stops the platform.
	int runFirmwareUpdate(const char* iniPath, const CCPeer::PeerPtr& to, const std::string& file,
			uint32_t version, const NotifySlot& notify, const std::shared_ptr<FwResultSlot>& slot) {
		CCCommand::FwUpdateOptions options;
		// A bad section must not start an update with the defaults.
		if (iniPath != nullptr && !CCMessaging::readFwClientIni(iniPath, options)) {
			LogPrint(ERROR_LOG, "bad [fwupdate] settings, exiting");
			return 1;
		}
		printf("[client] firmware image %s, target %s\n", file.c_str(),
			CCMessage::formatFwVersion(version).c_str());
		fflush(stdout);
		if (!CCCommand::FwUpdateCommand::create(to, file, version, options,
				[slot](const CCCommand::FwReport& report) {
					slot->report = report;
					slot->ready.store(true);
				})) {
			LogPrint(ERROR_LOG, "cannot start the firmware update command, exiting");
			return 1;
		}
		bool notified = false;
		while (!slot->ready.load() && !gStop.load()) {
			usleep(200 * 1000);
			notified = printNotify(notify) || notified;
		}
		// Read once, before the platform stops: a Cancelled caused by stopping still means interrupted.
		if (!slot->ready.load()) {
			printf("[client] firmware update interrupted\n");
			fflush(stdout);
			return kExitFwInterrupted;
		}
		printReport(slot->report);
		notified = printNotify(notify) || notified;
		// The command can conclude before the notify arrives: give it a moment.
		if (slot->report.outcome == CCCommand::FwOutcome::Success
				|| slot->report.outcome == CCCommand::FwOutcome::VersionMismatch) {
			for (int i = 0; i < 20 && !notified && !gStop.load(); ++i) {
				usleep(100 * 1000);
				notified = printNotify(notify);
			}
		}
		return exitCodeOf(slot->report.outcome);
	}

	// After an interrupt, once the platform is stopped: the report left by the cancelled command
	// says whether the apply may have reached the server.
	void warnIfMayApply(const FwResultSlot& slot) {
		if (!slot.ready.load()) return;
		const CCCommand::FwStep step = slot.report.step;
		if (step != CCCommand::FwStep::Apply && step != CCCommand::FwStep::Wait
				&& step != CCCommand::FwStep::Verify) return;
		printf("[client] the server may still apply the image; check its version\n");
		fflush(stdout);
	}

	// Polls the server counters unless [performance] turns it off. A failure only leaves it off.
	void startPerfPoll(const char* iniPath, const CCPeer::PeerPtr& to) {
		bool enabled = true;
		uint32_t intervalMs = 60000;                 // the client's default period
		if (iniPath != nullptr && !CCMessaging::readPerformanceIni(iniPath, enabled, intervalMs)) {
			LogPrint(ERROR_LOG, "performance monitoring disabled");
			return;
		}
		if (!enabled) {
			LogPrint(INFO_LOG, "perf: off (enabled = false)");
			return;
		}
		CCCommand::PerfPollConfig poll;
		poll.periodMs = intervalMs;
		if (!CCCommand::PerfPollCommand::create(to, poll, printPerf))
			LogPrint(ERROR_LOG, "cannot start the performance poll command");
	}

}

// Usage: client [worker.ini] [--fw <image file> <major.minor.patch>]
// The ini file may hold [log] [performance] [peer] [fwupdate] and [network] sections. With --fw the client
// only sends heartbeats and updates the server: exit 0 success, 1 bad arguments, cannot start or
// bad image, 2 failed, 3 cannot verify, 130 interrupted.
int main(int argc, char** argv) {
	printf("START %s >>>>>>>>>>>>\n", __FUNCTION__);
	int next = 1;
	const char* iniPath = argc > next && strcmp(argv[next], "--fw") != 0 ? argv[next++] : nullptr;
	// Checked before any thread exists. An unknown option (a mistyped --fw) is refused; without --fw
	// other further arguments are ignored, as before.
	bool fwMode = false;
	bool badOption = false;
	for (int i = 1; i < argc; ++i) {
		if (strcmp(argv[i], "--fw") == 0) {
			fwMode = true;
			++i;                                      // a file name, whatever it starts with
		} else if (argv[i][0] == '-') {
			badOption = true;
		}
	}
	uint32_t fwTarget = 0;
	if (badOption || (fwMode && (argc != next + 3 || strcmp(argv[next], "--fw") != 0
			|| !CCMessage::parseFwVersion(argv[next + 2], fwTarget)))) {
		printf("usage: client [config.ini] [--fw <file> <major.minor.patch>]\n");
		return 1;
	}
	const char* const fwFile = fwMode ? argv[next + 1] : nullptr;
	// Before any platform thread exists. Without a [log] section the log stays on stdout.
	CCLog::LogConfig logCfg;
	bool logPresent = false;
	if (iniPath != nullptr && CCApp::loadLogConfig(iniPath, logCfg, logPresent) && logPresent)
		CCLog::LogInit(logCfg);   // on failure it has printed the reason
	CCWorker::WorkerConfig cfg;
	cfg.numberWorker = 6;
	if (iniPath != nullptr && !CCWorker::loadWorkerConfig(iniPath, cfg))
		printf("cannot load worker config %s, using defaults\n", iniPath);
	CCMessaging::NetworkConfig net;
	net.localPort = 3399;
	if (iniPath != nullptr && !CCMessaging::readNetworkIni(iniPath, net)) {
		printf("[client] cannot use [network] of %s, exiting\n", iniPath);
		CCLog::LogClose();
		return 1;
	}
	if (iniPath != nullptr && !net.present) printf("[client] no [network] section, using 127.0.0.1\n");
	uint32_t local = 0;
	uint32_t remote = 0;
	// A socket bound to loopback cannot send to another machine.
	if (CCMessaging::parseIpv4(net.localIp.c_str(), local) && CCMessaging::isLoopbackV4(local)
			&& CCMessaging::parseIpv4(net.serverIp.c_str(), remote) && !CCMessaging::isLoopbackV4(remote)) {
		printf("[client] server %s is not on this machine: set local_ip in [network]\n", net.serverIp.c_str());
		CCLog::LogClose();
		return 1;
	}
	signal(SIGINT, onStopSignal);
	signal(SIGTERM, onStopSignal);
	CCWorker::WorkerManagement::Init(cfg);
	CCMessaging::MessageRouter::Init();
	if (fwMode && !CCWorker::WorkerManagement::hasBlockingPool()) {
		LogPrint(ERROR_LOG, "the firmware update needs a blocking pool (blocking_threads), exiting");
		stopAll();
		return 1;
	}
	CCMessaging::PeerConfig peerCfg;
	const bool peerConfigOk = iniPath == nullptr || CCMessaging::readPeerIni(iniPath, peerCfg);
	const uint32_t heartbeatMs = peerCfg.module.periodMs;
	const bool peerOn = peerConfigOk
		&& CCMessaging::loadPeerMgmt(peerCfg) == CCMessaging::LoadResult::kOn;
	if (!peerOn) LogPrint(ERROR_LOG, "peer management disabled");
	if (fwMode && !peerOn) {
		LogPrint(ERROR_LOG, "the firmware update cannot verify the version without it, exiting");
		stopAll();
		return 1;
	}
	CCMessaging::registerDeviceMessages();        // device replies must be known to decode
	CCMessaging::registerPerfMessages();
	const NotifySlot notify = std::make_shared<std::atomic<uint64_t>>(0);
	registerNotify(notify);                       // before the port is open
	// Only the configured server, address and port, is listened to.
	CCMessaging::SourceFilter filter;
	filter.mode = CCMessaging::SourceFilterMode::kAllowList;
	filter.allowed.push_back({net.serverIp, net.serverPort});
	uint32_t channel = CCMessaging::MessageRouter::openUdp(net.localIp.c_str(), net.localPort, filter);
	if (channel == 0) {
		LogPrint(ERROR_LOG, "cannot open UDP %s:%u (port busy?), exiting", net.localIp.c_str(),
			static_cast<unsigned>(net.localPort));
		stopAll();
		return 1;
	}
	const CCPeer::PeerPtr to = CCMessaging::MessageRouter::udpPeer(channel, net.serverIp.c_str(), net.serverPort);
	// A heartbeat failure does not stop the client.
	if (peerOn && !CCCommand::startHeartbeat(to, {heartbeatMs}).valid())
		LogPrint(ERROR_LOG, "cannot start the heartbeat command");
	if (fwMode) {
		const auto slot = std::make_shared<FwResultSlot>();
		const int code = runFirmwareUpdate(iniPath, to, fwFile, fwTarget, notify, slot);
		stopAll();
		if (code == kExitFwInterrupted) warnIfMayApply(*slot);
		return code;
	}
	startPerfPoll(iniPath, to);
	// SET_GPIO is sent at start-up and then every 5 s; the server prints the hardware bytes (01 05 80 01 00 02 0D 0A).
	// Sent immediately at start-up (no wait for the heartbeat): it reports Timeout if the server is not running yet.
	auto sendSetGpio = [&to] {
		const uint8_t index = 5;
		CCMessage::GpioTiming timing;
		timing.pOn = 1; timing.tOn = 1; timing.pOff = 0; timing.tOff = 2;
		printf("[client] send SET_GPIO index=%u pOn=%u tOn=0x%04X pOff=%u tOff=0x%04X\n",
			static_cast<unsigned>(index), static_cast<unsigned>(timing.pOn), static_cast<unsigned>(timing.tOn),
			static_cast<unsigned>(timing.pOff), static_cast<unsigned>(timing.tOff));
		fflush(stdout);
		bool ok = CCCommand::SetGpioCommand::create(to, index, timing,
			[](CCCommand::DeviceResult r) {
				printf("[client] SET_GPIO result: %s\n", resultName(r));
				fflush(stdout);
			});
		if (!ok) LogPrint(ERROR_LOG, "cannot start the SET_GPIO command");
	};
	sendSetGpio();
	auto nextGpio = std::chrono::steady_clock::now() + std::chrono::seconds(5);
	printf("[client] UDP %s:%u -> server %s:%u\n", net.localIp.c_str(), static_cast<unsigned>(net.localPort),
		net.serverIp.c_str(), static_cast<unsigned>(net.serverPort));
	fflush(stdout);
	bool online = false;
	if (peerOn) {
		printf("[client] server is offline\n");
		fflush(stdout);
	}
	while (!gStop.load()) {
		sleep(1);
		printNotify(notify);
		if (std::chrono::steady_clock::now() >= nextGpio) {
			nextGpio += std::chrono::seconds(5);
			sendSetGpio();   // periodic, same 5 s cadence as the sample request
		}
		if (peerOn && to) {
			const bool now = CCPeer::RemotePeerMgmt::findByAddress(*to).has_value();
			if (now != online) {
				printf("[client] server is %s\n", now ? "online" : "offline");
				fflush(stdout);
				online = now;
				// Asked only when the server goes from offline to online. A server that restarts
				// within 3 heartbeat periods, or changes version without losing the link, is not
				// asked again.
				if (now && !CCCommand::GetDeviceInfoCommand::create(to, printServerVersion))
					LogPrint(ERROR_LOG, "cannot start the getdeviceinfo command");
			}
		}
	}
	printf("stopping ...\n");
	stopAll();
	return 0;
}
