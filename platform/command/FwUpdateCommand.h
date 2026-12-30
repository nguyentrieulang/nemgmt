#ifndef FW_UPDATE_COMMAND_H_NEMGMT
#define FW_UPDATE_COMMAND_H_NEMGMT
#include <stdint.h>
#include <chrono>
#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "ICommand.h"
#include "../message/FwMsgIds.h"
#include "../peermgmt/IPeer.h"

// Client side of the firmware update, version 2: read the image, open a session, send the blocks
// and block 0, apply, wait, then ask the running version (getdeviceinfo).
namespace CCCommand {
	enum class FwOutcome : uint8_t {
		Success,          // the server reports the target version
		ImageError,       // the image file cannot be used
		VersionRefused,   // VersionInvalid: the server already runs this version or a newer one
		Rejected,         // DataInvalid (image too large, empty) or an unusable open reply
		ServerBusy,       // still Busy after busyRetries
		Unverified,       // apply done or unknown, the server reports no version: not a failure
		TransferFailed,   // the data phase failed
		ApplyFailed,      // the server refused the apply, or answered something unexpected
		VersionMismatch,  // apply ran, the server does not report the target version
		NoReply,          // no usable answer after every resend
		ResultTimeout,    // still ongoing after resultTimeoutMs
		SendFailed,       // a request could not be sent
		Cancelled,        // shutdown before the end
		Internal          // the command died (exception, cannot arm a timer), or the image
		                  // read cannot be queued
	};
	enum class FwStep : uint8_t { Load, Open, Data, Finish, Apply, Wait, Verify };

	struct FwReport {
		FwOutcome outcome = FwOutcome::Internal;
		FwStep step = FwStep::Load;              // where it ended
		bool hasResult = false;                  // false: no status was ever received
		CCMessage::FwResult result = CCMessage::FwResult::Busy;   // last status received
		uint32_t targetVersion = 0;
		uint32_t serverVersion = 0;              // from getdeviceinfo; 0 = unknown
	};
	const char* fwOutcomeName(FwOutcome o);      // "success", "image error", "version invalid", ...
	const char* fwStepName(FwStep s);            // "load", "open", "data", "finish", "apply", "wait", "verify"

	// A 0 time value means the default.
	struct FwUpdateOptions {
		uint64_t replyTimeoutMs   = 2000;
		uint64_t openTimeoutMs    = 15000;       // reply to FwUpdateRequest
		uint32_t busyRetries      = 3;           // FwUpdateReply Busy; 0 is allowed
		uint64_t busyRetryMs      = 2000;
		uint32_t maxResends       = 3;           // 4 sends in total; 0 is allowed
		// At most 2020. An application that lowers MessageRouter::setMaxMsgSize keeps
		// blockSize <= maxMsgSize() - 28 itself, or the first block ends in SendFailed.
		uint32_t blockSize        = 1024;
		uint64_t finishTimeoutMs  = 60000;       // reply to block 0
		uint64_t statusIntervalMs = 2000;
		uint64_t resultTimeoutMs  = 300000;
	};
	constexpr uint32_t kFwMaxRestarts    = 3;        // after UnknownSession in the data phase
	constexpr uint32_t kFwMaxStuckBlocks = 3;        // WrongBlock without progress, per session
	constexpr uint64_t kFwLoadTimeoutMs  = 60000;    // reading the image

	// Create it with FwUpdateCommand::create(server, path, version, options, onResult).
	// The application must have registered the firmware messages
	// (registerFwUpdateClient) and the getdeviceinfo messages (loadPeerMgmt).
	class FwUpdateCommand : public ICommand {
		public:
			// Runs at most once, on the worker: short, never blocks. Exactly once if the command was
			// built on the worker. Not run when create() returns an invalid ref, when shutdown comes
			// before the command starts, or when building the command throws.
			using ResultCallback = std::function<void(const FwReport&)>;
			FwUpdateCommand(CCPeer::PeerPtr server, std::string imagePath, uint32_t version,
			                FwUpdateOptions options, ResultCallback onResult);
			// Creates the command on a worker; it starts at once. false: not created.
			static bool create(CCPeer::PeerPtr server, std::string imagePath, uint32_t version,
			                   FwUpdateOptions options, ResultCallback onResult);
			~FwUpdateCommand() override;         // callback not called yet: calls it with Internal

			int  onStart       (CCWorker::Context& ctx, const CCMessage::IMessage* initial) override;
			int  onJobResult   (CCWorker::Context& ctx, uint64_t jobId, std::unique_ptr<CCWorker::JobResult> r) override;
			int  onJobTimeout  (CCWorker::Context& ctx, uint64_t jobId) override;
			int  onMessage     (CCWorker::Context& ctx, const CCMessage::IMessage& msg) override;
			int  onReplyTimeout(CCWorker::Context& ctx, uint64_t tid) override;
			int  onTimeout     (CCWorker::Context& ctx, uint64_t timerId) override;   // next status query or open retry
			void onShutdown    (CCWorker::Context& ctx) override;

		private:
			int sendStep(CCWorker::Context& ctx);          // builds and sends the request of mStep
			int lost(CCWorker::Context& ctx);              // timeout or unusable reply
			int goTo(CCWorker::Context& ctx, FwStep step); // mStep = step, mResends = 0, sendStep
			int arm(CCWorker::Context& ctx, uint64_t ms);  // the one timer of the command
			int wrongBlock(CCWorker::Context& ctx, uint32_t expected);
			void startWait();                              // mStep = Wait with a new deadline
			void received(CCMessage::FwResult result);
			int finish(CCWorker::Context& ctx, FwOutcome o);   // abort if needed, report, CMD_STOP
			void report(FwOutcome o);                      // calls mOnResult once, never throws

			const CCPeer::PeerPtr mTo;
			const std::string mPath;
			const uint32_t mVersion;
			FwUpdateOptions mOptions;
			ResultCallback mOnResult;
			std::shared_ptr<const std::vector<uint8_t>> mImage;
			uint32_t mCrc = 0;
			FwStep mStep = FwStep::Load;
			uint64_t mSession = 0;
			uint32_t mBlock = 1;          // block being sent
			uint32_t mBlockCount = 0;     // N
			uint64_t mHighBlock = 1;      // furthest position seen; N + 1 = end block
			uint32_t mStuck = 0, mResends = 0, mRestarts = 0, mBusy = 0, mReapply = 0;
			uint64_t mJob = 0;            // the image read
			uint64_t mTid = 0;            // the request waiting for a reply, 0: none
			uint64_t mTimer = 0;          // the pending timer, 0: none
			bool mClassWarned = false;    // a reply of the wrong class was logged
			FwReport mReport;
			std::chrono::steady_clock::time_point mOpenedAt{}, mWaitDeadline{};
	};
}

#endif
