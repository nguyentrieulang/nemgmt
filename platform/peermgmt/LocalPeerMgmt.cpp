#include "LocalPeerMgmt.h"

#include <memory>

#include "../lock/ILock.h"
#include "../log/ILog.h"

using CCLock::LockFactory;
using CCLock::LockGuard;

namespace CCPeer {
	namespace {
		struct LocalState {
			std::unique_ptr<CCLock::ILock> lock{LockFactory::createLock(STD_MUTEX_LOCK)};   // leaf
			LocalPeerInfo info;                                                             // (lock)
		};

		LocalState& localState() {
			static LocalState* state = new LocalState;   // never destroyed: any thread may read it
			return *state;
		}
	}

	bool LocalPeerMgmt::load(LocalPeerInfo info) {
		if (info.peerId == 0) return false;
		LocalState& s = localState();
		LockGuard guard(*s.lock);
		if (s.info.peerId != 0) return false;
		s.info = info;
		return true;
	}

	void LocalPeerMgmt::setFwVersion(uint32_t version) {
		LocalState& s = localState();
		{
			LockGuard guard(*s.lock);
			if (s.info.peerId != 0) {
				s.info.fwVersion = version;
				return;
			}
		}
		LogPrint(WARN_LOG, "PeerMgmt: firmware version ignored, local peer is not loaded");
	}

	uint32_t LocalPeerMgmt::peerId() {
		return info().peerId;
	}

	LocalPeerInfo LocalPeerMgmt::info() {
		LocalState& s = localState();
		LockGuard guard(*s.lock);
		return s.info;
	}

	void LocalPeerMgmt::reset() {
		LocalState& s = localState();
		LockGuard guard(*s.lock);
		s.info = LocalPeerInfo();
	}
}
