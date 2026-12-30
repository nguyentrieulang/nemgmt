#include "SetGpioCmdRequest.h"

namespace CCMessage {
	void SetGpioCmdRequest::readValue(const uint8_t* v) {
		mRegIndex = v[0];
		mValue = getU32(v + 1);
	}
	void SetGpioCmdRequest::writeValue(uint8_t* v) const {
		v[0] = mRegIndex;
		putU32(v + 1, mValue);
	}
}
