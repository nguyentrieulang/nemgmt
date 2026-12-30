#ifndef IPEER_H_CCPLATFORM
#define IPEER_H_CCPLATFORM
#include <stdint.h>
#include <memory>
#include <string>

namespace CCMessaging { class MessageRouter; }      // friend only, no include

namespace CCPeer {
	enum class PeerType : uint8_t { Udp, Fifo };
	class IPeer;
	using PeerPtr = std::shared_ptr<const IPeer>;      // never changed after it is shared

	// The other end of a conversation: a type, a channel, an address and an optional peer id.
	class IPeer {
		public:
			virtual ~IPeer() = default;
			uint32_t peerId() const { return mPeerId; }     // 0 = unknown
			// Udp and Fifo are reserved for UdpPeer, FifoPeer and their subclasses: static_casts rely on it.
			virtual PeerType    type() const = 0;
			virtual std::string info() const = 0;           // for logs; no control characters
			bool sendable() const { return sendAddress() != 0; }
			// Same type, channel and address, and both sendable(). peerId is not compared. No lock.
			// Compares stored numbers only: never calls into transport.
			virtual bool        sameAddress(const IPeer& other) const = 0;
			virtual PeerPtr     withPeerId(uint32_t id) const = 0;   // a copy that carries the id
		protected:
			explicit IPeer(uint32_t channel) : mChannel(channel) {}
			IPeer(const IPeer&) = default;
			IPeer& operator=(const IPeer&) = delete;
			void setPeerId(uint32_t id) { mPeerId = id; }
			// For MessageRouter only. 0 = cannot be sent to. Takes no lock.
			uint32_t channel() const { return mChannel; }
			virtual uint64_t sendAddress() const = 0;
		private:
			friend class CCMessaging::MessageRouter;
			uint32_t mChannel;
			uint32_t mPeerId = 0;
	};
}
#endif
