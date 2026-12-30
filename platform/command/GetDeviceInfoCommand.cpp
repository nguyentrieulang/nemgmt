#include "GetDeviceInfoCommand.h"

#include <exception>
#include <memory>
#include <utility>

#include "../log/ILog.h"
#include "../message/GetDeviceInfoReply.h"
#include "../message/GetDeviceInfoRequest.h"
#include "../worker/Context.h"
#include "../worker/worker.h"

namespace CCCommand {
	namespace {
		constexpr uint64_t kDefaultTimeoutMs = 2000;
	}

	GetDeviceInfoCommand::GetDeviceInfoCommand(CCPeer::PeerPtr to, ResultCallback onResult, uint64_t timeoutMs)
		: mTo(std::move(to)), mOnResult(std::move(onResult)),
		  mTimeoutMs(timeoutMs != 0 ? timeoutMs : kDefaultTimeoutMs) {
	}

	int GetDeviceInfoCommand::onStart(CCWorker::Context& ctx, const CCMessage::IMessage*) {
		uint64_t tid = 0;
		try {
			tid = ctx.sendRequest(std::make_unique<CCMessage::GetDeviceInfoRequest>(), mTo, mTimeoutMs);
		} catch (const std::exception& e) {
			LogPrint(ERROR_LOG, "getdeviceinfo: send failed: %s", e.what());
		} catch (...) {
			LogPrint(ERROR_LOG, "getdeviceinfo: send failed");
		}
		// An exception that left onStart would stop the command without running the callback.
		if (tid == 0) return finish(DeviceInfoResult::SendFailed, DeviceInfo{});
		return CMD_CONTINUE;
	}

	int GetDeviceInfoCommand::onMessage(CCWorker::Context&, const CCMessage::IMessage& msg) {
		DeviceInfo info;
		bool ok = false;
		try {
			// The VALUE comes from the network: it is parsed here, on the worker, and never logged.
			const auto* rsp = dynamic_cast<const CCMessage::GetDeviceInfoReply*>(&msg);
			ok = rsp != nullptr && rsp->parseBody(info.fwVersion);
		} catch (const std::exception& e) {
			LogPrint(ERROR_LOG, "getdeviceinfo: cannot read the reply: %s", e.what());
		} catch (...) {
			LogPrint(ERROR_LOG, "getdeviceinfo: cannot read the reply");
		}
		return finish(ok ? DeviceInfoResult::Ok : DeviceInfoResult::BadReply, ok ? info : DeviceInfo{});
	}

	int GetDeviceInfoCommand::onTimeout(CCWorker::Context&, uint64_t) {
		return CMD_CONTINUE;   // no timer of its own
	}

	int GetDeviceInfoCommand::onReplyTimeout(CCWorker::Context&, uint64_t) {
		return finish(DeviceInfoResult::Timeout, DeviceInfo{});
	}

	int GetDeviceInfoCommand::finish(DeviceInfoResult result, const DeviceInfo& info) {
		try {
			if (mOnResult) mOnResult(result, info);
		} catch (const std::exception& e) {
			LogPrint(ERROR_LOG, "getdeviceinfo: the callback threw: %s", e.what());
		} catch (...) {
			LogPrint(ERROR_LOG, "getdeviceinfo: the callback threw");
		}
		return CMD_STOP;
	}

	bool GetDeviceInfoCommand::create(CCPeer::PeerPtr to, ResultCallback onResult, uint64_t timeoutMs) {
		return CCWorker::WorkerManagement::create<GetDeviceInfoCommand>(nullptr, std::move(to), std::move(onResult), timeoutMs).valid();
	}
}
