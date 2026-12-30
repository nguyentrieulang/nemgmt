#include "FirmwareMgmt.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <exception>
#include <utility>

#include "../log/ILog.h"
#include "../message/FwVersion.h"
#include "../peermgmt/LocalPeerMgmt.h"
#include "../thread/IThread.h"
#include "FirmwareUpdateSession.h"
#include "FwMgmtConfig.h"

using CCMessage::FwResult;

namespace CCFirmware {
	namespace {
		constexpr std::chrono::milliseconds kCleanerPeriod{10000};
		constexpr std::chrono::milliseconds kCleanerBackOff{1000};

		FirmwareUpdateSession& session() { return FirmwareUpdateSession::instance(); }

		// No store call lets an exception out of the module.
		template <class Call>
		FwStoreResult guarded(Call call) {
			try {
				return call();
			} catch (...) {
				return FwStoreResult::kIoError;
			}
		}

		void discardImage(IFirmwareStore& store) {
			if (guarded([&] { return store.discard(); }) != FwStoreResult::kOk)
				LogPrint(WARN_LOG, "firmware update: the store cannot remove the staged image");
		}

		struct FwCore {
			std::shared_ptr<IFirmwareStore>     store;
			std::function<uint32_t()>           random32;
			std::chrono::milliseconds           period = kCleanerPeriod;
			std::unique_ptr<CCThread::IThread>  cleaner;     // main thread only

			// An app that exits without Stop()/Reset() must not destroy a running thread.
			~FwCore() { stopCleaner(); }

			void stopCleaner() {
				if (!cleaner) return;
				session().stop();
				cleaner->join();                             // outside the lock
				cleaner.reset();
			}

			void cleanLoop() {
				for (;;) {
					try {
						FwCleanup work = session().waitForCleanup(period);
						if (work.stop) return;
						if (work.expired) LogPrint(INFO_LOG, "firmware update: session closed, timed out");
						if (work.discard) discardImage(*store);  // the job gives the right back
						continue;
					} catch (const std::exception& e) {
						LogPrint(ERROR_LOG, "firmware update: cleaner: %s", e.what());
					} catch (...) {
						LogPrint(ERROR_LOG, "firmware update: cleaner: unknown exception");
					}
					session().backOff(kCleanerBackOff);          // a lasting failure must not spin
				}
			}
		};

		void* cleanerMain(void* arg) {
			auto* thread = static_cast<CCThread::IThread*>(arg);
			// A raw pointer is enough: stopCleaner(), at the latest in the destructor, joins this thread.
			static_cast<FwCore*>(thread->getUsrData())->cleanLoop();
			return nullptr;
		}

		std::shared_ptr<FwCore> gCore;                       // accessed with std::atomic_load and friends
		std::atomic<uint32_t>   gRestartRequests{0};

		std::shared_ptr<FwCore> current() { return std::atomic_load(&gCore); }
	}

	FwStoreJob::~FwStoreJob() {
		if (mIssued) FirmwareMgmt::jobDestroyed(*this);
	}

	bool FirmwareMgmt::Init(FwMgmtConfig cfg) {
		if (current()) {
			LogPrint(ERROR_LOG, "firmware update: already initialised");
			return false;
		}
		if (!cfg.store || !cfg.random32) {
			LogPrint(ERROR_LOG, "firmware update: a store and random32 are required");
			return false;
		}
		const FwMgmtConfig defaults;
		if (cfg.maxImageSize == 0) cfg.maxImageSize = defaults.maxImageSize;
		if (cfg.sessionTimeoutMs == 0) cfg.sessionTimeoutMs = defaults.sessionTimeoutMs;
		try {
			auto core = std::make_shared<FwCore>();
			core->store = std::move(cfg.store);
			core->random32 = std::move(cfg.random32);
			core->period = std::min(kCleanerPeriod, std::chrono::milliseconds(cfg.sessionTimeoutMs));
			discardImage(*core->store);              // left over from the previous run
			const uint32_t running = core->store->runningVersion();
			std::unique_ptr<CCThread::IThread> cleaner(CCThread::ThreadFactory::createThread(
				STD_THREAD, cleanerMain, core.get(), nullptr, 0));
			if (!cleaner) {
				LogPrint(ERROR_LOG, "firmware update: no thread");
				return false;
			}
			session().start(running, cfg.maxImageSize, cfg.sessionTimeoutMs);
			try {
				cleaner->start();
			} catch (...) {
				session().reset();
				throw;
			}
			core->cleaner = std::move(cleaner);
			std::atomic_store(&gCore, core);
		} catch (const std::exception& e) {
			LogPrint(ERROR_LOG, "firmware update: init failed: %s", e.what());
			return false;
		} catch (...) {
			LogPrint(ERROR_LOG, "firmware update: init failed");
			return false;
		}
		return true;
	}

	void FirmwareMgmt::Stop() {
		auto core = current();
		if (core) core->stopCleaner();
	}

	void FirmwareMgmt::Reset() {
		Stop();
		session().reset();
		std::atomic_exchange(&gCore, std::shared_ptr<FwCore>());
		gRestartRequests.store(0);
	}

	bool FirmwareMgmt::initialised() { return current() != nullptr; }

	uint32_t FirmwareMgmt::runningVersion() { return session().runningVersion(); }

	uint32_t FirmwareMgmt::restartRequests() { return gRestartRequests.load(); }

	// ---- short calls ----

	FwAnswer FirmwareMgmt::acceptOpen(const FwImageInfo& info, const CCPeer::PeerPtr& from) {
		auto core = current();
		if (!core) return FwAnswer();
		uint64_t number = 0;
		try {
			const uint64_t high = core->random32();
			number = (high << 32) | core->random32();
		} catch (const std::exception& e) {
			LogPrint(ERROR_LOG, "firmware update: no random number: %s", e.what());
			return FwAnswer();
		} catch (...) {
			LogPrint(ERROR_LOG, "firmware update: no random number");
			return FwAnswer();
		}
		if (number == 0) number = 1;                 // 0 means "no session" on the wire
		return session().acceptOpen(info, from, number);
	}

	FwAnswer FirmwareMgmt::acceptBlock(uint64_t number, const CCPeer::PeerPtr& from, uint32_t block,
			uint16_t declaredLen, size_t len) {
		if (!current()) return FwAnswer();
		return session().acceptBlock(number, from, block, declaredLen, len);
	}

	FwAnswer FirmwareMgmt::acceptApply(uint64_t number, const CCPeer::PeerPtr& from) {
		if (!current()) return FwAnswer();
		return session().acceptApply(number, from);
	}

	FwResult FirmwareMgmt::status(uint64_t number, const CCPeer::PeerPtr& from) {
		return session().status(number, from);
	}

	FwResult FirmwareMgmt::abort(uint64_t number, const CCPeer::PeerPtr& from) {
		return session().abort(number, from);
	}

	bool FirmwareMgmt::applyResult(const std::shared_ptr<FwStoreJob>& job, FwResult& out) {
		return job && session().applyResult(*job, out);
	}

	void FirmwareMgmt::finishApply(const std::shared_ptr<FwStoreJob>& job) {
		if (job && session().takeRestart(*job)) restartDevice(job->version());
	}

	// ---- blocking calls ----

	FwAnswer FirmwareMgmt::open(FwStoreJob& job) {
		auto core = current();                       // keeps the store alive for the whole call
		if (!core || job.op() != FwStoreJob::Op::Open) return FwAnswer();
		IFirmwareStore& store = *core->store;
		const FwStoreResult r = guarded([&] { return store.begin(job.length()); });
		if (r != FwStoreResult::kOk) discardImage(store);      // the job still holds the right
		return session().openDone(job, r);
	}

	FwAnswer FirmwareMgmt::storeBlock(FwStoreJob& job, const std::vector<uint8_t>& data) {
		auto core = current();
		if (!core) return FwAnswer();
		IFirmwareStore& store = *core->store;
		if (job.op() == FwStoreJob::Op::Write) {
			// The bytes must be the ones acceptBlock counted.
			const FwStoreResult r = data.size() != job.len() ? FwStoreResult::kIoError
				: guarded([&] { return store.write(job.offset(), data.data(), data.size()); });
			if (r != FwStoreResult::kOk) discardImage(store);      // the job still holds the right
			return session().writeDone(job, r);
		}
		if (job.op() != FwStoreJob::Op::Verify) return FwAnswer();
		const FwStoreResult r = guarded([&] { return store.verify(job.length(), job.crc(), *job.mCancel); });
		if (r != FwStoreResult::kOk && r != FwStoreResult::kCancelled) discardImage(store);
		return session().verifyDone(job, r);
	}

	FwResult FirmwareMgmt::apply(FwStoreJob& job) {
		auto core = current();
		if (!core || job.op() != FwStoreJob::Op::Apply) return FwResult::ApplyFail;
		if (!session().applyStarted(job)) return FwResult::ApplyFail;   // stopped: the store is not touched

		// Every way out of here ends the Applying state.
		struct Done {
			FwStoreJob& job;
			bool ok;
			~Done() {
				try {
					session().applyDone(job, ok);
				} catch (...) {
				}
			}
		} done{job, false};

		const FwStoreResult r = guarded([&] { return core->store->apply(job.version()); });
		if (r == FwStoreResult::kOk) {
			done.ok = true;                              // the image is applied, whatever throws now
			try {
				// First, while still Applying: whoever sees Idle also sees the new version.
				CCPeer::LocalPeerMgmt::setFwVersion(job.version());
			} catch (...) {
				LogPrint(ERROR_LOG, "firmware update: the version of this peer is not updated");
			}
		} else {
			discardImage(*core->store);
		}
		return done.ok ? FwResult::Ok : FwResult::ApplyFail;
	}

	// ---- private ----

	void FirmwareMgmt::jobDestroyed(FwStoreJob& job) {
		try {
			session().jobDestroyed(job);
		} catch (...) {
		}
	}

	void FirmwareMgmt::restartDevice(uint32_t version) {
		// The one place to replace. It is called from a worker callback: a real restart may only set
		// a flag or wake the app; it must not throw or shut the system down here.
		++gRestartRequests;
		LogPrint(WARN_LOG, "firmware update: restart needed after applying version %s (not implemented)",
			CCMessage::formatFwVersion(version).c_str());
	}
}
