#ifndef FW_RESPONDER_COMMANDS_H_CCPLATFORM
#define FW_RESPONDER_COMMANDS_H_CCPLATFORM
#include <stddef.h>
#include <stdint.h>
#include <memory>
#include <vector>
#include "ICommand.h"
#include "../firmwaremgmt/FirmwareTypes.h"
#include "../peermgmt/RemotePeerMgmt.h"
#include "../worker/JobResult.h"

// Server side of the firmware update: one command per request. They only do what FirmwareMgmt
// answers: no state of their own about the session, no access to the store.
namespace CCCommand {
	// What a blocking job of these commands returns.
	struct FwAnswerResult : CCWorker::JobResult {
		CCFirmware::FwAnswer answer;
	};

	constexpr uint64_t kFwOpenJobMs   = 10000;
	constexpr uint64_t kFwWriteJobMs  = 10000;      // the client waits 4 x 2 s
	constexpr uint64_t kFwVerifyJobMs = 300000;     // the client waits 4 x 60 s
	constexpr uint64_t kFwApplyJobMs  = 86400000;   // the apply command has to send the notify
	constexpr uint64_t kFwApplyPollMs = 2000;       // ask again: the JobResult may be dropped
	constexpr uint64_t kFwNotifyGapMs = 10;         // between two batches
	constexpr size_t   kFwNotifyBatch = 32;

	// FwUpdateRequest. No reply if the module drops the request or the job does not end in time.
	class FwUpdateOpenCommand final : public ICommand {
		public:
			int onStart     (CCWorker::Context& ctx, const CCMessage::IMessage* initial) override;
			int onMessage   (CCWorker::Context& ctx, const CCMessage::IMessage& msg) override;
			int onTimeout   (CCWorker::Context& ctx, uint64_t timerId) override;
			int onJobResult (CCWorker::Context& ctx, uint64_t jobId, std::unique_ptr<CCWorker::JobResult> result) override;
			int onJobTimeout(CCWorker::Context& ctx, uint64_t jobId) override;
	};

	// FwDataRequest: one block, or block 0 that checks the whole image.
	class FwDataCommand final : public ICommand {
		public:
			int onStart     (CCWorker::Context& ctx, const CCMessage::IMessage* initial) override;
			int onMessage   (CCWorker::Context& ctx, const CCMessage::IMessage& msg) override;
			int onTimeout   (CCWorker::Context& ctx, uint64_t timerId) override;
			int onJobResult (CCWorker::Context& ctx, uint64_t jobId, std::unique_ptr<CCWorker::JobResult> result) override;
			int onJobTimeout(CCWorker::Context& ctx, uint64_t jobId) override;
	};

	// FwUpdateApply: queues the apply job, answers, then sends the notify to every online peer.
	class FwApplyCommand final : public ICommand {
		public:
			FwApplyCommand() = default;
			~FwApplyCommand() override;
			int onStart     (CCWorker::Context& ctx, const CCMessage::IMessage* initial) override;
			int onMessage   (CCWorker::Context& ctx, const CCMessage::IMessage& msg) override;
			int onTimeout   (CCWorker::Context& ctx, uint64_t timerId) override;
			int onJobResult (CCWorker::Context& ctx, uint64_t jobId, std::unique_ptr<CCWorker::JobResult> result) override;
			int onJobTimeout(CCWorker::Context& ctx, uint64_t jobId) override;
			void onShutdown (CCWorker::Context& ctx) override;
		private:
			int notifyIfDone(CCWorker::Context& ctx, bool jobEnded);
			void beginNotify(CCMessage::FwResult result);
			void sendNext(CCWorker::Context& ctx, size_t count);
			int sendBatch(CCWorker::Context& ctx);
			void finish();

			std::shared_ptr<CCFirmware::FwStoreJob> mJob;
			uint64_t mPollTimer = 0, mBatchTimer = 0;
			std::vector<CCPeer::RemotePeer> mPeers;
			size_t mNext = 0, mFailed = 0;
			CCMessage::FwResult mResult = CCMessage::FwResult::ApplyFail;
			bool mNotifying = false;
	};

	// FwUpdateStatus.
	class FwStatusCommand final : public ICommand {
		public:
			int onStart  (CCWorker::Context& ctx, const CCMessage::IMessage* initial) override;   // CMD_STOP
			int onMessage(CCWorker::Context& ctx, const CCMessage::IMessage& msg) override;
			int onTimeout(CCWorker::Context& ctx, uint64_t timerId) override;
	};

	// FwUpdateAbort.
	class FwAbortCommand final : public ICommand {
		public:
			int onStart  (CCWorker::Context& ctx, const CCMessage::IMessage* initial) override;   // CMD_STOP
			int onMessage(CCWorker::Context& ctx, const CCMessage::IMessage& msg) override;
			int onTimeout(CCWorker::Context& ctx, uint64_t timerId) override;
	};
}
#endif
