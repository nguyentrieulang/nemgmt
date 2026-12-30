#ifndef DEVICE_STATUS_REPLY_H_NEMGMT
#define DEVICE_STATUS_REPLY_H_NEMGMT
#include <stdint.h>
#include "DeviceReply.h"

namespace CCMessage {
	class DeviceStatusReply : public DeviceReply {               // Length 1
		public:
			explicit DeviceStatusReply(uint16_t msgId) : DeviceReply(msgId, 0) {}
		protected:
			bool readData(const uint8_t*, uint16_t) override { return true; }
			void writeData(uint8_t*) const override {}
			void clearData() override {}
	};
}
#endif
