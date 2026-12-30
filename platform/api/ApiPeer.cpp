#include <stdio.h>
#include <new>
#include <string>
#include <utility>

#include "ApiState.h"
#include "../command/HeartbeatCommand.h"
#include "../messaging/MessageRouter.h"
#include "../messaging/NetworkIni.h"
#include "../peermgmt/RemotePeerMgmt.h"

namespace CCApi {
	namespace {
		using CCMessaging::MessageRouter;

		// The place a new peer takes in the table. Given back unless commit() was called.
		class PeerSlot {
			public:
				explicit PeerSlot(nemgmt_peer_t id) : mId(id) {}
				PeerSlot(const PeerSlot&) = delete;
				PeerSlot& operator=(const PeerSlot&) = delete;
				~PeerSlot() {
					if (mCommitted) return;
					ApiState& s = apiState();
					if (mSource != nullptr) MessageRouter::removeAllowedSource(s.channel, mSource, mPort);
					CCLock::LockGuard g(*s.lock);
					s.peers.erase(mId);
				}
				void sourceAdded(const char* ip, uint16_t port) { mSource = ip; mPort = port; }
				void commit() { mCommitted = true; }
			private:
				const nemgmt_peer_t mId;
				const char* mSource = nullptr;
				uint16_t mPort = 0;
				bool mCommitted = false;
		};

		// Back to kOpen after a close that could not stop the heartbeat.
		void reopen(nemgmt_peer_t peer) {
			ApiState& s = apiState();
			CCLock::LockGuard g(*s.lock);
			auto it = s.peers.find(peer);    // only the closer removes a kClosing entry
			it->second.state = PeerEntry::kOpen;
		}
	}
}

extern "C" int NEMGMT_API_openPeer(const char* ip, uint16_t port, nemgmt_peer_t* out) try {
	using namespace CCApi;
	CallGate gate;                           // first: destroyed last, after every PeerPtr
	if (gate.error() != NEMGMT_OK) return gate.error();
	if (out == nullptr) return NEMGMT_ERR_ARG;
	*out = 0;
	if ((ip == nullptr) != (port == 0)) return NEMGMT_ERR_ARG;
	ApiState& s = apiState();
	uint32_t address = 0;
	if (!CCMessaging::parseIpv4(ip != nullptr ? ip : s.serverIp.c_str(), address)
			|| !CCMessaging::isUnicastV4(address))
		return NEMGMT_ERR_ARG;
	uint32_t local = 0;
	// A socket bound to loopback cannot send to another machine.
	if (CCMessaging::parseIpv4(s.localIp.c_str(), local) && CCMessaging::isLoopbackV4(local)
			&& !CCMessaging::isLoopbackV4(address))
		return NEMGMT_ERR_CONFIG;
	// Dotted text of a valid address: at most 15 characters.
	const std::string text = ip != nullptr ? std::string(ip) : s.serverIp;
	const uint16_t peerPort = ip != nullptr ? port : s.serverPort;

	nemgmt_peer_t id = 0;
	{
		CCLock::LockGuard g(*s.lock);
		if (s.peers.size() >= NEMGMT_MAX_PEERS) return NEMGMT_ERR_TOO_MANY_PEERS;
		PeerEntry entry;                     // the slot is reserved first
		entry.ip = text;
		entry.port = peerPort;
		id = s.nextPeer++;
		s.peers.emplace(id, std::move(entry));
	}
	PeerSlot slot(id);
	CCPeer::PeerPtr to = MessageRouter::udpPeer(s.channel, text.c_str(), peerPort);
	if (!to) return NEMGMT_ERR_INTERNAL;
	if (!MessageRouter::addAllowedSource(s.channel, text.c_str(), peerPort)) return NEMGMT_ERR_INTERNAL;
	slot.sourceAdded(text.c_str(), peerPort);
	// The last step that can fail: a heartbeat that runs is never taken back here.
	const CCCommand::CommandRef heartbeat = CCCommand::startHeartbeat(to, {s.heartbeatMs});
	if (!heartbeat.valid()) return NEMGMT_ERR_INTERNAL;
	{
		CCLock::LockGuard g(*s.lock);
		auto it = s.peers.find(id);          // nothing else removes a kOpening entry
		it->second.peer = std::move(to);
		it->second.heartbeat = heartbeat;
		it->second.state = PeerEntry::kOpen;
	}
	slot.commit();
	*out = id;
	return NEMGMT_OK;
} catch (const std::bad_alloc&) {
	return NEMGMT_ERR_NO_MEMORY;
} catch (...) {
	return NEMGMT_ERR_INTERNAL;
}

extern "C" int NEMGMT_API_closePeer(nemgmt_peer_t peer) try {
	using namespace CCApi;
	CallGate gate;
	if (gate.error() != NEMGMT_OK) return gate.error();
	ApiState& s = apiState();
	CCCommand::CommandRef heartbeat;
	{
		CCLock::LockGuard g(*s.lock);
		auto it = s.peers.find(peer);
		if (it == s.peers.end() || it->second.state != PeerEntry::kOpen) return NEMGMT_ERR_BAD_PEER;
		it->second.state = PeerEntry::kClosing;
		heartbeat = it->second.heartbeat;
	}
	bool stopped = false;
	try {
		stopped = CCCommand::stopHeartbeat(heartbeat);
	} catch (...) {                          // the peer stays open
		reopen(peer);
		throw;
	}
	if (!stopped) {
		reopen(peer);
		return NEMGMT_ERR_BUSY;
	}
	std::unordered_map<nemgmt_peer_t, PeerEntry>::node_type node;   // destroyed outside the lock
	{
		CCLock::LockGuard g(*s.lock);
		node = s.peers.extract(peer);
	}
	// Counted: another peer with the same address keeps receiving. A packet that is already past
	// the filter is still delivered to a command that waits for it.
	CCMessaging::MessageRouter::removeAllowedSource(s.channel, node.mapped().ip.c_str(), node.mapped().port);
	return NEMGMT_OK;
} catch (const std::bad_alloc&) {
	return NEMGMT_ERR_NO_MEMORY;
} catch (...) {
	return NEMGMT_ERR_INTERNAL;
}

extern "C" int NEMGMT_API_isOnline(nemgmt_peer_t peer, int* online) try {
	using namespace CCApi;
	CallGate gate;
	if (gate.error() != NEMGMT_OK) return gate.error();
	if (online == nullptr) return NEMGMT_ERR_ARG;
	const CCPeer::PeerPtr to = findPeer(peer);
	if (!to) return NEMGMT_ERR_BAD_PEER;
	*online = CCPeer::RemotePeerMgmt::findByAddress(*to).has_value() ? 1 : 0;
	return NEMGMT_OK;
} catch (const std::bad_alloc&) {
	return NEMGMT_ERR_NO_MEMORY;
} catch (...) {
	return NEMGMT_ERR_INTERNAL;
}

extern "C" int NEMGMT_API_getPeerAddress(nemgmt_peer_t peer, nemgmt_address_t* out) try {
	using namespace CCApi;
	CallGate gate;
	if (gate.error() != NEMGMT_OK) return gate.error();
	if (out == nullptr || out->struct_size != sizeof(*out)) return NEMGMT_ERR_ARG;
	ApiState& s = apiState();
	CCLock::LockGuard g(*s.lock);
	auto it = s.peers.find(peer);
	if (it == s.peers.end() || it->second.state == PeerEntry::kOpening) return NEMGMT_ERR_BAD_PEER;
	snprintf(out->ip, sizeof(out->ip), "%s", it->second.ip.c_str());
	out->port = it->second.port;
	return NEMGMT_OK;
} catch (...) {
	return NEMGMT_ERR_INTERNAL;
}
