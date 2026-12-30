#include <signal.h>
#include <stdio.h>
#include <stdint.h>
#include <unistd.h>
#include <atomic>
#include "../include/app_log_config.h"
#include "ccplatform.h"
#include "command/HeartbeatCommand.h"
#include "command/SampleRequestCommand.h"
#include "message/sample_msg.h"
#include "log/ILog.h"
#include "messaging/PeerFeature.h"
#include "messaging/PeerIni.h"
#include "peermgmt/RemotePeerMgmt.h"

namespace {
	std::atomic<bool> gStop{false};

	void onStopSignal(int) {
		gStop.store(true);
	}
}

// Usage: client [worker.ini]   (the same file may hold [log] and [peer] sections)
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
	signal(SIGINT, onStopSignal);
	signal(SIGTERM, onStopSignal);
	CCWorker::WorkerManagement::Init(cfg);
	CCMessaging::MessageRouter::Init();
	CCMessaging::PeerConfig peerCfg;
	const bool peerConfigOk = argc <= 1 || CCMessaging::readPeerIni(argv[1], peerCfg);
	const uint32_t heartbeatMs = peerCfg.module.periodMs;
	const bool peerOn = peerConfigOk
		&& CCMessaging::loadPeerMgmt(peerCfg) == CCMessaging::LoadResult::kOn;
	if (!peerOn) LogPrint(ERROR_LOG, "peer management disabled");
	CCMessaging::MessageRouter::registerMessage(MSG_SAMPLE_REPLY_ID, [] {
		return std::make_unique<CCMessage::SampleMsg>();
	});
	uint32_t channel = CCMessaging::MessageRouter::openUdp("127.0.0.1", 3399);
	if (channel == 0) {
		LogPrint(ERROR_LOG, "cannot open UDP 127.0.0.1:3399 (port busy?), exiting");
		CCMessaging::MessageRouter::Stop();
		CCMessaging::stopPeerMgmt();
		CCWorker::WorkerManagement::Shutdown();
		CCMessaging::MessageRouter::Close();
		CCMessaging::unloadPeerMgmt();
		CCLog::LogClose();
		return 1;
	}
	const CCPeer::PeerPtr to = CCMessaging::MessageRouter::udpPeer(channel, "127.0.0.1", 3388);
	if (peerOn && !CCCommand::startHeartbeat(to, {heartbeatMs}).valid())
		LogPrint(ERROR_LOG, "cannot start the heartbeat command");
	CCCommand::SampleRequestCommand::create(to);
	bool online = false;
	if (peerOn) printf("[client] server is offline\n");
	while (!gStop.load()) {
		sleep(1);
		if (peerOn && to) {
			const bool now = CCPeer::RemotePeerMgmt::findByAddress(*to).has_value();
			if (now != online) {
				printf("[client] server is %s\n", now ? "online" : "offline");
				online = now;
			}
		}
		printf("CMD is running ..............................\n");
	}
	printf("stopping ...\n");
	CCMessaging::MessageRouter::Stop();          // 1. no new events from the network
	CCMessaging::stopPeerMgmt();                 //    join the checker
	CCWorker::WorkerManagement::Shutdown();      // 2. monitor, pool, workers (onShutdown, destroy)
	CCMessaging::MessageRouter::Close();         // 3. close the endpoints, join their receive threads
	CCMessaging::unloadPeerMgmt();
	CCLog::LogClose();                           // 4. every platform thread has been joined
	return 0;
}
