#include <stdio.h>
#include <exception>
#include <new>
#include <string>
#include <unordered_map>

#include "ApiCall.h"
#include "ApiResult.h"
#include "ApiState.h"
#include "../ini/LogIni.h"
#include "../log/ILog.h"
#include "../messaging/DeviceMessages.h"
#include "../messaging/FwClientIni.h"
#include "../messaging/FwUpdateMessages.h"
#include "../messaging/MessageRouter.h"
#include "../messaging/NetworkIni.h"
#include "../messaging/PeerFeature.h"
#include "../messaging/PeerIni.h"
#include "../messaging/PerfMessages.h"
#include "../peermgmt/LocalPeerMgmt.h"
#include "../worker/WorkerConfig.h"
#include "../worker/worker.h"

namespace CCApi {
	namespace {
		using CCMessaging::MessageRouter;

		// Numeric IPv4 text in the form inet_ntop writes.
		std::string ipText(uint32_t hostOrder) {
			char buf[NEMGMT_IP_TEXT_MAX];
			snprintf(buf, sizeof(buf), "%u.%u.%u.%u", static_cast<unsigned>(hostOrder >> 24),
				static_cast<unsigned>((hostOrder >> 16) & 0xFF), static_cast<unsigned>((hostOrder >> 8) & 0xFF),
				static_cast<unsigned>(hostOrder & 0xFF));
			return buf;
		}

		struct Teardown {
			bool failed = false;     // a step threw
			bool stopped = false;    // no platform thread is left
		};

		template <class F>
		bool runStep(const char* name, Teardown& result, F&& step) noexcept {
			try {
				step();
				return true;
			} catch (const std::exception& e) {
				LogPrint(ERROR_LOG, "api: %s failed: %s", name, e.what());
			} catch (...) {
				LogPrint(ERROR_LOG, "api: %s failed", name);
			}
			result.failed = true;
			return false;
		}

		// Shared by deinit and a failed init. Every step is safe when there is nothing to do.
		Teardown teardown() noexcept {
			ApiState& s = apiState();
			Teardown r;
			runStep("router stop", r, [] { MessageRouter::Stop(); });
			runStep("peer stop", r, [] { CCMessaging::stopPeerMgmt(); });
			const bool workers = runStep("worker shutdown", r, [] { CCWorker::WorkerManagement::Shutdown(); });
			// Joins the receive thread: a running notify finishes first.
			const bool router = runStep("router close", r, [] { MessageRouter::Close(); });
			r.stopped = workers && router;
			runStep("peer unload", r, [] { CCMessaging::unloadPeerMgmt(); });
			runStep("router reset", r, [] { MessageRouter::Reset(); });
			runStep("peer table", r, [&s] {
				std::unordered_map<nemgmt_peer_t, PeerEntry> old;   // destroyed outside the lock
				CCLock::LockGuard g(*s.lock);
				old.swap(s.peers);
			});
			s.channel = 0;
			// A log may only be closed once every thread that writes to it is gone.
			if (r.stopped && s.ownLog) {
				CCLog::LogClose();
				s.ownLog = false;
			}
			return r;
		}

		// Puts the phase back to kUninit on every way out of init, until release().
		class InitPhase {
			public:
				InitPhase() = default;
				InitPhase(const InitPhase&) = delete;
				InitPhase& operator=(const InitPhase&) = delete;
				~InitPhase() {
					if (mReleased) return;
					ApiState& s = apiState();
					CCLock::LockGuard g(*s.lock);
					s.stopping = false;
					s.phase = ApiState::kUninit;
				}
				void release() { mReleased = true; }
			private:
				bool mReleased = false;
		};

		// false: the ini file cannot be read or [log] holds a bad value.
		bool openLog(const char* iniPath) {
			CCLog::LogConfig quiet;                 // without a [log] section: errors only, on stdout
			quiet.level = ERROR_LOG;
			CCLog::LogConfig log = quiet;
			bool present = false;
			if (iniPath != nullptr) {
				CCLog::LogConfig fromIni;
				if (!CCIni::loadLogConfig(iniPath, fromIni, present)) return false;
				if (present) log = fromIni;
			}
			// false also when the application opened a log itself: then it stays its own.
			apiState().ownLog = CCLog::LogInit(log) || (present && CCLog::LogInit(quiet));
			return true;
		}

		// Steps 4 to 8 of init. Anything but NEMGMT_OK leaves the cleaning up to the caller.
		int start(const nemgmt_config_t& cfg) {
			ApiState& s = apiState();
			const char* const ini = cfg.ini_path;
			if (!openLog(ini)) return NEMGMT_ERR_CONFIG;

			CCWorker::WorkerConfig workers;
			workers.numberWorker = 2;
			CCMessaging::NetworkConfig net;
			net.localPort = 3400;
			CCMessaging::PeerConfig peer;
			CCCommand::FwUpdateOptions fw;
			if (ini != nullptr && (!CCWorker::loadWorkerConfig(ini, workers)
					|| !CCMessaging::readNetworkIni(ini, net) || !CCMessaging::readPeerIni(ini, peer)
					|| !CCMessaging::readFwClientIni(ini, fw)))
				return NEMGMT_ERR_CONFIG;
			s.blockingThreads = workers.blockingThreads;
			s.heartbeatMs = peer.module.periodMs;
			s.fwOptions = fw;

			// Argument before ini before default.
			uint32_t local = 0;
			uint32_t server = 0;
			if (!CCMessaging::parseIpv4(cfg.local_ip != nullptr ? cfg.local_ip : net.localIp.c_str(), local)
					|| !CCMessaging::parseIpv4(cfg.server_ip != nullptr ? cfg.server_ip : net.serverIp.c_str(), server)
					|| !CCMessaging::isUnicastV4(server))
				return NEMGMT_ERR_CONFIG;
			s.localIp = ipText(local);
			s.serverIp = ipText(server);
			s.localPort = cfg.local_port != 0 ? cfg.local_port : net.localPort;
			s.serverPort = cfg.server_port != 0 ? cfg.server_port : net.serverPort;
			if (local == 0) LogPrint(WARN_LOG, "api: local address 0.0.0.0 listens on every interface");

			CCWorker::WorkerManagement::Init(workers);
			MessageRouter::Init();
			if (CCMessaging::loadPeerMgmt(peer) != CCMessaging::LoadResult::kOn) return NEMGMT_ERR_CONFIG;
			CCMessaging::registerDeviceMessages();
			CCMessaging::registerPerfMessages();
			CCMessaging::FwNotifyHandler notify;
			if (cfg.fw_notify != nullptr) {
				const nemgmt_fw_notify_cb cb = cfg.fw_notify;
				void* const user = cfg.fw_notify_user;
				notify = [cb, user](CCMessage::FwResult status, uint32_t version) {
					char text[NEMGMT_VERSION_TEXT_MAX];
					formatVersion(text, version);
					runCallback([&] { cb(static_cast<int>(status), text, user); });
				};
			}
			CCMessaging::registerFwUpdateClient(std::move(notify));

			// An empty allow list drops everything until a peer is opened.
			CCMessaging::SourceFilter filter;
			filter.mode = CCMessaging::SourceFilterMode::kAllowList;
			s.channel = MessageRouter::openUdp(s.localIp.c_str(), s.localPort, filter);
			return s.channel != 0 ? NEMGMT_OK : NEMGMT_ERR_BIND;
		}

		bool validArguments(const nemgmt_config_t* cfg) {
			// 1.0 is the only size released so far.
			if (cfg == nullptr || cfg->struct_size != sizeof(*cfg)) return false;
			if (cfg->ini_path != nullptr && cfg->ini_path[0] == '\0') return false;
			uint32_t a = 0;
			// 0.0.0.0 is allowed to listen on, not to send to.
			if (cfg->local_ip != nullptr && (!CCMessaging::parseIpv4(cfg->local_ip, a) || (a >> 24) >= 224))
				return false;
			if (cfg->server_ip != nullptr && (!CCMessaging::parseIpv4(cfg->server_ip, a) || !CCMessaging::isUnicastV4(a)))
				return false;
			return true;
		}
	}
}

extern "C" int NEMGMT_API_init(const nemgmt_config_t* cfg) try {
	using namespace CCApi;
	if (inCallback()) return NEMGMT_ERR_WRONG_THREAD;
	if (!validArguments(cfg)) return NEMGMT_ERR_ARG;
	ApiState& s = apiState();
	{
		CCLock::LockGuard g(*s.lock);
		if (s.phase == ApiState::kStopping) return NEMGMT_ERR_STOPPING;
		if (s.phase != ApiState::kUninit) return NEMGMT_ERR_ALREADY_INIT;
		s.phase = ApiState::kIniting;
	}
	InitPhase phase;
	// The process already uses the platform directly: leave it as it is.
	if (!CCWorker::WorkerManagement::getStats().empty() || CCPeer::LocalPeerMgmt::peerId() != 0)
		return NEMGMT_ERR_NOT_ALLOWED;

	int error = NEMGMT_OK;
	try {
		error = start(*cfg);
	} catch (const std::bad_alloc&) {
		error = NEMGMT_ERR_NO_MEMORY;
	} catch (...) {
		error = NEMGMT_ERR_INTERNAL;
	}
	if (error != NEMGMT_OK) {
		s.stopping = true;                   // commands started from a notify report "cancelled"
		if (!teardown().stopped) {
			phase.release();
			CCLock::LockGuard g(*s.lock);
			s.phase = ApiState::kStopping;   // platform threads may still run
			return NEMGMT_ERR_INTERNAL;
		}
		return error;
	}
	CCLock::LockGuard g(*s.lock);
	s.phase = ApiState::kRunning;
	phase.release();
	return NEMGMT_OK;
} catch (const std::bad_alloc&) {
	return NEMGMT_ERR_NO_MEMORY;
} catch (...) {
	return NEMGMT_ERR_INTERNAL;
}

extern "C" int NEMGMT_API_deinit(void) try {
	using namespace CCApi;
	if (inCallback()) return NEMGMT_ERR_WRONG_THREAD;
	ApiState& s = apiState();
	{
		CCLock::LockGuard g(*s.lock);
		if (s.phase == ApiState::kStopping) return NEMGMT_ERR_STOPPING;
		if (s.phase != ApiState::kRunning) return NEMGMT_ERR_NOT_INIT;
		s.phase = ApiState::kStopping;
		s.stopping = true;
		while (s.calls > 0) s.cond->wait(*s.lock);
	}
	const Teardown r = teardown();
	if (!r.stopped) return NEMGMT_ERR_INTERNAL;   // stays kStopping: callbacks may still run
	CCLock::LockGuard g(*s.lock);
	s.stopping = false;
	s.phase = ApiState::kUninit;
	return r.failed ? NEMGMT_ERR_INTERNAL : NEMGMT_OK;
} catch (...) {
	return NEMGMT_ERR_INTERNAL;
}

extern "C" const char* NEMGMT_API_getVersion(void) {
	return NEMGMT_VERSION;
}

extern "C" int NEMGMT_API_getLocalAddress(nemgmt_address_t* out) try {
	using namespace CCApi;
	CallGate gate;
	if (gate.error() != NEMGMT_OK) return gate.error();
	if (out == nullptr || out->struct_size != sizeof(*out)) return NEMGMT_ERR_ARG;
	const ApiState& s = apiState();
	snprintf(out->ip, sizeof(out->ip), "%s", s.localIp.c_str());
	out->port = s.localPort;
	return NEMGMT_OK;
} catch (...) {
	return NEMGMT_ERR_INTERNAL;
}
