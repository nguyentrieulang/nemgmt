#ifndef GET_DEVICE_INFO_COMMAND_H_CCPLATFORM
#define GET_DEVICE_INFO_COMMAND_H_CCPLATFORM
#include <stdint.h>
#include <functional>
#include "ICommand.h"
#include "../peermgmt/IPeer.h"

namespace CCCommand {
	enum class DeviceInfoResult : uint8_t { Ok, Timeout, SendFailed, BadReply };
	struct DeviceInfo { uint32_t fwVersion = 0; };      // 0: the peer does not know or did not say

	// One question (getdeviceinfo), one answer, then CMD_STOP. The callback runs on the worker:
	// short, never blocks. It runs once, or not at all: when the command cannot be built (create()
	// returned a ref, but the worker could not construct or register it) or when the workers shut
	// down first.
	// The application must have registered the getdeviceinfo messages (registerPeerMessages(),
	// done by loadPeerMgmt()), or every answered question ends in BadReply: the reply is delivered
	// undecoded.
	class GetDeviceInfoCommand : public ICommand {
		public:
			using ResultCallback = std::function<void(DeviceInfoResult, const DeviceInfo&)>;
			GetDeviceInfoCommand(CCPeer::PeerPtr to, ResultCallback onResult, uint64_t timeoutMs = 2000);   // 0: default
			// Creates the command on a worker; it starts at once. false: not created.
			static bool create(CCPeer::PeerPtr to, ResultCallback onResult, uint64_t timeoutMs = 2000);
			int onStart       (CCWorker::Context& ctx, const CCMessage::IMessage* initial) override;
			int onMessage     (CCWorker::Context& ctx, const CCMessage::IMessage& msg) override;
			int onTimeout     (CCWorker::Context& ctx, uint64_t timerId) override;
			int onReplyTimeout(CCWorker::Context& ctx, uint64_t tid) override;

		private:
			int finish(DeviceInfoResult result, const DeviceInfo& info);

			const CCPeer::PeerPtr mTo;
			const ResultCallback  mOnResult;
			const uint64_t        mTimeoutMs;
	};
}

#endif
