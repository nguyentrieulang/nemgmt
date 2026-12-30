#include "ApiState.h"

namespace CCApi {
	ApiState::ApiState()
		: lock(CCLock::LockFactory::createLock(STD_MUTEX_LOCK)),
		  cond(CCLock::LockFactory::createCondition()) {}

	ApiState& apiState() {
		static ApiState* const s = new ApiState;
		return *s;
	}

	CallGate::CallGate() {
		ApiState& s = apiState();
		CCLock::LockGuard g(*s.lock);
		if (s.phase == ApiState::kRunning) ++s.calls;
		else mError = s.phase == ApiState::kStopping ? NEMGMT_ERR_STOPPING : NEMGMT_ERR_NOT_INIT;
	}

	CallGate::~CallGate() {
		if (mError != NEMGMT_OK) return;
		ApiState& s = apiState();
		CCLock::LockGuard g(*s.lock);
		if (--s.calls == 0) s.cond->notifyAll();
	}

	CCPeer::PeerPtr findPeer(nemgmt_peer_t peer) {
		ApiState& s = apiState();
		CCLock::LockGuard g(*s.lock);
		auto it = s.peers.find(peer);
		if (it == s.peers.end() || it->second.state == PeerEntry::kOpening) return nullptr;
		return it->second.peer;
	}
}
