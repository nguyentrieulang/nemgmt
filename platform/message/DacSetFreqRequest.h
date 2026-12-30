#ifndef DAC_SET_FREQ_REQUEST_H_CCPLATFORM
#define DAC_SET_FREQ_REQUEST_H_CCPLATFORM
#include <stdint.h>
#include "DeviceRequest.h"

namespace CCMessage {
	class DacSetFreqRequest : public DeviceRequest {             // 0x110E, Length 4; isValid always true
		public:
			DacSetFreqRequest() : DeviceRequest(MSG_DAC_SET_FREQ_ID, 4) {}
			uint32_t freqMHz() const { return mFreqMHz; }
			void setFreqMHz(uint32_t f) { mFreqMHz = f; }
		protected:
			void readValue(const uint8_t* v) override;
			void writeValue(uint8_t* v) const override;
		private:
			uint32_t mFreqMHz = 0;
	};
}
#endif
