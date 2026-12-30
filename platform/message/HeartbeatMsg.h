#ifndef HEARTBEAT_MSG_H_CCPLATFORM
#define HEARTBEAT_MSG_H_CCPLATFORM
#include <stdint.h>
#include "IMessage.h"


namespace CCMessage {
	// Heartbeat request or reply: the header and the sender's peer_id (u32, big-endian), 18 bytes.
	class HeartbeatMsg : public IIPBaseMessage {
		public:
			// Sets the id and tid = 0.
			explicit HeartbeatMsg(uint16_t id = MSG_HEARTBEAT_ID, uint32_t peerId = 0);
			uint32_t peerId() const { return mPeerId; }
			// 18, or -1: len != 18, wrong id or Length, peer_id 0. A failed decode leaves peerId() 0.
			int decode(uint8_t buf[], uint16_t len) override;
			// 18, or -1 (nothing written): len < 18 or peerId() == 0.
			int encode(uint8_t buf[], uint16_t len) const override;
		private:
			uint32_t mPeerId = 0;
	};
}

#endif
