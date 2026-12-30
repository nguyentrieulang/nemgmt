#ifndef UDPPEER_H_CCPLATFORM
#define UDPPEER_H_CCPLATFORM
#include "IPeer.h"

namespace CCPeer {
	class UdpPeer : public IPeer {
		public:
			explicit UdpPeer(uint32_t channel);             // address "0.0.0.0", port 0: not sendable
			// Only while the object is being built. false (unchanged): ip is not IPv4.
			// Stores the canonical text (inet_pton then inet_ntop). "0.0.0.0" is valid.
			[[nodiscard]] bool setAddress(const std::string& ip);
			void setPort(uint16_t port);
			const std::string& address() const { return mIp; }
			uint16_t port() const { return mPort; }
			PeerType type() const override { return PeerType::Udp; }
			std::string info() const override;              // "udp 127.0.0.1:3399 channel 1"
			bool sameAddress(const IPeer& other) const override;
			PeerPtr withPeerId(uint32_t id) const override;
		protected:
			uint64_t sendAddress() const override { return mAddr; }
		private:
			void updateAddress();
			std::string mIp = "0.0.0.0";
			uint16_t    mPort = 0;
			uint64_t    mAddr = 0;      // udpAddress(mIp, mPort); 0 while mPort is 0 (nothing can be sent to port 0)
	};
}
#endif
