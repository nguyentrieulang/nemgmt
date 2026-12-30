#include "SetGpioCommand.h"
#include <utility>
#include <memory>
#include "../message/DeviceStatusReply.h"
#include "../message/SetGpioRequest.h"
#include "../worker/Context.h"
#include "../worker/worker.h"

namespace CCCommand {
	SetGpioCommand::SetGpioCommand(CCPeer::PeerPtr to, uint8_t index, CCMessage::GpioTiming timing, ResultCallback onResult,
	                               uint64_t timeoutMs)
		: mTo(std::move(to)), mIndex(index), mTiming(timing), mOnResult(std::move(onResult)), mTimeoutMs(timeoutMs) {}

	int SetGpioCommand::finish(DeviceResult r) {
		ResultCallback onResult = std::move(mOnResult);
		mOnResult = nullptr;
		if (onResult) onResult(r);
		return CMD_STOP;
	}

	int SetGpioCommand::onStart(CCWorker::Context& ctx, const CCMessage::IMessage*) {
		auto req = std::make_unique<CCMessage::SetGpioRequest>();
		req->set(mIndex, mTiming);
		if (!req->isValid()) return finish(DeviceResult::InvalidArgument);
		if (ctx.sendRequest(std::move(req), mTo, mTimeoutMs) == 0) return finish(DeviceResult::SendFailed);
		return CMD_CONTINUE;
	}

	int SetGpioCommand::onMessage(CCWorker::Context&, const CCMessage::IMessage& msg) {
		const auto* rsp = dynamic_cast<const CCMessage::DeviceStatusReply*>(&msg);
		if (rsp == nullptr || rsp->getMsgID() != MSG_SET_GPIO_REPLY_ID)
			return finish(DeviceResult::BadReply);
		return finish(deviceResultFromStatus(rsp->status()));
	}

	int SetGpioCommand::onTimeout(CCWorker::Context&, uint64_t) {
		return finish(DeviceResult::Timeout);	// the callback runs exactly once (no-op if already finished)
	}

	int SetGpioCommand::onReplyTimeout(CCWorker::Context&, uint64_t) {
		return finish(DeviceResult::Timeout);
	}

	bool SetGpioCommand::create(CCPeer::PeerPtr to, uint8_t index, CCMessage::GpioTiming timing,
	                            ResultCallback onResult, uint64_t timeoutMs) {
		return CCWorker::WorkerManagement::create<SetGpioCommand>(nullptr, std::move(to), index, timing,
			std::move(onResult), timeoutMs).valid();
	}
}
