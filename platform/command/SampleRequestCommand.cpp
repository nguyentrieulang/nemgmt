#include "SampleRequestCommand.h"
#include <utility>
#include <memory>
#include "../log/ILog.h"
#include "../message/sample_msg.h"
#include "../worker/Context.h"
#include "../worker/worker.h"

namespace CCCommand {
	SampleRequestCommand::SampleRequestCommand(CCPeer::PeerPtr to) : mTo(std::move(to)) {}

	int SampleRequestCommand::onStart(CCWorker::Context& ctx, const CCMessage::IMessage*) {
		auto req = std::make_unique<CCMessage::SampleMsg>();
		uint64_t tid = ctx.sendRequest(std::move(req), mTo, 3000);
		return tid == 0 ? CMD_STOP : CMD_CONTINUE;
	}

	int SampleRequestCommand::onMessage(CCWorker::Context&, const CCMessage::IMessage&) {
		LogPrint(INFO_LOG, "%s", "sample request got a reply");
		return CMD_STOP;
	}

	int SampleRequestCommand::onTimeout(CCWorker::Context&, uint64_t) {
		return CMD_STOP;
	}

	int SampleRequestCommand::onReplyTimeout(CCWorker::Context&, uint64_t tid) {
		LogPrint(INFO_LOG, "sample request timed out, tid %llx", (unsigned long long)tid);
		return CMD_STOP;
	}

	bool SampleRequestCommand::create(CCPeer::PeerPtr to) {
		return CCWorker::WorkerManagement::create<SampleRequestCommand>(nullptr, std::move(to)).valid();
	}
}
