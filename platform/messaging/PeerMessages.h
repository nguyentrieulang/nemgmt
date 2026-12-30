#ifndef PEER_MESSAGES_H_CCPLATFORM
#define PEER_MESSAGES_H_CCPLATFORM

namespace CCMessaging {
	// Factories of heartbeat, getdeviceinfo and their replies. After MessageRouter::Init. Idempotent.
	void registerPeerMessages();
	// registerPeerMessages(), the getdeviceinfo responder, then the heartbeat handler last.
	// false: something was not registered.
	bool registerPeerResponders();
}
#endif
