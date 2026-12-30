#ifndef FIFOPEER_H_CCPLATFORM
#define FIFOPEER_H_CCPLATFORM
#include "IPeer.h"

namespace CCPeer {
	class FifoPeer : public IPeer {
		public:
			explicit FifoPeer(uint32_t channel);            // no address: not sendable
			// Only while the object is being built. addr: issued by transport (receive callback or
			// fifoAddress of a configured path). false (unchanged): 0 or unknown address.
			[[nodiscard]] bool setAddress(uint64_t addr);
			const std::string& path() const { return mPath; }   // for logs
			PeerType type() const override { return PeerType::Fifo; }
			std::string info() const override;              // "fifo /tmp/x channel 2"
			bool sameAddress(const IPeer& other) const override;
			PeerPtr withPeerId(uint32_t id) const override;
		protected:
			uint64_t sendAddress() const override { return mAddr; }
		private:
			uint64_t    mAddr = 0;
			std::string mPath;                              // fifoPath(mAddr)
	};
}
#endif
