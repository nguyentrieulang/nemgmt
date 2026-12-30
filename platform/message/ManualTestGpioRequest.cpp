#include "ManualTestGpioRequest.h"

namespace CCMessage {
	void ManualTestGpioRequest::readValue(const uint8_t* v) { mFlag = v[0]; }
	void ManualTestGpioRequest::writeValue(uint8_t* v) const { v[0] = mFlag; }
}
