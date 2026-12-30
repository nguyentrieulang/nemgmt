#include "SamplePeriodicRequestCommand.h"
#include <utility>
#include <cstdio>
#include <memory>
#include "../message/IMessage.h"
#include "../message/MsgNames.h"
#include "../message/sample_msg.h"
#include "../worker/Context.h"
#include "../worker/worker.h"

namespace CCCommand {
	SamplePeriodicRequestCommand::SamplePeriodicRequestCommand(CCPeer::PeerPtr to, uint64_t periodMs, uint64_t replyTimeoutMs)
		: mTo(std::move(to)), mPeriodMs(periodMs), mReplyTimeoutMs(replyTimeoutMs) {}

	int SamplePeriodicRequestCommand::sendOne(CCWorker::Context& ctx) {
		auto req = std::make_unique<CCMessage::SampleMsg>();
		uint64_t tid = ctx.sendRequest(std::move(req), mTo, mReplyTimeoutMs);
		if (tid == 0) {
			printf("[client] send #%llu failed, will retry in %llu ms\n",
			       (unsigned long long)(mSent + 1), (unsigned long long)mPeriodMs);
		} else {
			++mSent;
			printf("[client] sent request #%llu, tid %llx\n",
			       (unsigned long long)mSent, (unsigned long long)tid);
		}
		int ret = CMD_CONTINUE;
		if (ctx.startTimer(mPeriodMs) == 0) {
			// Without the timer the command would stay alive but never send again.
			printf("[client] cannot arm the period timer, stopping\n");
			ret = CMD_STOP;
		}
		fflush(stdout);
		return ret;
	}

	int SamplePeriodicRequestCommand::onStart(CCWorker::Context& ctx, const CCMessage::IMessage*) {
		return sendOne(ctx);
	}

	int SamplePeriodicRequestCommand::onMessage(CCWorker::Context&, const CCMessage::IMessage& msg) {
		++mReceived;
		const auto* ip = dynamic_cast<const CCMessage::IIPBaseMessage*>(&msg);
		if (ip != nullptr) {
			printf("[client] got reply: %s, tid %llx (sent %llu, received %llu, timeout %llu)\n",
			       CCMessage::msgIdName(ip->getMsgID()), (unsigned long long)ip->getTID(),
			       (unsigned long long)mSent, (unsigned long long)mReceived, (unsigned long long)mTimeouts);
		} else {
			printf("[client] got reply (unknown message type) (sent %llu, received %llu, timeout %llu)\n",
			       (unsigned long long)mSent, (unsigned long long)mReceived, (unsigned long long)mTimeouts);
		}
		fflush(stdout);
		return CMD_CONTINUE;
	}

	int SamplePeriodicRequestCommand::onTimeout(CCWorker::Context& ctx, uint64_t) {
		return sendOne(ctx);
	}

	int SamplePeriodicRequestCommand::onReplyTimeout(CCWorker::Context&, uint64_t tid) {
		++mTimeouts;
		printf("[client] timeout, tid %llx (sent %llu, received %llu, timeout %llu)\n",
		       (unsigned long long)tid, (unsigned long long)mSent,
		       (unsigned long long)mReceived, (unsigned long long)mTimeouts);
		fflush(stdout);
		return CMD_CONTINUE;
	}

	bool SamplePeriodicRequestCommand::create(CCPeer::PeerPtr to, uint64_t periodMs, uint64_t replyTimeoutMs) {
		return CCWorker::WorkerManagement::create<SamplePeriodicRequestCommand>(nullptr, std::move(to), periodMs, replyTimeoutMs).valid();
	}
}
