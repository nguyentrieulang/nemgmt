#ifndef READ_RDAC_REPLY_H_CCPLATFORM
#define READ_RDAC_REPLY_H_CCPLATFORM
#include <stdint.h>
#include "DeviceReply.h"

namespace CCMessage {
	class ReadRdacReply : public DeviceReply {                   // 0x210C, data 2
		public:
			ReadRdacReply() : DeviceReply(MSG_READ_RDAC_REPLY_ID, 2) {}
			uint16_t rdac() const { return mRdac; }
			void set(uint16_t rdac) { mRdac = rdac; }
			void setRdac(uint16_t rdac) { mRdac = rdac; }
		protected:
			bool readData(const uint8_t* d, uint16_t avail) override;
			void writeData(uint8_t* d) const override;
			void clearData() override { mRdac = 0; }
		private:
			uint16_t mRdac = 0;
	};
}
#endif
