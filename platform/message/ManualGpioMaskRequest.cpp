#include "ManualGpioMaskRequest.h"

namespace CCMessage {
	void ManualGpioMaskRequest::readValue(const uint8_t* v) {
		mMask18 = getU32(v);
		mMask1C = getU32(v + 4);
		mMask20 = getU32(v + 8);
	}
	void ManualGpioMaskRequest::writeValue(uint8_t* v) const {
		putU32(v, mMask18);
		putU32(v + 4, mMask1C);
		putU32(v + 8, mMask20);
	}
}
