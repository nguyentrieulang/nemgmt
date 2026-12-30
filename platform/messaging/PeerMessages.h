#ifndef PEER_MESSAGES_H_NEMGMT
#define PEER_MESSAGES_H_NEMGMT

namespace CCMessaging {
	// Factories of heartbeat, getdeviceinfo and their replies. After MessageRouter::Init. Idempotent.
	void registerPeerMessages();
	// registerPeerMessages(), the getdeviceinfo responder, then the heartbeat handler last.
	// false: something was not registered.
	bool registerPeerResponders();
}
#endif
