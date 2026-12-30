#ifndef MANUAL_TEST_GPIO_REQUEST_H_CCPLATFORM
#define MANUAL_TEST_GPIO_REQUEST_H_CCPLATFORM
#include <stdint.h>
#include "DeviceRequest.h"

namespace CCMessage {
	class ManualTestGpioRequest : public DeviceRequest {         // 0x1106, Length 1
		public:
			ManualTestGpioRequest() : DeviceRequest(MSG_MANUAL_TEST_GPIO_ID, 1) {}
			uint8_t flag() const { return mFlag; }
			void    setFlag(uint8_t f) { mFlag = f; }
			bool    isValid() const override { return mFlag <= 1; }
		protected:
			void readValue(const uint8_t* v) override;
			void writeValue(uint8_t* v) const override;
		private:
			uint8_t mFlag = 0;
	};
}
#endif
