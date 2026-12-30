#ifndef READ_FLASH_ID_REPLY_H_CCPLATFORM
#define READ_FLASH_ID_REPLY_H_CCPLATFORM
#include <stdint.h>
#include "DeviceReply.h"

namespace CCMessage {
	class ReadFlashIdReply : public DeviceReply {                // 0x210B, data 6
		public:
			ReadFlashIdReply() : DeviceReply(MSG_READ_FLASH_REPLY_ID, 6) {}
			uint16_t mfgId()       const { return mMfgId; }
			uint16_t memType()     const { return mMemType; }
			uint16_t memCapacity() const { return mMemCapacity; }
			void set(uint16_t mfgId, uint16_t memType, uint16_t memCapacity) {
				mMfgId = mfgId; mMemType = memType; mMemCapacity = memCapacity;
			}
		protected:
			bool readData(const uint8_t* d, uint16_t avail) override;
			void writeData(uint8_t* d) const override;
			void clearData() override { mMfgId = mMemType = mMemCapacity = 0; }
		private:
			uint16_t mMfgId = 0, mMemType = 0, mMemCapacity = 0;
	};
}
#endif
