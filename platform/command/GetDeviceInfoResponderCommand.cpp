#include "GetDeviceInfoResponderCommand.h"

#include <chrono>
#include <memory>
#include <utility>

#include "../lock/ILock.h"
#include "../log/ILog.h"
#include "../log/LogRateLimit.h"
#include "../message/GetDeviceInfoReply.h"
#include "../message/GetDeviceInfoRequest.h"
#include "../peermgmt/LocalPeerMgmt.h"
#include "../worker/Context.h"

namespace CCCommand {
	namespace {
		// One limiter for the process: the command lives for one callback, on any worker.
		// Rate limited because any sender can cause it (one that cannot be answered).
		void logNotSent() {
			static std::unique_ptr<CCLock::ILock> lock(CCLock::LockFactory::createLock(STD_MUTEX_LOCK));
			static CCLog::LogRateLimit limit;          // guarded by lock
			uint64_t dropped = 0;
			{
				CCLock::LockGuard guard(*lock);
				if (!limit.allow(std::chrono::steady_clock::now(), dropped)) return;
			}
			LogPrint(WARN_LOG, "getdeviceinfo: cannot send the reply (%llu more not logged)",
				static_cast<unsigned long long>(dropped));
		}
	}

	int GetDeviceInfoResponderCommand::onStart(CCWorker::Context& ctx, const CCMessage::IMessage* initial) {
		if (dynamic_cast<const CCMessage::GetDeviceInfoRequest*>(initial) == nullptr) return CMD_STOP;
		const CCPeer::LocalPeerInfo self = CCPeer::LocalPeerMgmt::info();
		if (self.peerId == 0) return CMD_STOP;   // not loaded or unloaded, as for heartbeat
		auto rsp = std::make_unique<CCMessage::GetDeviceInfoReply>();
		rsp->setFwVersion(self.fwVersion);
		if (!ctx.reply(std::move(rsp))) logNotSent();
		return CMD_STOP;
	}

	int GetDeviceInfoResponderCommand::onMessage(CCWorker::Context&, const CCMessage::IMessage&) {
		return CMD_STOP;
	}

	int GetDeviceInfoResponderCommand::onTimeout(CCWorker::Context&, uint64_t) {
		return CMD_STOP;
	}
}
