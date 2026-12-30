#ifndef FW_UPDATE_MESSAGES_H_CCPLATFORM
#define FW_UPDATE_MESSAGES_H_CCPLATFORM
#include <stdint.h>
#include <functional>
#include "../message/FwMsgIds.h"

namespace CCMessaging {
	// Factories of the eleven firmware messages. Both sides need it; safe to call more than once.
	// The server load function calls it, then registers its five commands.
	void registerFwMessages();

	// Runs on a receive thread: short, never blocks.
	using FwNotifyHandler = std::function<void(CCMessage::FwResult, uint32_t version)>;
	// Client side: registerFwMessages() and a handler for FwUpdateApplyNotify. An empty onNotify
	// drops the notify. The sender is not checked. Call after MessageRouter::Init(), before opening
	// an endpoint.
	void registerFwUpdateClient(FwNotifyHandler onNotify);
}
#endif
