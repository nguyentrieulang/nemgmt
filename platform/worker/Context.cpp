#include "Context.h"
#include "worker.h"

namespace CCWorker {
	Context::Context(Worker& worker, CCCommand::CmdId id) : mWorker(worker), mId(id) {}

	CCCommand::CommandRef Context::self() const {
		CCCommand::CommandRef ref;
		ref.worker = mWorker.index();
		ref.id     = mId;
		return ref;
	}

	uint64_t Context::startTimer(uint64_t ms) {
		return mWorker.startTimer(mId, ms);
	}

	void Context::cancelTimer(uint64_t timerId) {
		mWorker.cancelTimer(mId, timerId);
	}

	uint64_t Context::sendRequest(std::unique_ptr<CCMessage::IIPBaseMessage> req,
	                              const CCPeer::PeerPtr& to, uint64_t timeoutMs) {
		return mWorker.sendRequest(mId, std::move(req), to, timeoutMs);
	}

	bool Context::reply(std::unique_ptr<CCMessage::IIPBaseMessage> rsp) {
		return mWorker.reply(mId, std::move(rsp));
	}

	CCPeer::PeerPtr Context::requestPeer() const {
		return mWorker.requestPeer(mId);
	}

	bool Context::sendNotify(std::unique_ptr<CCMessage::IIPBaseMessage> msg, const CCPeer::PeerPtr& to) {
		return mWorker.sendNotify(std::move(msg), to);
	}

	uint64_t Context::runBlocking(BlockingFn fn, uint64_t timeoutMs) {
		return mWorker.runBlocking(mId, std::move(fn), timeoutMs);
	}
}
