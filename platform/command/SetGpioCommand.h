#ifndef SET_GPIO_COMMAND_H_CCPLATFORM
#define SET_GPIO_COMMAND_H_CCPLATFORM
#include <functional>
#include "ICommand.h"
#include "../peermgmt/IPeer.h"
#include "DeviceCommandTypes.h"
#include "../message/GpioTiming.h"

namespace CCCommand {
	// Sends SET_GPIO and reports the outcome once through the callback, on the worker thread.
	// The callback must be short and must not block (DESIGN section 6-7).
	// If the system shuts down before the reply, the callback is not called.
	class SetGpioCommand : public ICommand {
		public:
			using ResultCallback = std::function<void(DeviceResult)>;
			SetGpioCommand(CCPeer::PeerPtr to, uint8_t index, CCMessage::GpioTiming timing, ResultCallback onResult,
			               uint64_t timeoutMs = kDevTimeoutDefaultMs);
			// Creates the command on a worker; it starts at once. false: not created.
			static bool create(CCPeer::PeerPtr to, uint8_t index, CCMessage::GpioTiming timing, ResultCallback onResult,
			                   uint64_t timeoutMs = kDevTimeoutDefaultMs);
			int onStart        (CCWorker::Context& ctx, const CCMessage::IMessage* initial) override;
			int onMessage      (CCWorker::Context& ctx, const CCMessage::IMessage& msg) override;
			int onTimeout      (CCWorker::Context& ctx, uint64_t timerId) override;       // CMD_STOP
			int onReplyTimeout (CCWorker::Context& ctx, uint64_t tid) override;
		private:
			int finish(DeviceResult r);   // calls the callback once (then mOnResult = nullptr), returns CMD_STOP
			CCPeer::PeerPtr mTo;
			uint8_t mIndex;
			CCMessage::GpioTiming mTiming;
			ResultCallback mOnResult;
			uint64_t mTimeoutMs;
	};
}
#endif
