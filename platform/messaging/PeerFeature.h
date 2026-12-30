#ifndef PEER_FEATURE_H_CCPLATFORM
#define PEER_FEATURE_H_CCPLATFORM
#include <stdint.h>
#include "FeatureLoad.h"
#include "../peermgmt/RemotePeerMgmt.h"

namespace CCMessaging {
	struct PeerConfig {
		uint32_t peerId = 0;                   // 0: random
		uint32_t fwVersion = 0;                // 0: unknown
		CCPeer::PeerMgmtConfig module;
	};

	// Main thread only. After WorkerManagement::Init and MessageRouter::Init, before opening an
	// endpoint. Never throws. kOn or kFailed (reason logged; this call left nothing running).
	// A second load is kFailed and leaves the first one running.
	LoadResult loadPeerMgmt(PeerConfig cfg);
	void stopPeerMgmt();      // after MessageRouter::Stop(), before WorkerManagement::Shutdown()
	void unloadPeerMgmt();    // after MessageRouter::Close()
}
#endif
