#include "SetGpioRequest.h"

namespace CCMessage {
	void SetGpioRequest::readValue(const uint8_t* v) {
		mIndex = v[0];
		mTiming = readGpioTiming(v + 1);
	}
	void SetGpioRequest::writeValue(uint8_t* v) const {
		v[0] = mIndex;
		writeGpioTiming(v + 1, mTiming);
	}
}
