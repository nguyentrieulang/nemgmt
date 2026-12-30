#ifndef FIRMWARE_UPDATE_SESSION_H_CCPLATFORM
#define FIRMWARE_UPDATE_SESSION_H_CCPLATFORM
#include <stddef.h>
#include <stdint.h>
#include <chrono>
#include <memory>
#include "../lock/ILock.h"
#include "../peermgmt/IPeer.h"
#include "FirmwareTypes.h"

namespace CCFirmware {
	struct FwCleanup {
		std::shared_ptr<FwStoreJob> discard;        // set: call store->discard(), then drop it
		bool expired = false;                       // a session was just closed (for the log)
		bool stop = false;
	};

	// The state and the rules of the one update session. Every function does its "check, then
	// change" in one hold of the single lock, which is a leaf: under it there is no store call, no
	// log, no allocation, and no PeerPtr, job or cancel flag is destroyed.
	class FirmwareUpdateSession {
		public:
			static FirmwareUpdateSession& instance();   // new'ed once, never destroyed
			// main thread
			void start(uint32_t running, uint32_t maxImageSize, uint64_t sessionMs);
			void stop();                             // no new work, cancel verify, wake the cleaner
			void reset();                            // initial state; the epoch keeps growing
			// workers
			FwAnswer acceptOpen (const FwImageInfo& info, const CCPeer::PeerPtr& from, uint64_t newSession);
			FwAnswer acceptBlock(uint64_t session, const CCPeer::PeerPtr& from, uint32_t block,
			                     uint16_t declaredLen, size_t len);
			FwAnswer acceptApply(uint64_t session, const CCPeer::PeerPtr& from);
			CCMessage::FwResult status(uint64_t session, const CCPeer::PeerPtr& from);
			CCMessage::FwResult abort (uint64_t session, const CCPeer::PeerPtr& from);
			bool applyResult(const FwStoreJob& job, CCMessage::FwResult& out);
			bool takeRestart(FwStoreJob& job);       // true at most once per job
			// pool
			FwAnswer openDone  (FwStoreJob& job, FwStoreResult r);
			FwAnswer writeDone (FwStoreJob& job, FwStoreResult r);
			FwAnswer verifyDone(FwStoreJob& job, FwStoreResult r);
			bool     applyStarted(FwStoreJob& job);  // false: stopped; the job is Done with ApplyFail
			void     applyDone(FwStoreJob& job, bool ok);
			// cleaner thread: sleeps until there is something to do
			FwCleanup waitForCleanup(std::chrono::milliseconds period);
			void backOff(std::chrono::milliseconds time);    // rest after a failure; stop() ends it
			// any thread
			uint32_t runningVersion();
			void jobDestroyed(FwStoreJob& job);
		private:
			// What a locked section took out, destroyed after the lock is released.
			struct Dropped { CCPeer::PeerPtr owner; std::shared_ptr<std::atomic<bool>> cancel; };

			FirmwareUpdateSession();
			bool inSessionLocked(uint64_t session, const CCPeer::PeerPtr& from) const;
			void issueLocked(FwStoreJob& job, FwStoreJob::Op op);
			void releaseLocked(FwStoreJob& job);     // only if the job still holds the right
			bool expiredLocked(std::chrono::steady_clock::time_point now) const;
			void closeLocked(Dropped& out);          // Idle, ++mEpoch, *mCancel = true

			std::unique_ptr<CCLock::ILock>      mLock;
			std::unique_ptr<CCLock::ICondition> mCond;       // wakes the cleaner

			bool     mAccepting = false;
			uint32_t mRunning = 0, mMaxImageSize = 0;
			std::chrono::milliseconds mSessionTimeout{300000};

			FwState  mState = FwState::Idle;
			uint64_t mSession = 0;                   // also set while the store is opening
			CCPeer::PeerPtr mOwner;
			uint32_t mVersion = 0, mLength = 0, mCrc = 0;
			uint32_t mNextBlock = 1;                 // 0 once all bytes are stored
			uint32_t mReceived = 0;
			bool     mImageComplete = false;         // CRC checked and equal
			std::chrono::steady_clock::time_point mOpenedAt;   // set by openDone

			uint64_t mHolder = 0;                    // 0: the store is free
			uint64_t mRightSeq = 0, mEpoch = 0;
			bool     mOpening = false;               // the holder is an Open job (state still Idle)
			uint64_t mDiscardSession = 0;            // session whose image must be removed
			std::shared_ptr<std::atomic<bool>> mCancel;      // flag of the running verify
			std::chrono::steady_clock::time_point mLastRefusalLog;
			std::chrono::steady_clock::time_point mLastOpenFailureLog;   // the store could not be opened
	};
}
#endif
