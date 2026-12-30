#include "sample_msg.h"
#include "../log/ILog.h"


namespace CCMessage {
	SampleMsg::SampleMsg () {;
		setMsgID(MSG_SAMPLE_ID) ;
		LogPrint(DEBUG_LOG,"%s"," Create SampleMsg") ;
	}
	SampleMsg::~SampleMsg() {
		LogPrint(DEBUG_LOG,"%s", "Deconstruct SampleMsg") ;
	}
	int SampleMsg::decode  (uint8_t buf[], uint16_t len ){
		int ret = IIPBaseMessage::decode(buf, len); 	
		if ( ret > 0){
			LogPrint(DEBUG_LOG,"%s", "Decode SampleMsg") ;
		}
		return ret ;
	}
	int SampleMsg::encode (uint8_t buf[], uint16_t len) const { 
		int ret = IIPBaseMessage::encode(buf, len); 
		if ( ret > 0){
			LogPrint(DEBUG_LOG,"%s", "Encode SampleMsg") ;
		}
		return ret ;
	}	

}

