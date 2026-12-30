#include "ReadRdacReply.h"

namespace CCMessage {
	bool ReadRdacReply::readData(const uint8_t* d, uint16_t avail) {
		if (avail != 2) return false;
		mRdac = getU16(d);
		return true;
	}
	void ReadRdacReply::writeData(uint8_t* d) const { putU16(d, mRdac); }
}
