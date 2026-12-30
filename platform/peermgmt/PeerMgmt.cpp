#include "PeerMgmt.h"

#include "LocalPeerMgmt.h"

namespace CCPeer {
	bool PeerMgmt::Init(const PeerMgmtConfig& cfg) {
		return RemotePeerMgmt::start(cfg);
	}

	void PeerMgmt::Stop() {
		RemotePeerMgmt::stop();
	}

	void PeerMgmt::Reset() {
		RemotePeerMgmt::reset();
		LocalPeerMgmt::reset();
	}
}
