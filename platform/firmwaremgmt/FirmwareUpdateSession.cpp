#include "FirmwareUpdateSession.h"

#include <algorithm>

#include "../log/ILog.h"
#include "../message/FwVersion.h"

using CCLock::LockFactory;
using CCLock::LockGuard;
using CCMessage::FwResult;

namespace CCFirmware {
	namespace {
		constexpr std::chrono::seconds kRefusalLogGap{5};

		FwAnswer reply(FwResult status, uint32_t block = 0, uint64_t session = 0) {
			FwAnswer a;
			a.action = FwAction::Reply;
			a.status = status;
			a.block = block;
			a.session = session;
			return a;
		}
	}

	FirmwareUpdateSession::FirmwareUpdateSession()
		: mLock(LockFactory::createLock(STD_MUTEX_LOCK)),
		  mCond(LockFactory::createCondition()) {}

	FirmwareUpdateSession& FirmwareUpdateSession::instance() {
		// Never destroyed: a job released while the process exits must still find it.
		static FirmwareUpdateSession* const session = new FirmwareUpdateSession();
		return *session;
	}

	void FirmwareUpdateSession::start(uint32_t running, uint32_t maxImageSize, uint64_t sessionMs) {
		LockGuard guard(*mLock);
		mRunning = running;
		mMaxImageSize = maxImageSize;
		mSessionTimeout = std::chrono::milliseconds(sessionMs);
		mAccepting = true;
	}

	void FirmwareUpdateSession::stop() {
		LockGuard guard(*mLock);
		mAccepting = false;
		if (mCancel) mCancel->store(true);
		mCond->notifyAll();
	}

	void FirmwareUpdateSession::reset() {
		Dropped dropped;
		LockGuard guard(*mLock);
		mAccepting = false;
		closeLocked(dropped);
		mRunning = 0;
		mMaxImageSize = 0;
		mVersion = mLength = mCrc = 0;
		mNextBlock = 1;
		mReceived = 0;
		mHolder = 0;
		mDiscardSession = 0;
		mLastRefusalLog = std::chrono::steady_clock::time_point();
		mLastOpenFailureLog = std::chrono::steady_clock::time_point();
		mCond->notifyAll();
	}

	// ---- helpers, lock held ----

	bool FirmwareUpdateSession::inSessionLocked(uint64_t session, const CCPeer::PeerPtr& from) const {
		return mState != FwState::Idle && session == mSession && from && mOwner
			&& mOwner->sameAddress(*from);
	}

	void FirmwareUpdateSession::issueLocked(FwStoreJob& job, FwStoreJob::Op op) {
		job.mOp = op;
		job.mRightId = mHolder = ++mRightSeq;
		job.mEpoch = mEpoch;
		job.mIssued = true;
	}

	void FirmwareUpdateSession::releaseLocked(FwStoreJob& job) {
		if (job.mRightId != 0 && job.mRightId == mHolder) {
			mHolder = 0;
			// The cleaner may have been waiting for the store.
			if (mDiscardSession != 0
					|| (mState == FwState::Receiving && expiredLocked(std::chrono::steady_clock::now())))
				mCond->notifyAll();
		}
		job.mRightId = 0;
	}

	bool FirmwareUpdateSession::expiredLocked(std::chrono::steady_clock::time_point now) const {
		return now - mOpenedAt >= mSessionTimeout;          // only used in Receiving
	}

	void FirmwareUpdateSession::closeLocked(Dropped& out) {
		mState = FwState::Idle;
		++mEpoch;
		mSession = 0;
		mOpening = false;
		mImageComplete = false;
		if (mCancel) mCancel->store(true);
		out.cancel = std::move(mCancel);
		out.owner = std::move(mOwner);
	}

	// ---- workers ----

	FwAnswer FirmwareUpdateSession::acceptOpen(const FwImageInfo& info, const CCPeer::PeerPtr& from,
			uint64_t newSession) {
		auto job = std::make_shared<FwStoreJob>();
		Dropped dropped;
		FwAnswer answer;
		bool logRefusal = false;
		uint32_t running = 0;
		{
			LockGuard guard(*mLock);
			if (!mAccepting || !from || !from->sendable()) return answer;
			const auto now = std::chrono::steady_clock::now();
			bool expired = mState == FwState::Receiving && expiredLocked(now);
			if (expired && mHolder == 0) {
				mDiscardSession = mSession;
				closeLocked(dropped);
				mCond->notifyAll();
				expired = false;
			}

			const bool repeat = (mOpening || mState != FwState::Idle) && mOwner && mOwner->sameAddress(*from)
				&& info.version == mVersion && info.length == mLength && info.crc == mCrc;
			if (repeat && mOpening) return answer;                  // the answer follows the open

			// An expired session is never answered Ok, even while its last block is being written.
			if (repeat && !expired && mState == FwState::Receiving && mReceived == 0) {
				return reply(FwResult::Ok, 0, mSession);
			}
			if (mState != FwState::Idle || mOpening || mHolder != 0) {
				answer = reply(FwResult::Busy);
			} else if (info.length == 0 || info.length > mMaxImageSize) {
				answer = reply(FwResult::DataInvalid);
			} else if (info.version <= mRunning) {
				answer = reply(FwResult::VersionInvalid);
			} else {
				mSession = newSession;
				mOwner = from;                                      // null while Idle: nothing is destroyed
				mVersion = info.version;
				mLength = info.length;
				mCrc = info.crc;
				mOpening = true;
				issueLocked(*job, FwStoreJob::Op::Open);
				job->mVersion = info.version;
				job->mLength = info.length;
				job->mCrc = info.crc;
				answer.action = FwAction::Run;
				answer.job = job;
				return answer;
			}
			running = mRunning;
			if (now - mLastRefusalLog >= kRefusalLogGap) {
				mLastRefusalLog = now;
				logRefusal = true;
			}
		}
		if (logRefusal) {
			LogPrint(WARN_LOG, "firmware update: open refused: %s (version %s, running %s, length %u)",
				CCMessage::fwResultName(answer.status), CCMessage::formatFwVersion(info.version).c_str(),
				CCMessage::formatFwVersion(running).c_str(), static_cast<unsigned>(info.length));
		}
		return answer;
	}

	FwAnswer FirmwareUpdateSession::acceptBlock(uint64_t session, const CCPeer::PeerPtr& from,
			uint32_t block, uint16_t declaredLen, size_t len) {
		auto job = std::make_shared<FwStoreJob>();
		Dropped dropped;
		FwAnswer answer;
		LockGuard guard(*mLock);
		if (!mAccepting) return answer;
		if (!inSessionLocked(session, from)) return reply(FwResult::UnknownSession);
		if (mState == FwState::Receiving) {
			if (expiredLocked(std::chrono::steady_clock::now())) {
				if (mHolder != 0) return answer;
				mDiscardSession = mSession;
				closeLocked(dropped);
				mCond->notifyAll();
				return reply(FwResult::UnknownSession);
			}
			if (mHolder != 0) return answer;                        // the store is busy: Drop
		}
		if (declaredLen != len || (block != 0 && declaredLen == 0) || (block == 0 && declaredLen != 0))
			return reply(FwResult::DataInvalid, mNextBlock);
		if (block != mNextBlock) return reply(FwResult::WrongBlock, mNextBlock);

		if (mNextBlock == 0) {
			if (mImageComplete || mState == FwState::Applying) return reply(FwResult::Ok);
			issueLocked(*job, FwStoreJob::Op::Verify);
			job->mLength = mLength;
			job->mCrc = mCrc;
			mCancel = job->mCancel;                                  // null before: nothing is destroyed
		} else {
			if (len > mLength - mReceived) return reply(FwResult::DataInvalid, mNextBlock);
			issueLocked(*job, FwStoreJob::Op::Write);
			job->mOffset = mReceived;
			job->mLen = static_cast<uint32_t>(len);
			job->mBlock = block;
		}
		answer.action = FwAction::Run;
		answer.job = job;
		return answer;
	}

	FwAnswer FirmwareUpdateSession::acceptApply(uint64_t session, const CCPeer::PeerPtr& from) {
		auto job = std::make_shared<FwStoreJob>();
		Dropped dropped;
		FwAnswer answer;
		LockGuard guard(*mLock);
		if (!mAccepting) return answer;
		if (!inSessionLocked(session, from)) return reply(FwResult::UnknownSession);
		if (mState == FwState::Receiving && expiredLocked(std::chrono::steady_clock::now())) {
			if (mHolder != 0) return answer;
			mDiscardSession = mSession;
			closeLocked(dropped);
			mCond->notifyAll();
			return reply(FwResult::UnknownSession);
		}
		if (mState == FwState::Applying) return reply(FwResult::Ongoing);
		if (mHolder != 0) return answer;
		if (!mImageComplete) return reply(FwResult::UnfinishImage);
		issueLocked(*job, FwStoreJob::Op::Apply);
		job->mVersion = mVersion;
		mState = FwState::Applying;
		answer.action = FwAction::Run;
		answer.job = job;
		return answer;
	}

	FwResult FirmwareUpdateSession::status(uint64_t session, const CCPeer::PeerPtr& from) {
		LockGuard guard(*mLock);
		if (!inSessionLocked(session, from)) return FwResult::Idle;
		return mState == FwState::Applying ? FwResult::Ongoing : FwResult::Receiving;
	}

	FwResult FirmwareUpdateSession::abort(uint64_t session, const CCPeer::PeerPtr& from) {
		Dropped dropped;
		LockGuard guard(*mLock);
		if (!inSessionLocked(session, from)) return FwResult::UnknownSession;
		if (mState == FwState::Applying) return FwResult::Ongoing;
		mDiscardSession = mSession;
		closeLocked(dropped);
		mCond->notifyAll();
		return FwResult::Ok;
	}

	bool FirmwareUpdateSession::applyResult(const FwStoreJob& job, FwResult& out) {
		LockGuard guard(*mLock);
		if (job.mStage != FwStoreJob::Stage::Done) return false;
		out = job.mResult;
		return true;
	}

	bool FirmwareUpdateSession::takeRestart(FwStoreJob& job) {
		LockGuard guard(*mLock);
		if (job.mStage != FwStoreJob::Stage::Done || job.mResult != FwResult::Ok
				|| !mAccepting || job.mRestartTaken)
			return false;
		job.mRestartTaken = true;
		return true;
	}

	// ---- pool ----

	FwAnswer FirmwareUpdateSession::openDone(FwStoreJob& job, FwStoreResult r) {
		Dropped dropped;
		FwAnswer answer;
		bool logFailure = false;
		{
			LockGuard guard(*mLock);
			const bool current = job.mEpoch == mEpoch && mOpening;
			if (!mAccepting || !current || r != FwStoreResult::kOk) {
				if (current) {
					mOpening = false;
					mSession = 0;
					dropped.owner = std::move(mOwner);
				}
				releaseLocked(job);
				if (!mAccepting || !current) return answer;
				answer = reply(FwResult::WriteFail);
				const auto now = std::chrono::steady_clock::now();
				if (now - mLastOpenFailureLog >= kRefusalLogGap) {
					mLastOpenFailureLog = now;
					logFailure = true;
				}
			} else {
				mOpening = false;
				mState = FwState::Receiving;
				mNextBlock = 1;
				mReceived = 0;
				mImageComplete = false;
				mOpenedAt = std::chrono::steady_clock::now();
				mDiscardSession = 0;                    // begin() has dropped the old image already
				releaseLocked(job);
				return reply(FwResult::Ok, 0, mSession);
			}
		}
		if (logFailure) {
			LogPrint(WARN_LOG, "firmware update: open refused: the store cannot take %u bytes (result %u)",
				static_cast<unsigned>(job.length()), static_cast<unsigned>(r));
		}
		return answer;
	}

	FwAnswer FirmwareUpdateSession::writeDone(FwStoreJob& job, FwStoreResult r) {
		Dropped dropped;
		FwAnswer answer;
		LockGuard guard(*mLock);
		if (!mAccepting) {
			releaseLocked(job);
			return answer;
		}
		if (job.mEpoch != mEpoch) {
			releaseLocked(job);
			return reply(FwResult::UnknownSession);
		}
		if (r != FwStoreResult::kOk) {
			closeLocked(dropped);                       // the caller has removed the image
			releaseLocked(job);
			return reply(FwResult::WriteFail, job.block());
		}
		mReceived = job.offset() + job.len();
		mNextBlock = mReceived >= mLength ? 0 : mNextBlock + 1;
		releaseLocked(job);
		return reply(FwResult::Ok, job.block());
	}

	FwAnswer FirmwareUpdateSession::verifyDone(FwStoreJob& job, FwStoreResult r) {
		Dropped dropped;
		FwAnswer answer;
		LockGuard guard(*mLock);
		if (!mAccepting) {
			releaseLocked(job);
			return answer;
		}
		if (job.mEpoch != mEpoch) {
			releaseLocked(job);
			return reply(FwResult::UnknownSession);
		}
		dropped.cancel = std::move(mCancel);
		if (r == FwStoreResult::kOk) {
			mImageComplete = true;
			answer = reply(FwResult::Ok);
		} else if (r != FwStoreResult::kCancelled) {
			closeLocked(dropped);                       // the caller has removed the image
			answer = reply(r == FwStoreResult::kCrcMismatch ? FwResult::CrcMismatch : FwResult::WriteFail);
		}
		releaseLocked(job);
		return answer;
	}

	bool FirmwareUpdateSession::applyStarted(FwStoreJob& job) {
		Dropped dropped;
		LockGuard guard(*mLock);
		if (mAccepting && job.mEpoch == mEpoch) {
			job.mStage = FwStoreJob::Stage::Running;
			return true;
		}
		job.mStage = FwStoreJob::Stage::Done;
		job.mResult = FwResult::ApplyFail;
		if (job.mEpoch == mEpoch) closeLocked(dropped);
		releaseLocked(job);
		return false;
	}

	void FirmwareUpdateSession::applyDone(FwStoreJob& job, bool ok) {
		Dropped dropped;
		LockGuard guard(*mLock);
		job.mStage = FwStoreJob::Stage::Done;
		job.mResult = ok ? FwResult::Ok : FwResult::ApplyFail;
		if (ok) mRunning = job.version();
		if (job.mEpoch == mEpoch) closeLocked(dropped);
		releaseLocked(job);
	}

	// ---- cleaner ----

	FwCleanup FirmwareUpdateSession::waitForCleanup(std::chrono::milliseconds period) {
		FwCleanup out;
		{
			LockGuard guard(*mLock);
			if (!mAccepting) {              // before the allocation: stopping must not depend on it
				out.stop = true;
				return out;
			}
		}
		auto job = std::make_shared<FwStoreJob>();
		Dropped dropped;
		LockGuard guard(*mLock);
		for (;;) {
			if (!mAccepting) {
				out.stop = true;
				return out;
			}
			const auto now = std::chrono::steady_clock::now();
			if (mState == FwState::Receiving && mHolder == 0 && expiredLocked(now)) {
				mDiscardSession = mSession;
				closeLocked(dropped);
				out.expired = true;
			}
			if (mDiscardSession != 0 && mHolder == 0) {
				issueLocked(*job, FwStoreJob::Op::Discard);
				mDiscardSession = 0;
				out.discard = job;
				return out;
			}
			if (out.expired) return out;
			// Wake at the session limit too. Not once it has passed: then the store is busy, and its
			// release wakes this thread.
			auto until = now + period;
			if (mState == FwState::Receiving && !expiredLocked(now))
				until = std::min(until, mOpenedAt + mSessionTimeout);
			mCond->waitUntil(*mLock, until);
		}
	}

	void FirmwareUpdateSession::backOff(std::chrono::milliseconds time) {
		LockGuard guard(*mLock);
		const auto until = std::chrono::steady_clock::now() + time;
		while (mAccepting && std::chrono::steady_clock::now() < until) mCond->waitUntil(*mLock, until);
	}

	// ---- any thread ----

	uint32_t FirmwareUpdateSession::runningVersion() {
		LockGuard guard(*mLock);
		return mRunning;
	}

	void FirmwareUpdateSession::jobDestroyed(FwStoreJob& job) {
		Dropped dropped;
		LockGuard guard(*mLock);
		if (job.mRightId == 0 || job.mRightId != mHolder) return;
		const bool current = job.mEpoch == mEpoch;
		switch (job.op()) {
			case FwStoreJob::Op::Open:
				if (current && mOpening) {
					mOpening = false;
					mSession = 0;
					dropped.owner = std::move(mOwner);
				}
				break;
			case FwStoreJob::Op::Verify:
				if (current) dropped.cancel = std::move(mCancel);
				break;
			case FwStoreJob::Op::Apply:
				if (job.mStage == FwStoreJob::Stage::Running) return;    // keeps Applying
				if (job.mStage == FwStoreJob::Stage::NotStarted && current && mState == FwState::Applying)
					mState = FwState::Receiving;
				break;
			case FwStoreJob::Op::Write:
			case FwStoreJob::Op::Discard:
				break;
		}
		releaseLocked(job);
	}
}
