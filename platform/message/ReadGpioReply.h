#ifndef READ_GPIO_REPLY_H_CCPLATFORM
#define READ_GPIO_REPLY_H_CCPLATFORM
#include <stdint.h>
#include <stddef.h>
#include <vector>
#include "GpioTiming.h"
#include "DeviceReply.h"

namespace CCMessage {
	struct GpioEntry { uint8_t index = 0; GpioTiming timing; };   // 7 bytes on the wire

	class ReadGpioReply : public DeviceReply {                   // 0x2103
		public:
			static constexpr size_t kMaxEntries = 100;
			static constexpr uint8_t kMaxIndex = 99;
			ReadGpioReply() : DeviceReply(MSG_READ_GPIO_REPLY_ID, kVariableData) {}
			const std::vector<GpioEntry>& entries() const { return mEntries; }
			// false (nothing added) if full (100), index > 99, index already present
			// or !timing.isValid().
			bool addEntry(uint8_t index, const GpioTiming& timing);
		protected:
			bool     readData(const uint8_t* d, uint16_t avail) override;   // C9 rules
			uint16_t dataSize() const override { return static_cast<uint16_t>(1 + 7 * mEntries.size()); }
			void     writeData(uint8_t* d) const override;                   // COUNT then entries in insertion order
			void     clearData() override { mEntries.clear(); }
		private:
			std::vector<GpioEntry> mEntries;
	};
}
#endif
