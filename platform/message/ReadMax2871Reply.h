#ifndef READ_MAX2871_REPLY_H_CCPLATFORM
#define READ_MAX2871_REPLY_H_CCPLATFORM
#include <stdint.h>
#include "DeviceReply.h"

namespace CCMessage {
	class ReadMax2871Reply : public DeviceReply {                // 0x210D, data 9 (reg6 4 + five bytes); Length 10
		public:
			ReadMax2871Reply() : DeviceReply(MSG_READ_MAX2871_REPLY_ID, 9) {}
			uint32_t reg6()       const { return mReg6; }
			uint8_t  readStatus() const { return mReadStatus; }
			uint8_t  die()        const { return mDie; }
			uint8_t  adc()        const { return mAdc; }
			uint8_t  adcv()       const { return mAdcv; }
			uint8_t  vco()        const { return mVco; }
			void set(uint32_t reg6, uint8_t readStatus, uint8_t die, uint8_t adc, uint8_t adcv, uint8_t vco) {
				mReg6 = reg6; mReadStatus = readStatus; mDie = die; mAdc = adc; mAdcv = adcv; mVco = vco;
			}
		protected:
			bool readData(const uint8_t* d, uint16_t avail) override;
			void writeData(uint8_t* d) const override;
			void clearData() override { mReg6 = 0; mReadStatus = mDie = mAdc = mAdcv = mVco = 0; }
		private:
			uint32_t mReg6 = 0;
			uint8_t mReadStatus = 0, mDie = 0, mAdc = 0, mAdcv = 0, mVco = 0;
	};
}
#endif
