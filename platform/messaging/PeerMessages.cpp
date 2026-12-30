#include "PeerMessages.h"

#include <memory>
#include <utility>

#include "MessageRouter.h"
#include "../command/GetDeviceInfoResponderCommand.h"
#include "../message/GetDeviceInfoReply.h"
#include "../message/GetDeviceInfoRequest.h"
#include "../message/HeartbeatMsg.h"
#include "../peermgmt/LocalPeerMgmt.h"
#include "../peermgmt/RemotePeerMgmt.h"

namespace CCMessaging {
	static_assert(CCMessage::GetDeviceInfoReply::kMaxSize <= MessageRouter::kMaxMsgSize,
	              "a getdeviceinfo reply must fit in one router message");

	namespace {
		// Runs on the receive thread. An exception (bad_alloc from heartbeatSeen) is caught by the
		// function try block of MessageRouter::onReceive: the packet is dropped, counted and logged.
		void answerHeartbeat(std::unique_ptr<CCMessage::IMessage> msg, CCPeer::PeerPtr from) {
			const auto* req = dynamic_cast<const CCMessage::HeartbeatMsg*>(msg.get());
			if (req == nullptr) return;
			const uint32_t self = CCPeer::LocalPeerMgmt::peerId();
			if (self == 0) return;   // never reply with peer_id 0
			// An unusable address (FIFO sender without a path, UDP port 0).
			if (!from || !from->sendable()) return;
			// A full list still answers; a stopped or unloaded module does not.
			if (CCPeer::RemotePeerMgmt::heartbeatSeen(req->peerId(), from) == CCPeer::SeenResult::Ignored) return;
			CCMessage::HeartbeatMsg rsp(MSG_HEARTBEAT_REPLY_ID, self);
			rsp.setTID(req->getTID());
			MessageRouter::send(*from, rsp);
		}
	}

	void registerPeerMessages() {
		MessageRouter::registerMessage(MSG_HEARTBEAT_ID, [] {
			return std::make_unique<CCMessage::HeartbeatMsg>(MSG_HEARTBEAT_ID);
		});
		MessageRouter::registerMessage(MSG_HEARTBEAT_REPLY_ID, [] {
			return std::make_unique<CCMessage::HeartbeatMsg>(MSG_HEARTBEAT_REPLY_ID);
		});
		MessageRouter::registerMessage(MSG_GET_DEVICE_INFO_ID, [] {
			return std::make_unique<CCMessage::GetDeviceInfoRequest>();
		});
		MessageRouter::registerMessage(MSG_GET_DEVICE_INFO_REPLY_ID, [] {
			return std::make_unique<CCMessage::GetDeviceInfoReply>();
		});
	}

	bool registerPeerResponders() {
		registerPeerMessages();
		// The router cannot remove a handler: both stay silent once LocalPeerMgmt is unloaded.
		// The heartbeat handler goes last.
		return MessageRouter::registerCommand<CCCommand::GetDeviceInfoResponderCommand>(MSG_GET_DEVICE_INFO_ID)
			&& MessageRouter::registerHandler(MSG_HEARTBEAT_ID, answerHeartbeat);
	}
}
