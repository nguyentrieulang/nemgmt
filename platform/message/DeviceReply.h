#ifndef DEVICE_REPLY_H_CCPLATFORM
#define DEVICE_REPLY_H_CCPLATFORM
#include <stdint.h>
#include "IMessage.h"
#include "DeviceMsgIds.h"
#include "DeviceMsgCodec.h"

namespace CCMessage {
	// Base of every device reply: VALUE = STATUS(1) [data], data only when STATUS == 0 (C8).
	class DeviceReply : public IIPBaseMessage {
		public:
			enum Status : uint8_t { kOk = 0, kFail = 1, kBadFormat = 2 };
			static constexpr uint16_t kVariableData = 0xFFFF;

			uint8_t status() const { return mStatus; }
			void    setStatus(uint8_t s) { mStatus = s; }
			bool    ok() const { return mStatus == kOk; }
			static bool isKnownStatus(uint8_t s) { return s <= kBadFormat; }

			// Returns 14 + Length on success; -1 on: len < 15, MsgID mismatch, len != 14 + Length,
			// STATUS > 2, STATUS == 0 with a data size different from the class,
			// STATUS != 0 with Length != 1. Calls clearData() before reading, so a reused
			// object never keeps entries of an earlier decode (and STATUS != 0 leaves data empty).
			int decode(uint8_t buf[], uint16_t len) final;
			// STATUS only if status() != kOk; else STATUS + data. Returns total bytes, or -1 if len too small.
			int encode(uint8_t buf[], uint16_t len) const final;
		protected:
			// dataLen: bytes after STATUS when OK, or kVariableData (class checks in readData/dataSize).
			DeviceReply(uint16_t msgId, uint16_t dataLen);
			// avail == dataLen for fixed classes; for variable ones, the bytes available.
			// Return false if the data are invalid; the class consumes exactly avail bytes.
			virtual bool     readData(const uint8_t* d, uint16_t avail) = 0;
			virtual uint16_t dataSize() const { return mDataLen; }   // variable classes override
			virtual void     writeData(uint8_t* d) const = 0;
			virtual void     clearData() = 0;
		private:
			const uint16_t mExpectedId;
			const uint16_t mDataLen;
			uint8_t mStatus = kOk;
	};
}
#endif
