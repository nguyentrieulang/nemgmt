#ifndef FIRMWARE_TYPES_H_CCPLATFORM
#define FIRMWARE_TYPES_H_CCPLATFORM
#include <stdint.h>
#include <atomic>
#include <memory>
#include "../message/FwMsgIds.h"

// Types shared by the firmware module and its callers. Nothing here knows the store.
namespace CCFirmware {
	enum class FwState : uint8_t { Idle, Receiving, Applying };
	enum class FwStoreResult : uint8_t { kOk = 0, kNoSpace, kIoError, kCrcMismatch, kCancelled };

	enum class FwAction : uint8_t {
		Reply,    // answer now with status (and block, session)
		Run,      // job is set: run the blocking part, then answer with its result
		Drop      // answer nothing, the peer sends again
	};

	struct FwImageInfo { uint32_t version = 0, length = 0, crc = 0; };

	class FirmwareMgmt;
	class FirmwareUpdateSession;

	// One use of the store. Whoever holds the job holds the right to use the store; a job that is
	// destroyed without having run gives the right back.
	class FwStoreJob {
		public:
			enum class Op    : uint8_t { Open, Write, Verify, Apply, Discard };
			enum class Stage : uint8_t { NotStarted, Running, Done };    // Apply only
			FwStoreJob() : mCancel(std::make_shared<std::atomic<bool>>(false)) {}
			~FwStoreJob();                           // may run on any thread
			FwStoreJob(const FwStoreJob&) = delete;
			FwStoreJob& operator=(const FwStoreJob&) = delete;
			// What the module decided when it issued the job. Callers can only read it.
			Op       op()      const { return mOp; }
			uint32_t length()  const { return mLength; }
			uint32_t crc()     const { return mCrc; }
			uint32_t version() const { return mVersion; }
			uint32_t offset()  const { return mOffset; }
			uint32_t len()     const { return mLen; }
			uint32_t block()   const { return mBlock; }
		private:
			friend class FirmwareUpdateSession;
			friend class FirmwareMgmt;               // reads mCancel only
			// written once, when issued; read-only afterwards
			Op       mOp = Op::Discard;
			uint32_t mLength = 0, mCrc = 0, mVersion = 0;
			uint32_t mOffset = 0, mLen = 0, mBlock = 0;
			std::shared_ptr<std::atomic<bool>> mCancel;      // one flag per job, read by verify
			// guarded by the session lock
			Stage    mStage = Stage::NotStarted;
			CCMessage::FwResult mResult = CCMessage::FwResult::ApplyFail;
			uint64_t mRightId = 0;                  // 0: holds nothing (any more)
			uint64_t mEpoch = 0;                    // session it belongs to
			bool     mIssued = false;               // set once, under the lock
			bool     mRestartTaken = false;
	};

	struct FwAnswer {
		FwAction action = FwAction::Drop;
		CCMessage::FwResult status = CCMessage::FwResult::Busy;
		uint32_t block   = 0;
		uint64_t session = 0;
		std::shared_ptr<FwStoreJob> job;    // with Run only
	};
}
#endif
