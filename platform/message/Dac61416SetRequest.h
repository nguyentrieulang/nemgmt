#ifndef DAC61416_SET_REQUEST_H_CCPLATFORM
#define DAC61416_SET_REQUEST_H_CCPLATFORM
#include <stdint.h>
#include "DeviceRequest.h"

namespace CCMessage {
	class Dac61416SetRequest : public DeviceRequest {            // 0x110F, Length 5
		public:
			Dac61416SetRequest() : DeviceRequest(MSG_DAC61416_SET_ID, 5) {}
			uint8_t  device()  const { return mDevice; }
			uint8_t  channel() const { return mChannel; }
			uint8_t  range()   const { return mRange; }
			uint16_t code()    const { return mCode; }
			void set(uint8_t device, uint8_t channel, uint8_t range, uint16_t code) {
				mDevice = device; mChannel = channel; mRange = range; mCode = code;
			}
			bool isValid() const override { return mDevice <= 1 && mChannel <= 15 && mRange <= 7 && mCode <= 4095; }
		protected:
			void readValue(const uint8_t* v) override;
			void writeValue(uint8_t* v) const override;
		private:
			uint8_t mDevice = 0, mChannel = 0, mRange = 0;
			uint16_t mCode = 0;
	};
}
#endif
