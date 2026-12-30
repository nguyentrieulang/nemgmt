#include "DeviceRequestCommand.h"

#include <exception>
#include <utility>

#include "../log/ILog.h"
#include "../worker/Context.h"
#include "../worker/worker.h"

namespace CCCommand {
	DeviceRequestCommand::DeviceRequestCommand(CCPeer::PeerPtr to, RequestFactory make, ResultCallback onResult,
	                                           uint64_t timeoutMs)
		: mTo(std::move(to)), mMake(std::move(make)), mOnResult(std::move(onResult)), mTimeoutMs(timeoutMs) {
	}

	int DeviceRequestCommand::finish(DeviceResult r, const CCMessage::DeviceReply* reply) {
		// Taken out first: a second call finds it empty.
		ResultCallback onResult;
		onResult.swap(mOnResult);
		try {
			if (onResult) onResult(r, reply);
		} catch (const std::exception& e) {
			LogPrint(ERROR_LOG, "device request: the callback threw: %s", e.what());
		} catch (...) {
			LogPrint(ERROR_LOG, "device request: the callback threw an unknown exception");
		}
		return CMD_STOP;
	}

	int DeviceRequestCommand::onStart(CCWorker::Context& ctx, const CCMessage::IMessage*) {
		// An exception that left onStart would stop the command without running the callback.
		try {
			std::unique_ptr<CCMessage::DeviceRequest> req = mMake ? mMake() : nullptr;
			if (!req || !req->isValid()) return finish(DeviceResult::InvalidArgument, nullptr);
			mReplyId = static_cast<uint16_t>((req->getMsgID() & MSG_BASE_MSK) | MSG_BASE_REPLY_MSK);
			if (ctx.sendRequest(std::move(req), mTo, mTimeoutMs) == 0)
				return finish(DeviceResult::SendFailed, nullptr);
		} catch (const std::exception& e) {
			LogPrint(ERROR_LOG, "device request: send failed: %s", e.what());
			return finish(DeviceResult::SendFailed, nullptr);
		} catch (...) {
			LogPrint(ERROR_LOG, "device request: send failed");
			return finish(DeviceResult::SendFailed, nullptr);
		}
		return CMD_CONTINUE;
	}

	int DeviceRequestCommand::onMessage(CCWorker::Context&, const CCMessage::IMessage& msg) {
		try {
			const auto* rsp = dynamic_cast<const CCMessage::DeviceReply*>(&msg);
			if (rsp == nullptr || rsp->getMsgID() != mReplyId) return finish(DeviceResult::BadReply, nullptr);
			const DeviceResult r = deviceResultFromStatus(rsp->status());
			return finish(r, r == DeviceResult::Ok ? rsp : nullptr);
		} catch (const std::exception& e) {
			LogPrint(ERROR_LOG, "device request: cannot use the reply: %s", e.what());
		} catch (...) {
			LogPrint(ERROR_LOG, "device request: cannot use the reply");
		}
		return finish(DeviceResult::BadReply, nullptr);
	}

	int DeviceRequestCommand::onTimeout(CCWorker::Context&, uint64_t) {
		return CMD_CONTINUE;   // no timer of its own
	}

	int DeviceRequestCommand::onReplyTimeout(CCWorker::Context&, uint64_t) {
		return finish(DeviceResult::Timeout, nullptr);
	}

	void DeviceRequestCommand::onShutdown(CCWorker::Context&) {
		finish(DeviceResult::Cancelled, nullptr);
	}

	bool DeviceRequestCommand::create(CCPeer::PeerPtr to, RequestFactory make, ResultCallback onResult,
	                                  uint64_t timeoutMs) {
		return CCWorker::WorkerManagement::create<DeviceRequestCommand>(nullptr, std::move(to), std::move(make),
			std::move(onResult), timeoutMs).valid();
	}
}
