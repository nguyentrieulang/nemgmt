#include "ReadFlashIdReply.h"

namespace CCMessage {
	bool ReadFlashIdReply::readData(const uint8_t* d, uint16_t avail) {
		if (avail != 6) return false;
		mMfgId = getU16(d);
		mMemType = getU16(d + 2);
		mMemCapacity = getU16(d + 4);
		return true;
	}
	void ReadFlashIdReply::writeData(uint8_t* d) const {
		putU16(d, mMfgId);
		putU16(d + 2, mMemType);
		putU16(d + 4, mMemCapacity);
	}
}
