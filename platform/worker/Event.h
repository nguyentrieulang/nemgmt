#ifndef EVENT_H_CCPLATFORM
#define EVENT_H_CCPLATFORM
#include <stdint.h>
#include <functional>
#include <memory>
#include "../command/CommandTypes.h"
#include "../command/ICommand.h"
#include "../message/IMessage.h"
#include "../peermgmt/IPeer.h"
#include "JobResult.h"

namespace CCWorker {
	enum class EventType { Start, Message, Reply, JobResult };

	// Builds the command; runs on the worker thread that will own it.
	using CommandFactory = std::function<std::unique_ptr<CCCommand::ICommand>()>;

	// Where the message that created a command came from. Owned by the command's slot.
	struct RequestOrigin {
		CCPeer::PeerPtr from;                  // null: the command was not created from a received message
		uint64_t        tid = 0;               // TID of that message; 0 is a legal value from the network
		uint16_t        replyId = 0;           // the only MsgID reply() accepts; 0: no reply expected
		bool            replied = false;       // set once a reply was handed to the sender successfully
	};

	// Move-only. A dropped event frees its message.
	struct Event {
		EventType                            type = EventType::Message;
		CCCommand::CmdId                     cmd = 0;
		std::unique_ptr<CCMessage::IMessage> msg;      // Start (initial message, may be null) / Message
		RequestOrigin                        origin;   // Start only
		CommandFactory                       factory;  // Start
		uint64_t                             tid = 0;  // Reply. Posted only by WorkerManagement::deliverReply.
		// JobResult only. Posted only by WorkerManagement::deliverJobResult.
		uint64_t                             jobId = 0;
		std::unique_ptr<JobResult>           result;   // may be null
	};
}

#endif
