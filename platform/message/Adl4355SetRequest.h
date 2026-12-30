#ifndef ADL4355_SET_REQUEST_H_CCPLATFORM
#define ADL4355_SET_REQUEST_H_CCPLATFORM
#include <stdint.h>
#include "DeviceRequest.h"

namespace CCMessage {
	class Adl4355SetRequest : public DeviceRequest {             // 0x1111, Length 3
		public:
			Adl4355SetRequest() : DeviceRequest(MSG_ADL4355_SET_ID, 3) {}
			uint8_t channel()    const { return mChannel; }
			int8_t  gainDb()     const { return mGainDb; }
			uint8_t fastAttack() const { return mFastAttack; }
			void set(uint8_t channel, int8_t gainDb, uint8_t fastAttack) {
				mChannel = channel; mGainDb = gainDb; mFastAttack = fastAttack;
			}
			// The device clamps gainDb to -9..+26; this is for simulators only.
			static int8_t clampGainDb(int8_t g) { return g < -9 ? -9 : (g > 26 ? 26 : g); }
			bool isValid() const override { return mChannel <= 1 && mFastAttack <= 3; }
		protected:
			void readValue(const uint8_t* v) override;
			void writeValue(uint8_t* v) const override;
		private:
			uint8_t mChannel = 0;
			int8_t  mGainDb = 0;
			uint8_t mFastAttack = 0;
	};
}
#endif
