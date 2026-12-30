#ifndef READ_FLASH_ID_COMMAND_H_CCPLATFORM
#define READ_FLASH_ID_COMMAND_H_CCPLATFORM
#include <functional>
#include "ICommand.h"
#include "../peermgmt/IPeer.h"
#include "DeviceCommandTypes.h"

namespace CCCommand {
	struct FlashId { uint16_t mfgId = 0, memType = 0, memCapacity = 0; };

	// Sends READ_S25FL064L_ID and reports the outcome once through the callback, on the worker thread.
	// FlashId is filled only when the result is Ok. The callback must be short and must not block.
	// If the system shuts down before the reply, the callback is not called.
	class ReadFlashIdCommand : public ICommand {
		public:
			using ResultCallback = std::function<void(DeviceResult, const FlashId&)>;
			ReadFlashIdCommand(CCPeer::PeerPtr to, ResultCallback onResult, uint64_t timeoutMs = kDevTimeoutDefaultMs);
			// Creates the command on a worker; it starts at once. false: not created.
			static bool create(CCPeer::PeerPtr to, ResultCallback onResult, uint64_t timeoutMs = kDevTimeoutDefaultMs);
			int onStart        (CCWorker::Context& ctx, const CCMessage::IMessage* initial) override;
			int onMessage      (CCWorker::Context& ctx, const CCMessage::IMessage& msg) override;
			int onTimeout      (CCWorker::Context& ctx, uint64_t timerId) override;       // CMD_STOP
			int onReplyTimeout (CCWorker::Context& ctx, uint64_t tid) override;
		private:
			int finish(DeviceResult r, const FlashId& id = FlashId());
			CCPeer::PeerPtr mTo;
			ResultCallback mOnResult;
			uint64_t mTimeoutMs;
	};
}
#endif
