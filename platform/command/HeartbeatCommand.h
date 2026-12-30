#ifndef HEARTBEAT_COMMAND_H_CCPLATFORM
#define HEARTBEAT_COMMAND_H_CCPLATFORM
#include <stdint.h>
#include "CommandTypes.h"
#include "ICommand.h"
#include "../message/IMessage.h"
#include "../peermgmt/IPeer.h"

namespace CCCommand {
	constexpr uint64_t kHeartbeatReplyTimeoutMs = 2000;

	struct HeartbeatOptions {
		uint64_t intervalMs = 5000;                      // from one send to the next; 0: default
		uint64_t timeoutMs  = kHeartbeatReplyTimeoutMs;  // 0: default; may exceed intervalMs
	};

	class StopHeartbeat : public CCMessage::IMessage {};

	// Sends a heartbeat to `to`: the first beat at once, then every intervalMs.
	// Invalid ref: `to` is null or !to->sendable(), PeerMgmt is not loaded (LocalPeerMgmt::peerId() == 0),
	// or the command cannot be created. Whether the channel of `to` exists is not checked.
	// Two calls give two commands.
	CommandRef startHeartbeat(CCPeer::PeerPtr to, HeartbeatOptions opt = {});
	// false: invalid ref or the stop message could not be queued (call again).
	// The row of the peer stays until it expires.
	bool stopHeartbeat(CommandRef ref);

	class HeartbeatCommand : public ICommand {
		public:
			HeartbeatCommand(CCPeer::PeerPtr to, HeartbeatOptions opt);
			int onStart       (CCWorker::Context& ctx, const CCMessage::IMessage* initial) override;
			int onMessage     (CCWorker::Context& ctx, const CCMessage::IMessage& msg) override;
			int onTimeout     (CCWorker::Context& ctx, uint64_t timerId) override;
			int onReplyTimeout(CCWorker::Context& ctx, uint64_t tid) override;

		private:
			int beat(CCWorker::Context& ctx);

			const CCPeer::PeerPtr mTo;      // destination of the request and the row written to the peer list
			HeartbeatOptions      mOpt;
	};
}

#endif
