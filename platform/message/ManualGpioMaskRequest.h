#ifndef MANUAL_GPIO_MASK_REQUEST_H_CCPLATFORM
#define MANUAL_GPIO_MASK_REQUEST_H_CCPLATFORM
#include <stdint.h>
#include "DeviceRequest.h"

namespace CCMessage {
	class ManualGpioMaskRequest : public DeviceRequest {         // 0x1107, Length 12
		public:
			ManualGpioMaskRequest() : DeviceRequest(MSG_MANUAL_GPIO_MASK_ID, 12) {}
			uint32_t mask18() const { return mMask18; }
			uint32_t mask1C() const { return mMask1C; }
			uint32_t mask20() const { return mMask20; }
			void set(uint32_t m18, uint32_t m1C, uint32_t m20) { mMask18 = m18; mMask1C = m1C; mMask20 = m20; }
		protected:
			void readValue(const uint8_t* v) override;
			void writeValue(uint8_t* v) const override;
		private:
			uint32_t mMask18 = 0, mMask1C = 0, mMask20 = 0;
	};
}
#endif
