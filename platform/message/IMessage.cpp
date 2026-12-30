#include "IMessage.h"
#include <string.h>


namespace CCMessage {

	IIPBaseMessage::IIPBaseMessage() {
		setMsgType(MSG_IPBASE_BASE_TYPE) ;
	}
	int IIPBaseMessage::decode (uint8_t buf[], uint16_t len ){
		// Copy the raw header only. Getters convert byte order once.
		if (len < kMsgHeaderSize) return -1;
		memcpy(&mMsgHdr, buf, kMsgHeaderSize);
		return kMsgHeaderSize;
	}

	int IIPBaseMessage::encode (uint8_t buf[], uint16_t len) const {
		if (len < kMsgHeaderSize) return -1;
		memcpy(buf, &mMsgHdr, kMsgHeaderSize);
		return kMsgHeaderSize;
	}
	
}
