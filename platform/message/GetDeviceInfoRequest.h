#ifndef GET_DEVICE_INFO_REQUEST_H_CCPLATFORM
#define GET_DEVICE_INFO_REQUEST_H_CCPLATFORM
#include "IMessage.h"
#include "PeerMsgIds.h"

namespace CCMessage {
	// getdeviceinfo request: a header with no VALUE. The base encode() writes it.
	class GetDeviceInfoRequest : public IIPBaseMessage {
		public:
			GetDeviceInfoRequest();                              // MsgID 0x1401
			int decode(uint8_t buf[], uint16_t len) override;    // 14 or -1
	};
}
#endif
