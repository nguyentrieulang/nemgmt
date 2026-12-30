#ifndef PEERMGMT_H_CCPLATFORM
#define PEERMGMT_H_CCPLATFORM
#include "RemotePeerMgmt.h"

namespace CCPeer {
	// Life cycle of the module. Main thread only.
	class PeerMgmt {
		public:
			// Starts the checking thread. false (reason logged): bad value, already initialised
			// (also after Stop, until Reset), no thread.
			static bool Init(const PeerMgmtConfig& cfg);
			// Idempotent; wakes and joins the thread. The list can still be read.
			static void Stop();
			// Stop, drop the list and what LocalPeerMgmt has loaded.
			// The log rate limiters are not reset: the first log line after Reset and Init may be
			// dropped if it comes within 5 seconds of an earlier one.
			static void Reset();
	};
}
#endif
