#ifndef FIRMWARE_MGMT_H_CCPLATFORM
#define FIRMWARE_MGMT_H_CCPLATFORM
#include <stddef.h>
#include <stdint.h>
#include <memory>
#include <vector>
#include "../peermgmt/IPeer.h"
#include "FirmwareTypes.h"

namespace CCFirmware {
	struct FwMgmtConfig;                     // FwMgmtConfig.h: only the code that calls Init needs it

	// The way into the firmware module. The accept functions and the other short calls never touch
	// the store; the blocking calls run the job an accept function handed out.
	class FirmwareMgmt {
		public:
			// ---- life cycle: main thread only ----
			static bool Init(FwMgmtConfig cfg);
			static void Stop();                  // refuses new work, cancels verify, joins the cleaner
			static void Reset();                 // after WorkerManagement::Shutdown(); implies Stop()
			static bool initialised();
			static uint32_t runningVersion();    // any thread
			static uint32_t restartRequests();   // any thread: how often restartDevice() ran

			// ---- short calls: any thread, never touch the store ----
			static FwAnswer acceptOpen (const FwImageInfo& info, const CCPeer::PeerPtr& from);
			static FwAnswer acceptBlock(uint64_t session, const CCPeer::PeerPtr& from, uint32_t block,
			                            uint16_t declaredLen, size_t len);
			static FwAnswer acceptApply(uint64_t session, const CCPeer::PeerPtr& from);
			static CCMessage::FwResult status(uint64_t session, const CCPeer::PeerPtr& from);
			static CCMessage::FwResult abort (uint64_t session, const CCPeer::PeerPtr& from);
			static bool applyResult(const std::shared_ptr<FwStoreJob>& job, CCMessage::FwResult& out);
			static void finishApply(const std::shared_ptr<FwStoreJob>& job);

			// ---- blocking calls: blocking-pool threads only ----
			static FwAnswer open(FwStoreJob& job);
			static FwAnswer storeBlock(FwStoreJob& job, const std::vector<uint8_t>& data);   // block 0: verify
			static CCMessage::FwResult apply(FwStoreJob& job);
		private:
			friend class FwStoreJob;
			static void jobDestroyed(FwStoreJob& job);     // any thread, never throws
			static void restartDevice(uint32_t version);   // placeholder: logs only
	};
}
#endif
