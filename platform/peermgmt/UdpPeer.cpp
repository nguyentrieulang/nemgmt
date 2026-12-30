#include "UdpPeer.h"
#include <arpa/inet.h>
#include "../transport/PeerAddress.h"

namespace CCPeer {
	UdpPeer::UdpPeer(uint32_t channel) : IPeer(channel) {}

	bool UdpPeer::setAddress(const std::string& ip) {
		struct in_addr bin;
		char text[INET_ADDRSTRLEN];
		// An embedded NUL would let inet_pton accept only the leading part.
		if (ip.find('\0') != std::string::npos) return false;
		if (inet_pton(AF_INET, ip.c_str(), &bin) != 1) return false;
		if (!inet_ntop(AF_INET, &bin, text, sizeof(text))) return false;
		mIp = text;
		updateAddress();
		return true;
	}

	void UdpPeer::setPort(uint16_t port) {
		mPort = port;
		updateAddress();
	}

	void UdpPeer::updateAddress() {
		mAddr = mPort != 0 ? CCTransport::udpAddress(mIp, mPort) : 0;
	}

	std::string UdpPeer::info() const {
		return "udp " + mIp + ":" + std::to_string(mPort) + " channel " + std::to_string(channel());
	}

	bool UdpPeer::sameAddress(const IPeer& other) const {
		if (other.type() != type()) return false;
		const UdpPeer& o = static_cast<const UdpPeer&>(other);
		return mAddr != 0 && o.mAddr == mAddr && o.channel() == channel();
	}

	PeerPtr UdpPeer::withPeerId(uint32_t id) const {
		auto copy = std::make_shared<UdpPeer>(*this);
		copy->setPeerId(id);
		return copy;
	}
}
