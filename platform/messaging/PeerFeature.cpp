#include "PeerFeature.h"

#include <exception>

#include "PeerMessages.h"
#include "../command/HeartbeatCommand.h"
#include "../log/ILog.h"
#include "../peermgmt/LocalPeerMgmt.h"
#include "../peermgmt/PeerMgmt.h"
#include "../worker/SecureRandom.h"

using CCPeer::PeerMgmt;
using CCPeer::LocalPeerMgmt;

namespace CCMessaging {
	namespace {
		// The module was turned on by loadPeerMgmt() and not unloaded yet. Main thread only.
		bool gPeerLoaded = false;

		uint32_t randomPeerId() {
			for (int i = 0; i < 8; ++i) {
				const uint32_t id = CCWorker::secureRandom32();
				if (id != 0) return id;
			}
			return 0;
		}
	}

	LoadResult loadPeerMgmt(PeerConfig cfg) {
		if (gPeerLoaded) {
			LogPrint(ERROR_LOG, "PeerMgmt: already loaded");
			return LoadResult::kFailed;
		}
		// A period that is not longer than the reply wait would pile up requests.
		if (cfg.module.periodMs <= CCCommand::kHeartbeatReplyTimeoutMs) {
			LogPrint(ERROR_LOG, "PeerMgmt: heartbeat period %u ms must be longer than %u ms",
				static_cast<unsigned>(cfg.module.periodMs),
				static_cast<unsigned>(CCCommand::kHeartbeatReplyTimeoutMs));
			return LoadResult::kFailed;
		}
		if (LocalPeerMgmt::peerId() != 0) {   // enabled by someone else: leave it alone
			LogPrint(ERROR_LOG, "PeerMgmt: the local peer is already set");
			return LoadResult::kFailed;
		}
		bool initialisedHere = false;
		try {
			const uint32_t id = cfg.peerId != 0 ? cfg.peerId : randomPeerId();
			// Init() refuses, and changes nothing, if the module already runs.
			if (id != 0 && PeerMgmt::Init(cfg.module)) {
				initialisedHere = true;
				// The handler goes last: the router cannot remove it.
				if (LocalPeerMgmt::load({id, cfg.fwVersion}) && registerPeerResponders()) {
					gPeerLoaded = true;
					LogPrint(INFO_LOG, "PeerMgmt: on, peer_id %u, period %u ms, at most %zu peers",
						static_cast<unsigned>(id), static_cast<unsigned>(cfg.module.periodMs), cfg.module.maxPeers);
					return LoadResult::kOn;
				}
			}
			LogPrint(ERROR_LOG, "PeerMgmt: load failed");
		} catch (const std::exception& e) {
			LogPrint(ERROR_LOG, "PeerMgmt: load failed: %s", e.what());
		} catch (...) {
			LogPrint(ERROR_LOG, "PeerMgmt: load failed");
		}
		if (initialisedHere) PeerMgmt::Reset();   // never turns off what this call did not turn on
		return LoadResult::kFailed;
	}

	void stopPeerMgmt() {
		if (gPeerLoaded) PeerMgmt::Stop();
	}

	void unloadPeerMgmt() {
		if (!gPeerLoaded) return;
		PeerMgmt::Reset();
		gPeerLoaded = false;
	}
}
