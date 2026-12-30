#ifndef SET_GPIO_REQUEST_H_CCPLATFORM
#define SET_GPIO_REQUEST_H_CCPLATFORM
#include <stdint.h>
#include "DeviceRequest.h"
#include "GpioTiming.h"

namespace CCMessage {
	class SetGpioRequest : public DeviceRequest {                // 0x1101, Length 7
		public:
			static constexpr uint8_t kMaxIndex = 99;
			SetGpioRequest() : DeviceRequest(MSG_SET_GPIO_ID, 1 + kGpioTimingWireSize) {}
			uint8_t           index()  const { return mIndex; }
			const GpioTiming& timing() const { return mTiming; }
			void set(uint8_t index, const GpioTiming& t) { mIndex = index; mTiming = t; }
			bool isValid() const override { return mIndex <= kMaxIndex && mTiming.isValid(); }
		protected:
			void readValue(const uint8_t* v) override;      // index = v[0]; timing = readGpioTiming(v + 1)
			void writeValue(uint8_t* v) const override;
		private:
			uint8_t mIndex = 0;
			GpioTiming mTiming;
	};
}
#endif
