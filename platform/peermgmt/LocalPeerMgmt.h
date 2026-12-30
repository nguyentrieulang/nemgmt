#ifndef LOCALPEERMGMT_H_CCPLATFORM
#define LOCALPEERMGMT_H_CCPLATFORM
#include <stdint.h>

namespace CCPeer {
	struct LocalPeerInfo {
		uint32_t peerId = 0;           // != 0 once loaded
		uint32_t fwVersion = 0;        // layout of FwVersion.h; 0 = unknown
	};

	// What this process says about itself. All functions are thread safe.
	class LocalPeerMgmt {
		public:
			// false (nothing changed): peerId is 0, or already loaded.
			static bool          load(LocalPeerInfo info);
			// May be called again and again. Ignored (with a warning) before load().
			static void          setFwVersion(uint32_t version);
			static uint32_t      peerId();           // 0 before load()
			static LocalPeerInfo info();             // a copy; all zero before load()
		private:
			friend class PeerMgmt;
			static void reset();                     // back to "not loaded"
	};
}
#endif
