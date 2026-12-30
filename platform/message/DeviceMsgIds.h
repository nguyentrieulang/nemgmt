#ifndef DEVICE_MSG_IDS_H_CCPLATFORM
#define DEVICE_MSG_IDS_H_CCPLATFORM
#include <stdint.h>
#include "IMessage.h"

// The MSG_<NAME>_ID macros of the device commands are in IMessage.h.
namespace CCMessage {
	// Device command messages: request = 0x1100 + UART tag, reply = 0x2100 + UART tag (QD-032).
	constexpr uint16_t kDevRequestBase = MSG_BASE_REQ_MSK | MSG_DEV_GROUP;     // 0x1100
	constexpr uint16_t kDevReplyBase   = MSG_BASE_REPLY_MSK | MSG_DEV_GROUP;   // 0x2100
	constexpr uint16_t devRequestId(uint8_t tag) { return static_cast<uint16_t>(kDevRequestBase + tag); }
	constexpr uint16_t devReplyId  (uint8_t tag) { return static_cast<uint16_t>(kDevReplyBase + tag); }

	// Tags 0x08 (REPORT) and 0x10 (xADC_READ) are reserved: no macro, no class, no registration.
}
#endif
