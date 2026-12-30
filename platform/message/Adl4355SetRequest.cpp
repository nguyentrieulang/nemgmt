#include "Adl4355SetRequest.h"

namespace CCMessage {
	void Adl4355SetRequest::readValue(const uint8_t* v) {
		mChannel = v[0];
		mGainDb = static_cast<int8_t>(v[1]);
		mFastAttack = v[2];
	}
	void Adl4355SetRequest::writeValue(uint8_t* v) const {
		v[0] = mChannel;
		v[1] = static_cast<uint8_t>(mGainDb);
		v[2] = mFastAttack;
	}
}
