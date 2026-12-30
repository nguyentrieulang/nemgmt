#include "HeartbeatCommand.h"
#include <exception>
#include <memory>
#include <utility>
#include "../log/ILog.h"
#include "../message/HeartbeatMsg.h"
#include "../peermgmt/LocalPeerMgmt.h"
#include "../peermgmt/RemotePeerMgmt.h"
#include "../worker/Context.h"
#include "../worker/worker.h"

namespace CCCommand {
	CommandRef startHeartbeat(CCPeer::PeerPtr to, HeartbeatOptions opt) {
		if (!to || !to->sendable() || CCPeer::LocalPeerMgmt::peerId() == 0) return CommandRef{};
		try {
			return CCWorker::WorkerManagement::create<HeartbeatCommand>(nullptr, std::move(to), opt);
		} catch (const std::exception& e) {
			LogPrint(ERROR_LOG, "heartbeat: cannot create the command: %s", e.what());
		} catch (...) {
			LogPrint(ERROR_LOG, "heartbeat: cannot create the command");
		}
		return CommandRef{};
	}

	bool stopHeartbeat(CommandRef ref) {
		if (!ref.valid()) return false;
		try {
			return CCWorker::WorkerManagement::sendMessage(ref, std::make_unique<StopHeartbeat>());
		} catch (...) {
			return false;
		}
	}

	HeartbeatCommand::HeartbeatCommand(CCPeer::PeerPtr to, HeartbeatOptions opt)
		: mTo(std::move(to)), mOpt(opt) {
		if (mOpt.intervalMs == 0) mOpt.intervalMs = HeartbeatOptions{}.intervalMs;
		if (mOpt.timeoutMs == 0) mOpt.timeoutMs = kHeartbeatReplyTimeoutMs;
	}

	int HeartbeatCommand::onStart(CCWorker::Context& ctx, const CCMessage::IMessage*) {
		return beat(ctx);
	}

	// No exception may leave a callback: the worker would take it as CMD_STOP.
	int HeartbeatCommand::onMessage(CCWorker::Context&, const CCMessage::IMessage& msg) {
		if (dynamic_cast<const StopHeartbeat*>(&msg) != nullptr) return CMD_STOP;
		const auto* rsp = dynamic_cast<const CCMessage::HeartbeatMsg*>(&msg);
		if (rsp == nullptr || rsp->getMsgID() != MSG_HEARTBEAT_REPLY_ID) return CMD_CONTINUE;
		try {
			// The configured address is recorded, not the source of the reply packet.
			CCPeer::RemotePeerMgmt::heartbeatSeen(rsp->peerId(), mTo);
		} catch (const std::exception& e) {
			LogPrint(ERROR_LOG, "heartbeat: cannot record the peer: %s", e.what());
		} catch (...) {
			LogPrint(ERROR_LOG, "heartbeat: cannot record the peer");
		}
		return CMD_CONTINUE;
	}

	int HeartbeatCommand::onTimeout(CCWorker::Context& ctx, uint64_t) {
		return beat(ctx);   // the command has one timer
	}

	int HeartbeatCommand::onReplyTimeout(CCWorker::Context&, uint64_t) {
		return CMD_CONTINUE;   // the list expires the peer; the default would stop the command
	}

	int HeartbeatCommand::beat(CCWorker::Context& ctx) {
		// The next beat is armed before anything that can leave this function.
		uint64_t timer = 0;
		try {
			timer = ctx.startTimer(mOpt.intervalMs);
		} catch (...) {
		}
		if (timer == 0) {
			LogPrint(ERROR_LOG, "heartbeat: cannot arm the timer, heartbeat stops");
			return CMD_STOP;
		}
		try {
			// The result is ignored: the next beat tries again.
			ctx.sendRequest(std::make_unique<CCMessage::HeartbeatMsg>(MSG_HEARTBEAT_ID,
				CCPeer::LocalPeerMgmt::peerId()), mTo, mOpt.timeoutMs);
		} catch (const std::exception& e) {
			LogPrint(ERROR_LOG, "heartbeat: send failed: %s", e.what());
		} catch (...) {
			LogPrint(ERROR_LOG, "heartbeat: send failed");
		}
		return CMD_CONTINUE;
	}
}
