#ifndef DEVICE_MESSAGES_H_CCPLATFORM
#define DEVICE_MESSAGES_H_CCPLATFORM

namespace CCMessaging {
	// Registers a factory for each of the 30 device MsgIDs (MessageRouter::registerMessage).
	// Both requests and replies, so one process can play either side (host or simulator).
	// Call after MessageRouter::Init() (Reset() drops registrations), before openUdp/openFifo.
	// Idempotent.
	void registerDeviceMessages();
	// Server side only: one registerCommand<T> per request id, T = the <Command>ResponderCommand of that command (15 lines).
	// Call after registerDeviceMessages(). Never call it in a client process.
	void registerDeviceResponders();
}
#endif
