#include "ReadMax2871Reply.h"

namespace CCMessage {
	bool ReadMax2871Reply::readData(const uint8_t* d, uint16_t avail) {
		if (avail != 9) return false;
		mReg6 = getU32(d);
		mReadStatus = d[4];
		mDie = d[5];
		mAdc = d[6];
		mAdcv = d[7];
		mVco = d[8];
		return true;
	}
	void ReadMax2871Reply::writeData(uint8_t* d) const {
		putU32(d, mReg6);
		d[4] = mReadStatus;
		d[5] = mDie;
		d[6] = mAdc;
		d[7] = mAdcv;
		d[8] = mVco;
	}
}
