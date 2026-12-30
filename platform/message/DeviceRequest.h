#ifndef DEVICE_REQUEST_H_CCPLATFORM
#define DEVICE_REQUEST_H_CCPLATFORM
#include <stdint.h>
#include "IMessage.h"
#include "DeviceMsgIds.h"
#include "DeviceMsgCodec.h"

namespace CCMessage {
	// Base of every device request with a fixed VALUE size (0 allowed).
	// decode/encode are final; subclasses implement readValue/writeValue.
	class DeviceRequest : public IIPBaseMessage {
		public:
			uint16_t valueLength() const { return mValueLen; }
			// Domain check of the fields (e.g. index < 100). NOT called by decode (C10).
			virtual bool isValid() const { return true; }

			// Returns 14 + valueLength on success; -1 if len < 14, MsgID != expected,
			// Length != valueLength or len != 14 + Length. Does not log.
			int decode(uint8_t buf[], uint16_t len) final;
			// Writes header then VALUE; returns 14 + valueLength, or -1 if len is too small.
			// Does not set Length or SEQ (the router does).
			int encode(uint8_t buf[], uint16_t len) const final;
		protected:
			DeviceRequest(uint16_t msgId, uint16_t valueLen);
			virtual void readValue(const uint8_t* v) = 0;          // v points at exactly valueLen bytes
			virtual void writeValue(uint8_t* v) const = 0;         // v has room for valueLen bytes
		private:
			const uint16_t mExpectedId;
			const uint16_t mValueLen;
	};
}
#endif
