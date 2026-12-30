#include "ReadFlashIdCommand.h"
#include <utility>
#include <memory>
#include "../message/ReadFlashIdReply.h"
#include "../message/DeviceEmptyRequest.h"
#include "../worker/Context.h"
#include "../worker/worker.h"

namespace CCCommand {
	ReadFlashIdCommand::ReadFlashIdCommand(CCPeer::PeerPtr to, ResultCallback onResult, uint64_t timeoutMs)
		: mTo(std::move(to)), mOnResult(std::move(onResult)), mTimeoutMs(timeoutMs) {}

	int ReadFlashIdCommand::finish(DeviceResult r, const FlashId& id) {
		ResultCallback onResult = std::move(mOnResult);
		mOnResult = nullptr;
		if (onResult) onResult(r, id);
		return CMD_STOP;
	}

	int ReadFlashIdCommand::onStart(CCWorker::Context& ctx, const CCMessage::IMessage*) {
		auto req = std::make_unique<CCMessage::DeviceEmptyRequest>(MSG_READ_FLASH_ID);
		if (ctx.sendRequest(std::move(req), mTo, mTimeoutMs) == 0) return finish(DeviceResult::SendFailed);
		return CMD_CONTINUE;
	}

	int ReadFlashIdCommand::onMessage(CCWorker::Context&, const CCMessage::IMessage& msg) {
		const auto* rsp = dynamic_cast<const CCMessage::ReadFlashIdReply*>(&msg);
		if (rsp == nullptr || rsp->getMsgID() != MSG_READ_FLASH_REPLY_ID)
			return finish(DeviceResult::BadReply);
		DeviceResult r = deviceResultFromStatus(rsp->status());
		FlashId id;
		if (r == DeviceResult::Ok) {
			id.mfgId = rsp->mfgId();
			id.memType = rsp->memType();
			id.memCapacity = rsp->memCapacity();
		}
		return finish(r, id);
	}

	int ReadFlashIdCommand::onTimeout(CCWorker::Context&, uint64_t) {
		return finish(DeviceResult::Timeout);	// the callback runs exactly once, empty FlashId
	}

	int ReadFlashIdCommand::onReplyTimeout(CCWorker::Context&, uint64_t) {
		return finish(DeviceResult::Timeout);
	}

	bool ReadFlashIdCommand::create(CCPeer::PeerPtr to, ResultCallback onResult, uint64_t timeoutMs) {
		return CCWorker::WorkerManagement::create<ReadFlashIdCommand>(nullptr, std::move(to), std::move(onResult), timeoutMs).valid();
	}
}
