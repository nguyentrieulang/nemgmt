#ifndef DEVICE_REQUEST_COMMAND_H_NEMGMT
#define DEVICE_REQUEST_COMMAND_H_NEMGMT
#include <stdint.h>
#include <functional>
#include <memory>
#include "ICommand.h"
#include "DeviceCommandTypes.h"
#include "../peermgmt/IPeer.h"
#include "../message/DeviceReply.h"
#include "../message/DeviceRequest.h"

namespace CCCommand {
	// Sends one DeviceRequest and reports exactly one outcome on the worker thread, then stops.
	// reply: non-null only when the result is Ok; valid during the callback only.
	// SendFailed: not sent, or an exception while building or sending: the request may still have
	// gone out. A command destroyed before onStart/onShutdown ran (queue full, dropped at
	// shutdown) reports nothing: the owner of the callback sees it being destroyed.
	class DeviceRequestCommand : public ICommand {
		public:
			// Runs on the worker, once. Null or an invalid request: InvalidArgument.
			using RequestFactory = std::function<std::unique_ptr<CCMessage::DeviceRequest>()>;
			// Runs on the worker: short, never blocks. An exception it throws is caught and logged.
			using ResultCallback = std::function<void(DeviceResult, const CCMessage::DeviceReply*)>;

			// timeoutMs: 0 expires at once, there is no default.
			DeviceRequestCommand(CCPeer::PeerPtr to, RequestFactory make, ResultCallback onResult,
			                     uint64_t timeoutMs);
			// Creates the command on a worker. false: not created, the callback never runs.
			// timeoutMs: 0 expires at once, there is no default.
			static bool create(CCPeer::PeerPtr to, RequestFactory make, ResultCallback onResult,
			                   uint64_t timeoutMs);
			int  onStart       (CCWorker::Context& ctx, const CCMessage::IMessage* initial) override;
			int  onMessage     (CCWorker::Context& ctx, const CCMessage::IMessage& msg) override;
			int  onTimeout     (CCWorker::Context& ctx, uint64_t timerId) override;
			int  onReplyTimeout(CCWorker::Context& ctx, uint64_t tid) override;
			void onShutdown    (CCWorker::Context& ctx) override;

		private:
			// Runs the callback at most once. Never throws. Always returns CMD_STOP.
			int finish(DeviceResult r, const CCMessage::DeviceReply* reply);

			const CCPeer::PeerPtr mTo;
			const RequestFactory mMake;
			ResultCallback mOnResult;
			const uint64_t mTimeoutMs;
			uint16_t mReplyId = 0;   // reply MsgID that matches the request sent
	};
}
#endif
