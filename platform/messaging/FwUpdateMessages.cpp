#include "FwUpdateMessages.h"

#include <exception>
#include <memory>
#include <utility>

#include "MessageRouter.h"
#include "../log/ILog.h"
#include "../message/FwMessages.h"

namespace CCMessaging {
	static_assert(CCMessage::kMsgHeaderSize + CCMessage::kFwDataFixedSize + CCMessage::kFwMaxBlockData
	              == MessageRouter::kMaxMsgSize, "the largest firmware message must fill the router limit");

	namespace {
		template <class T>
		void registerOne(uint16_t msgId) {
			MessageRouter::registerMessage(msgId, [] { return std::make_unique<T>(); });
		}
	}

	void registerFwMessages() {
		registerOne<CCMessage::FwUpdateRequest>(MSG_FW_UPDATE_ID);
		registerOne<CCMessage::FwUpdateReply>(MSG_FW_UPDATE_REPLY_ID);
		registerOne<CCMessage::FwDataRequest>(MSG_FW_DATA_ID);
		registerOne<CCMessage::FwDataReply>(MSG_FW_DATA_REPLY_ID);
		registerOne<CCMessage::FwUpdateApply>(MSG_FW_APPLY_ID);
		registerOne<CCMessage::FwUpdateApplyReply>(MSG_FW_APPLY_REPLY_ID);
		registerOne<CCMessage::FwUpdateStatus>(MSG_FW_STATUS_ID);
		registerOne<CCMessage::FwUpdateStatusReply>(MSG_FW_STATUS_REPLY_ID);
		registerOne<CCMessage::FwUpdateAbort>(MSG_FW_ABORT_ID);
		registerOne<CCMessage::FwUpdateAbortReply>(MSG_FW_ABORT_REPLY_ID);
		registerOne<CCMessage::FwUpdateApplyNotify>(MSG_FW_APPLY_NOTIFY_ID);
	}

	void registerFwUpdateClient(FwNotifyHandler onNotify) {
		registerFwMessages();
		MessageRouter::registerHandler(MSG_FW_APPLY_NOTIFY_ID,
			[onNotify = std::move(onNotify)](std::unique_ptr<CCMessage::IMessage> msg, CCPeer::PeerPtr) {
				const auto* notify = dynamic_cast<const CCMessage::FwUpdateApplyNotify*>(msg.get());
				if (notify == nullptr || !onNotify) return;
				try {
					onNotify(notify->status(), notify->version());
				} catch (const std::exception& e) {
					LogPrint(ERROR_LOG, "firmware update: the notify handler threw: %s", e.what());
				} catch (...) {
					LogPrint(ERROR_LOG, "firmware update: the notify handler threw");
				}
			});
	}
}
