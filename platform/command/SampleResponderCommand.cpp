#include "SampleResponderCommand.h"
#include <cstdio>
#include <memory>
#include "../log/ILog.h"
#include "../message/IMessage.h"
#include "../message/MsgNames.h"
#include "../message/sample_msg.h"
#include "../peermgmt/IPeer.h"
#include "../worker/Context.h"

namespace CCCommand {
	int SampleResponderCommand::onStart(CCWorker::Context& ctx, const CCMessage::IMessage* initial) {
		const auto* req = dynamic_cast<const CCMessage::IIPBaseMessage*>(initial);
		if (req == nullptr) return CMD_STOP;
		auto rsp = std::make_unique<CCMessage::SampleMsg>();
		rsp->setMsgID(MSG_SAMPLE_REPLY_ID);
		const CCPeer::PeerPtr from = ctx.requestPeer();
		printf("[server] got request: %s, tid %llx, from %s\n",
		       CCMessage::msgIdName(req->getMsgID()), (unsigned long long)req->getTID(),
		       from ? from->info().c_str() : "-");
		LogPrint(INFO_LOG, "reply tid %llx", (unsigned long long)req->getTID());
		bool ok = ctx.reply(std::move(rsp));
		printf("[server] reply %s, tid %llx\n", ok ? "sent" : "FAILED", (unsigned long long)req->getTID());
		fflush(stdout);
		return CMD_STOP;
	}

	int SampleResponderCommand::onMessage(CCWorker::Context&, const CCMessage::IMessage&) {
		return CMD_STOP;
	}

	int SampleResponderCommand::onTimeout(CCWorker::Context&, uint64_t) {
		return CMD_STOP;
	}
}
