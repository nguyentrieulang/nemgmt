#include "GpioTiming.h"

namespace CCMessage {
	GpioTiming readGpioTiming(const uint8_t* p) {
		GpioTiming t;
		t.pOn  = p[0];
		t.tOn  = getU16(p + 1);
		t.pOff = p[3];
		t.tOff = getU16(p + 4);
		return t;
	}

	void writeGpioTiming(uint8_t* p, const GpioTiming& t) {
		p[0] = t.pOn;
		putU16(p + 1, t.tOn);
		p[3] = t.pOff;
		putU16(p + 4, t.tOff);
	}
}
