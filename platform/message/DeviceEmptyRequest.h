#ifndef DEVICE_EMPTY_REQUEST_H_CCPLATFORM
#define DEVICE_EMPTY_REQUEST_H_CCPLATFORM
#include <stdint.h>
#include "DeviceRequest.h"

namespace CCMessage {
	class DeviceEmptyRequest : public DeviceRequest {            // Length 0
		public:
			explicit DeviceEmptyRequest(uint16_t msgId) : DeviceRequest(msgId, 0) {}
		protected:
			void readValue(const uint8_t*) override {}
			void writeValue(uint8_t*) const override {}
	};
}
#endif
