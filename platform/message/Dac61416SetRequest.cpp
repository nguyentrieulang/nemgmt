#include "Dac61416SetRequest.h"

namespace CCMessage {
	void Dac61416SetRequest::readValue(const uint8_t* v) {
		mDevice = v[0];
		mChannel = v[1];
		mRange = v[2];
		mCode = getU16(v + 3);
	}
	void Dac61416SetRequest::writeValue(uint8_t* v) const {
		v[0] = mDevice;
		v[1] = mChannel;
		v[2] = mRange;
		putU16(v + 3, mCode);
	}
}
