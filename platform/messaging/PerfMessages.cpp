#include "PerfMessages.h"

#include <memory>

#include "MessageRouter.h"
#include "../command/PerfQueryCommand.h"
#include "../message/PerfGetReply.h"
#include "../message/PerfGetRequest.h"

namespace CCMessaging {
	void registerPerfMessages() {
		MessageRouter::registerMessage(MSG_PERF_GET_ID, [] {
			return std::make_unique<CCMessage::PerfGetRequest>();
		});
		MessageRouter::registerMessage(MSG_PERF_GET_REPLY_ID, [] {
			return std::make_unique<CCMessage::PerfGetReply>();
		});
	}

	bool registerPerfResponder() {
		registerPerfMessages();
		return MessageRouter::registerCommand<CCCommand::PerfQueryCommand>(MSG_PERF_GET_ID);
	}
}
