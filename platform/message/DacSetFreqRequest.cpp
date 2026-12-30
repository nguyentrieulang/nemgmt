#include "DacSetFreqRequest.h"

namespace CCMessage {
	void DacSetFreqRequest::readValue(const uint8_t* v) { mFreqMHz = getU32(v); }
	void DacSetFreqRequest::writeValue(uint8_t* v) const { putU32(v, mFreqMHz); }
}
