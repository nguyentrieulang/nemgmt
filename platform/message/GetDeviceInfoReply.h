#ifndef GET_DEVICE_INFO_REPLY_H_CCPLATFORM
#define GET_DEVICE_INFO_REPLY_H_CCPLATFORM
#include <string>
#include "IMessage.h"
#include "PeerMsgIds.h"

namespace CCMessage {
	// getdeviceinfo reply: the VALUE is one JSON object, {"fwVersion":"1.2.3"} or {}.
	class GetDeviceInfoReply : public IIPBaseMessage {
		public:
			static constexpr uint16_t kMaxSize = 2048;           // header + VALUE
			GetDeviceInfoReply();                                // MsgID 0x2401
			void setFwVersion(uint32_t version);                 // builds body()
			// parseBody(), 0 when the version is not known or the body is bad. Parses JSON:
			// call it on a worker, never on a receive thread.
			uint32_t fwVersion() const;
			const std::string& body() const;                     // the raw VALUE: untrusted bytes from the network, do not log as is
			// Parses body(); call it on a worker, never on a receive thread.
			// false: not a JSON object. true with fwVersion 0: the version is not known.
			bool parseBody(uint32_t& fwVersion) const;
			int decode(uint8_t buf[], uint16_t len) override;    // length checks, copies the VALUE
			int encode(uint8_t buf[], uint16_t len) const override;   // -1: len too small
		private:
			std::string mBody = "{}";
	};
}
#endif
