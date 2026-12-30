#ifndef DEVICE_MSG_FACTORY_H_CCPLATFORM
#define DEVICE_MSG_FACTORY_H_CCPLATFORM
#include <stdint.h>
#include <memory>
#include "IMessage.h"

namespace CCMessage {
	// All 30 registered device MsgIDs (15 requests, 15 replies). Reserved tags are absent.
	extern const uint16_t kDeviceMsgIds[30];
	// New message object for id, or nullptr if id is reserved/unknown. Pure, thread-safe.
	std::unique_ptr<IMessage> makeDeviceMessage(uint16_t id);
}
#endif
