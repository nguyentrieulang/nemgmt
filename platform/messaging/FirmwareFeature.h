#ifndef FIRMWARE_FEATURE_H_NEMGMT
#define FIRMWARE_FEATURE_H_NEMGMT
#include <stdint.h>
#include <memory>
#include "FeatureLoad.h"
#include "../firmwaremgmt/FileFirmwareStore.h"

// Server side of the firmware update in one call. All functions: main thread only.
namespace CCMessaging {
	struct FirmwareConfig {
		bool enabled = true;
		CCFirmware::FileFirmwareStoreConfig file;            // dir empty and no store: the feature stays off
		uint32_t maxImageSize     = 128u * 1024u * 1024u;    // overrides file.maxImageSize
		uint64_t sessionTimeoutMs = 300000;
		std::shared_ptr<CCFirmware::IFirmwareStore> store;   // optional: an app or test store; file is then ignored
		bool allowNetwork = false;   // read by the app: may it run while listening beyond loopback?
	};

	// After WorkerManagement::Init (with a blocking pool), MessageRouter::Init and loadPeerMgmt,
	// before opening an endpoint. Never throws. Sets the firmware version of the local peer to the
	// version of the store. kFailed (reason logged): this call left no module running. A second load
	// is kFailed and leaves the first one running, also when disabled or without a directory.
	LoadResult loadFirmware(FirmwareConfig cfg);
	void stopFirmware();       // between MessageRouter::Stop() and WorkerManagement::Shutdown(), before stopPeerMgmt()
	void unloadFirmware();     // after MessageRouter::Close()
	// stop and unload do nothing unless loadFirmware() turned the module on; calling twice is fine.
}
#endif
