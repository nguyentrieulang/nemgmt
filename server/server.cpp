#include <signal.h>
#include <stdio.h>
#include <stdint.h>
#include <unistd.h>
#include <atomic>
#include <memory>
#include <string>
#include <utility>
#include "../include/app_log_config.h"
#include "nemgmt.h"
#include "command/SampleResponderCommand.h"
#include "firmwaremgmt/FirmwareMgmt.h"
#include "log/ILog.h"
#include "message/FwVersion.h"
#include "message/sample_msg.h"
#include "messaging/DeviceMessages.h"
#include "messaging/FirmwareFeature.h"
#include "messaging/FirmwareIni.h"
#include "messaging/MessageRouter.h"
#include "messaging/NetworkIni.h"
#include "messaging/PeerFeature.h"
#include "messaging/PeerIni.h"
#include "messaging/PerformanceFeature.h"
#include "messaging/PerformanceIni.h"

namespace {
	std::atomic<bool> gStop{false};

	void onStopSignal(int) {
		gStop.store(true);
	}

	// The lines for a feature that is not on. Every failure only leaves the feature off: the server
	// keeps serving the other commands.
	void reportOff(const char* feature, CCMessaging::LoadResult result) {
		if (result == CCMessaging::LoadResult::kFailed) {
			LogPrint(ERROR_LOG, "%s disabled", feature);
			printf("[server] %s: DISABLED\n", feature);
		} else if (result == CCMessaging::LoadResult::kOff) {
			printf("[server] %s: off (enabled = false)\n", feature);
		}
	}

	// Loads the firmware update and says why when it stays off. Off unless [fwupdate] names a dir,
	// and off beyond loopback (outside) unless [fwupdate] allow_network = true.
	void startFirmware(const char* iniPath, bool outside) {
		CCMessaging::FirmwareConfig cfg;
		// A bad section must not load the module with the defaults.
		if (iniPath != nullptr && !CCMessaging::readFirmwareIni(iniPath, cfg)) {
			reportOff("firmware update", CCMessaging::LoadResult::kFailed);
			return;
		}
		const bool enabled = cfg.enabled;            // cfg is moved into the load
		// The source address filter is not authentication, so installing firmware from the network
		// needs its own consent.
		if (outside && enabled && !cfg.allowNetwork && (cfg.store || !cfg.file.dir.empty())) {
			printf("[server] firmware update: off (listening on a network address; "
				"set allow_network = true in [fwupdate])\n");
			return;
		}
		const CCMessaging::LoadResult result = CCMessaging::loadFirmware(std::move(cfg));
		if (result == CCMessaging::LoadResult::kOn)
			printf("[server] firmware update: ON, version %s\n",
				CCMessage::formatFwVersion(CCFirmware::FirmwareMgmt::runningVersion()).c_str());
		else if (result == CCMessaging::LoadResult::kOff)
			printf("[server] firmware update: off (%s)\n", enabled ? "no dir in [fwupdate]" : "enabled = false");
		else
			reportOff("firmware update", result);
	}

	// The shutdown order, also used when the port cannot be opened.
	void stopAll() {
		CCMessaging::MessageRouter::Stop();          // 1. no new events from the network
		CCMessaging::stopPerformance();              //    join the collector
		CCMessaging::stopFirmware();                 //    refuse new work, cut a CRC check short
		CCMessaging::stopPeerMgmt();                 //    join the checker
		CCWorker::WorkerManagement::Shutdown();      // 2. monitor, pool, workers (onShutdown, destroy)
		CCMessaging::MessageRouter::Close();         // 3. close the endpoints, join their receive threads
		CCMessaging::unloadPerformance();            // 4. drop the module state
		CCMessaging::unloadFirmware();
		CCMessaging::unloadPeerMgmt();
		CCLog::LogClose();                           // 5. every platform thread has been joined
	}
}

// Usage: server [worker.ini]   (the same file may hold [log] [performance] [peer] [fwupdate] and
// [network] sections)
int main(int argc, char** argv) {
	printf("START %s >>>>>>>>>>>>\n", __FUNCTION__);
	// Before any platform thread exists. Without a [log] section the log stays on stdout.
	CCLog::LogConfig logCfg;
	bool logPresent = false;
	if (argc > 1 && CCApp::loadLogConfig(argv[1], logCfg, logPresent) && logPresent)
		CCLog::LogInit(logCfg);   // on failure it has printed the reason
	CCWorker::WorkerConfig cfg;
	cfg.numberWorker = 6;
	if (argc > 1 && !CCWorker::loadWorkerConfig(argv[1], cfg))
		printf("cannot load worker config %s, using defaults\n", argv[1]);
	const char* const ini = argc > 1 ? argv[1] : nullptr;
	CCMessaging::PerformanceConfig perf;
	const bool perfConfigOk = ini == nullptr
		|| CCMessaging::readPerformanceIni(ini, perf.enabled, perf.module.intervalMs);
	CCMessaging::PeerConfig peer;
	const bool peerConfigOk = ini == nullptr || CCMessaging::readPeerIni(ini, peer);
	// Unlike the features above, a bad [network] section stops the server: with the defaults it
	// would listen somewhere else than asked, or without the client list.
	CCMessaging::NetworkConfig net;
	net.localPort = 3388;
	if (ini != nullptr && !CCMessaging::readNetworkIni(ini, net)) {
		printf("[server] cannot use [network] of %s, exiting\n", ini);
		CCLog::LogClose();
		return 1;
	}
	if (ini != nullptr && !net.present) printf("[server] no [network] section, using 127.0.0.1\n");
	uint32_t local = 0;
	const bool outside = !CCMessaging::parseIpv4(net.localIp.c_str(), local)
		|| !CCMessaging::isLoopbackV4(local);    // 0.0.0.0 counts as outside
	if (outside && net.allowedClients.empty()) {
		printf("[server] refusing to start: listening on %s needs allowed_clients in [network]\n",
			net.localIp.c_str());
		CCLog::LogClose();
		return 1;
	}
	// On loopback without a list every local source is accepted, as before.
	CCMessaging::SourceFilter filter;
	if (!net.allowedClients.empty()) {
		filter.mode = CCMessaging::SourceFilterMode::kAllowList;
		for (const std::string& ip : net.allowedClients) filter.allowed.push_back({ip, 0});
	}
	signal(SIGINT, onStopSignal);
	signal(SIGTERM, onStopSignal);
	signal(SIGXFSZ, SIG_IGN);      // a file size limit must fail the firmware write, not kill the server
	CCWorker::WorkerManagement::Init(cfg);
	CCMessaging::MessageRouter::Init();
	const CCMessaging::LoadResult peerResult = peerConfigOk ? CCMessaging::loadPeerMgmt(peer)
		: CCMessaging::LoadResult::kFailed;       // answers heartbeats from clients
	if (peerResult == CCMessaging::LoadResult::kOn) printf("[server] peer management: ON\n");
	reportOff("peer management", peerResult);
	startFirmware(ini, outside);                  // after PeerMgmt, before the port is open
	CCMessaging::MessageRouter::registerMessage(MSG_SAMPLE_ID, [] {
		return std::make_unique<CCMessage::SampleMsg>();
	});
	CCMessaging::MessageRouter::registerCommand<CCCommand::SampleResponderCommand>(MSG_SAMPLE_ID);
	CCMessaging::registerDeviceMessages();        // device command messages (0x11xx / 0x21xx)
	CCMessaging::registerDeviceResponders();      // print the hardware bytes, reply STATUS (nothing is sent to hardware)
	const uint32_t perfIntervalS = perf.module.intervalMs / 1000;
	const CCMessaging::LoadResult perfResult = perfConfigOk ? CCMessaging::loadPerformance(std::move(perf))
		: CCMessaging::LoadResult::kFailed;
	if (perfResult == CCMessaging::LoadResult::kOn)
		printf("[server] performance monitoring: ON, every %u s\n", static_cast<unsigned>(perfIntervalS));
	reportOff("performance monitoring", perfResult);
	if (CCMessaging::MessageRouter::openUdp(net.localIp.c_str(), net.localPort, filter) == 0) {
		LogPrint(ERROR_LOG, "cannot open UDP %s:%u (port busy?), exiting", net.localIp.c_str(),
			static_cast<unsigned>(net.localPort));
		stopAll();
		return 1;
	}
	printf("[server] listening on UDP %s:%u\n", net.localIp.c_str(), static_cast<unsigned>(net.localPort));
	fflush(stdout);
	while (!gStop.load()) sleep(1);
	printf("stopping ...\n");
	stopAll();
	return 0;
}
