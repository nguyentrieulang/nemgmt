#ifndef REMOTEPEERMGMT_H_CCPLATFORM
#define REMOTEPEERMGMT_H_CCPLATFORM
#include <stddef.h>
#include <stdint.h>
#include <chrono>
#include <optional>
#include <vector>

#include "IPeer.h"

namespace CCPeer {
	struct PeerMgmtConfig {
		uint32_t periodMs = 5000;      // one heartbeat period, for the 3-period rule. 1..3600000
		uint32_t checkMs  = 5000;      // period of the checking thread. 1..3600000; not in the ini file
		size_t   maxPeers = 256;       // 1..4096
	};

	struct RemotePeer {
		PeerPtr peer;                  // carries peer_id and the current address
		std::chrono::steady_clock::time_point lastHeartbeat;
		std::chrono::steady_clock::time_point joinedAt;
	};

	enum class SeenResult : uint8_t { Added, Refreshed, AddressChanged, Full, Ignored };

	// The list of peers that are online. At most one row per peer_id and one row per address.
	// A row without a heartbeat for more than 3 periods is offline: it is not returned any more,
	// and the checking thread removes it later. All public functions are thread safe.
	class RemotePeerMgmt {
		public:
			// Ignored: peerId 0, from null or not sendable, not initialised or stopped.
			// May throw std::bad_alloc; the list may already have changed when it does.
			static SeenResult heartbeatSeen(uint32_t peerId, const PeerPtr& from);
			// May throw std::bad_alloc.
			static std::vector<RemotePeer>   listOnline();                    // ascending peer_id
			static std::optional<RemotePeer> find(uint32_t peerId);
			// The peerId of the argument is not used.
			static std::optional<RemotePeer> findByAddress(const IPeer& peer);
		private:
			friend class PeerMgmt;
			// Main thread only.
			static bool start(const PeerMgmtConfig& cfg);
			static void stop();
			static void reset();
	};
}
#endif
