#include "FirmwareFeature.h"

#include <exception>
#include <utility>

#include "FwUpdateMessages.h"
#include "MessageRouter.h"
#include "../command/FwResponderCommands.h"
#include "../firmwaremgmt/FirmwareMgmt.h"
#include "../firmwaremgmt/FwMgmtConfig.h"
#include "../log/ILog.h"
#include "../peermgmt/LocalPeerMgmt.h"
#include "../worker/SecureRandom.h"
#include "../worker/worker.h"

using CCFirmware::FirmwareMgmt;

namespace CCMessaging {
	namespace {
		// The module was turned on by loadFirmware() and not unloaded yet. Main thread only.
		bool gFirmwareLoaded = false;

		bool registerFwResponders() {
			registerFwMessages();
			return MessageRouter::registerCommand<CCCommand::FwUpdateOpenCommand>(MSG_FW_UPDATE_ID)
				&& MessageRouter::registerCommand<CCCommand::FwDataCommand>(MSG_FW_DATA_ID)
				&& MessageRouter::registerCommand<CCCommand::FwApplyCommand>(MSG_FW_APPLY_ID)
				&& MessageRouter::registerCommand<CCCommand::FwStatusCommand>(MSG_FW_STATUS_ID)
				&& MessageRouter::registerCommand<CCCommand::FwAbortCommand>(MSG_FW_ABORT_ID);
		}
	}

	// An app that lowers MessageRouter::setMaxMsgSize() below a data request: the large blocks are
	// dropped and the client sees NoReply.
	LoadResult loadFirmware(FirmwareConfig cfg) {
		bool initialisedHere = false, versionSet = false;
		uint32_t oldVersion = 0;
		try {
			// First: a second load is a failure whatever its configuration says.
			if (FirmwareMgmt::initialised()) {
				LogPrint(ERROR_LOG, "firmware update: already loaded");
				return LoadResult::kFailed;
			}
			if (!cfg.enabled) return LoadResult::kOff;
			if (!cfg.store && cfg.file.dir.empty()) {
				LogPrint(INFO_LOG, "firmware update: off, no directory is configured");
				return LoadResult::kOff;
			}
			if (cfg.store && !cfg.file.dir.empty()) {
				LogPrint(WARN_LOG, "firmware update: a store is given, dir and the other file settings are ignored");
			}
			if (!CCWorker::WorkerManagement::hasBlockingPool()) {
				LogPrint(ERROR_LOG, "firmware update: needs a blocking pool");
				return LoadResult::kFailed;
			}
			// Without it a client cannot verify the update and nobody gets the notify.
			if (CCPeer::LocalPeerMgmt::peerId() == 0) {
				LogPrint(ERROR_LOG, "firmware update: PeerMgmt is not loaded");
				return LoadResult::kFailed;
			}
			CCFirmware::FwMgmtConfig module;
			// The module takes its default for 0, the file store must get the same limit.
			if (cfg.maxImageSize == 0) cfg.maxImageSize = module.maxImageSize;
			module.store = std::move(cfg.store);
			if (!module.store) {
				cfg.file.maxImageSize = cfg.maxImageSize;
				auto store = std::make_shared<CCFirmware::FileFirmwareStore>(std::move(cfg.file));
				if (!store->open()) return LoadResult::kFailed;      // the store has logged the reason
				LogPrint(WARN_LOG, "firmware update: the file store writes files and installs nothing");
				module.store = std::move(store);
			}
			module.random32 = CCWorker::secureRandom32;
			module.maxImageSize = cfg.maxImageSize;
			module.sessionTimeoutMs = cfg.sessionTimeoutMs;
			if (!FirmwareMgmt::Init(std::move(module))) return LoadResult::kFailed;
			initialisedHere = true;
			oldVersion = CCPeer::LocalPeerMgmt::info().fwVersion;
			CCPeer::LocalPeerMgmt::setFwVersion(FirmwareMgmt::runningVersion());
			versionSet = true;
			// The handlers go last: the router cannot remove them.
			if (registerFwResponders()) {
				if (FirmwareMgmt::runningVersion() == 0) {
					LogPrint(WARN_LOG, "firmware update: the running version is unknown, any other version is accepted");
				}
				gFirmwareLoaded = true;
				return LoadResult::kOn;
			}
			LogPrint(ERROR_LOG, "firmware update: cannot register the request handlers");
		} catch (const std::exception& e) {
			LogPrint(ERROR_LOG, "firmware update: load failed: %s", e.what());
		} catch (...) {
			LogPrint(ERROR_LOG, "firmware update: load failed");
		}
		if (versionSet) CCPeer::LocalPeerMgmt::setFwVersion(oldVersion);
		if (initialisedHere) FirmwareMgmt::Reset();
		return LoadResult::kFailed;
	}

	void stopFirmware() {
		if (gFirmwareLoaded) FirmwareMgmt::Stop();
	}

	void unloadFirmware() {
		if (!gFirmwareLoaded) return;
		FirmwareMgmt::Reset();
		gFirmwareLoaded = false;
	}
}
