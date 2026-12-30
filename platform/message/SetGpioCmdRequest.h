#ifndef SET_GPIO_CMD_REQUEST_H_CCPLATFORM
#define SET_GPIO_CMD_REQUEST_H_CCPLATFORM
#include <stdint.h>
#include "DeviceRequest.h"

namespace CCMessage {
	class SetGpioCmdRequest : public DeviceRequest {             // 0x110A, Length 5; isValid always true
		public:
			SetGpioCmdRequest() : DeviceRequest(MSG_SET_GPIO_CMD_ID, 5) {}
			uint8_t  regIndex() const { return mRegIndex; }
			uint32_t value()    const { return mValue; }
			void set(uint8_t regIndex, uint32_t value) { mRegIndex = regIndex; mValue = value; }
		protected:
			void readValue(const uint8_t* v) override;
			void writeValue(uint8_t* v) const override;
		private:
			uint8_t mRegIndex = 0;
			uint32_t mValue = 0;
	};
}
#endif
