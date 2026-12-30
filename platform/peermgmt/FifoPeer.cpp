#include "FifoPeer.h"
#include "../transport/PeerAddress.h"

namespace CCPeer {
	FifoPeer::FifoPeer(uint32_t channel) : IPeer(channel) {}

	bool FifoPeer::setAddress(uint64_t addr) {
		if (addr == 0) return false;
		std::string path = CCTransport::fifoPath(addr);
		if (path.empty()) return false;
		mAddr = addr;
		mPath = std::move(path);
		return true;
	}

	std::string FifoPeer::info() const {
		// The path may come from a received frame: keep control and non-ASCII bytes out of the logs.
		std::string safe = mPath;
		for (char& c : safe) {
			unsigned char b = static_cast<unsigned char>(c);
			if (b < 0x20 || b >= 0x7F) c = '?';
		}
		return "fifo " + safe + " channel " + std::to_string(channel());
	}

	bool FifoPeer::sameAddress(const IPeer& other) const {
		if (other.type() != type()) return false;
		const FifoPeer& o = static_cast<const FifoPeer&>(other);
		return mAddr != 0 && o.mAddr == mAddr && o.channel() == channel();
	}

	PeerPtr FifoPeer::withPeerId(uint32_t id) const {
		auto copy = std::make_shared<FifoPeer>(*this);
		copy->setPeerId(id);
		return copy;
	}
}
