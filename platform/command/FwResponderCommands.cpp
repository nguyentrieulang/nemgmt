#include "FwResponderCommands.h"

#include <chrono>
#include <exception>
#include <memory>
#include <string>
#include <utility>

#include "../firmwaremgmt/FirmwareMgmt.h"
#include "../lock/ILock.h"
#include "../log/ILog.h"
#include "../log/LogRateLimit.h"
#include "../message/FwMessages.h"
#include "../message/FwVersion.h"
#include "../message/MsgNames.h"
#include "../worker/Context.h"

using CCFirmware::FirmwareMgmt;
using CCFirmware::FwAction;
using CCFirmware::FwAnswer;
using CCMessage::FwResult;

namespace CCCommand {
	namespace {
		// A peer can provoke this, so it is limited. One limiter for the process.
		void logReplyNotSent() {
			static std::unique_ptr<CCLock::ILock> lock(CCLock::LockFactory::createLock(STD_MUTEX_LOCK));
			static CCLog::LogRateLimit limit;          // guarded by lock
			uint64_t dropped = 0;
			{
				CCLock::LockGuard guard(*lock);
				if (!limit.allow(std::chrono::steady_clock::now(), dropped)) return;
			}
			LogPrint(WARN_LOG, "firmware update: cannot send a reply (%llu more not logged)",
				static_cast<unsigned long long>(dropped));
		}

		// Message flow in the log: one INFO line per request received (rx) and per reply or notify
		// sent (tx), with the name of the message id. Data blocks: only the first (block 1) and the
		// last (block 0), none in between. A log that throws must not end the command.
		bool tracedBlock(uint32_t block) { return block <= 1; }

		template <class F> void trace(F&& line) noexcept {
			try { line(); } catch (...) {}
		}

		std::string peerText(const CCPeer::PeerPtr& peer) { return peer ? peer->info() : std::string("-"); }

		void traceStatus(uint16_t replyId, FwResult status) {
			trace([&] {
				LogPrint(INFO_LOG, "firmware update: tx %s: %s", CCMessage::msgIdName(replyId),
					CCMessage::fwResultName(status));
			});
		}

		void send(CCWorker::Context& ctx, std::unique_ptr<CCMessage::IIPBaseMessage> rsp) {
			if (!ctx.reply(std::move(rsp))) logReplyNotSent();
		}

		void sendOpen(CCWorker::Context& ctx, const FwAnswer& a) {
			auto rsp = std::make_unique<CCMessage::FwUpdateReply>();
			rsp->set(a.status, a.session);
			trace([&] {
				LogPrint(INFO_LOG, "firmware update: tx %s: %s, session %llx", CCMessage::msgIdName(MSG_FW_UPDATE_REPLY_ID),
					CCMessage::fwResultName(a.status), static_cast<unsigned long long>(a.session));
			});
			send(ctx, std::move(rsp));
		}

		void sendData(CCWorker::Context& ctx, const FwAnswer& a) {
			auto rsp = std::make_unique<CCMessage::FwDataReply>();
			rsp->set(a.status, a.block);
			if (tracedBlock(a.block)) {
				trace([&] {
					LogPrint(INFO_LOG, "firmware update: tx %s: %s, block %u", CCMessage::msgIdName(MSG_FW_DATA_REPLY_ID),
						CCMessage::fwResultName(a.status), a.block);
				});
			}
			send(ctx, std::move(rsp));
		}

		// The answer a finished job asks to send, or null.
		const FwAnswer* jobAnswer(const CCWorker::JobResult* result) {
			if (const auto* error = dynamic_cast<const CCWorker::JobError*>(result)) {
				LogPrint(ERROR_LOG, "firmware update: the job failed: %s", error->what.c_str());
				return nullptr;
			}
			const auto* done = dynamic_cast<const FwAnswerResult*>(result);
			if (done == nullptr || done->answer.action != FwAction::Reply) return nullptr;
			return &done->answer;
		}
	}

	// ---- FwUpdateRequest ----
	int FwUpdateOpenCommand::onStart(CCWorker::Context& ctx, const CCMessage::IMessage* initial) {
		const auto* req = dynamic_cast<const CCMessage::FwUpdateRequest*>(initial);
		if (req == nullptr) return CMD_STOP;
		CCFirmware::FwImageInfo info;
		info.version = req->version();
		info.length = req->length();
		info.crc = req->crc();
		trace([&] {
			LogPrint(INFO_LOG, "firmware update: rx %s from %s: version %s, length %u, crc 0x%08x",
				CCMessage::msgIdName(req->getMsgID()), peerText(ctx.requestPeer()).c_str(),
				CCMessage::formatFwVersion(info.version).c_str(), info.length, info.crc);
		});
		const FwAnswer a = FirmwareMgmt::acceptOpen(info, ctx.requestPeer());
		if (a.action == FwAction::Reply) sendOpen(ctx, a);
		if (a.action != FwAction::Run) return CMD_STOP;
		const uint64_t id = ctx.runBlocking([job = a.job] {
			auto r = std::make_unique<FwAnswerResult>();
			r->answer = FirmwareMgmt::open(*job);
			return std::unique_ptr<CCWorker::JobResult>(std::move(r));
		}, kFwOpenJobMs);
		return id != 0 ? CMD_CONTINUE : CMD_STOP;      // 0: job destroyed, the right is given back
	}

	int FwUpdateOpenCommand::onJobResult(CCWorker::Context& ctx, uint64_t, std::unique_ptr<CCWorker::JobResult> result) {
		if (const FwAnswer* a = jobAnswer(result.get())) sendOpen(ctx, *a);
		return CMD_STOP;
	}

	int FwUpdateOpenCommand::onJobTimeout(CCWorker::Context&, uint64_t) {
		LogPrint(WARN_LOG, "firmware update: the store takes too long to open, no reply");
		return CMD_STOP;
	}

	int FwUpdateOpenCommand::onMessage(CCWorker::Context&, const CCMessage::IMessage&) {
		return CMD_STOP;
	}

	int FwUpdateOpenCommand::onTimeout(CCWorker::Context&, uint64_t) {
		return CMD_STOP;
	}

	// ---- FwDataRequest ----
	int FwDataCommand::onStart(CCWorker::Context& ctx, const CCMessage::IMessage* initial) {
		const auto* req = dynamic_cast<const CCMessage::FwDataRequest*>(initial);
		if (req == nullptr) return CMD_STOP;
		if (tracedBlock(req->block())) {
			trace([&] {
				LogPrint(INFO_LOG, "firmware update: rx %s from %s: block %u, %zu bytes%s",
					CCMessage::msgIdName(req->getMsgID()), peerText(ctx.requestPeer()).c_str(), req->block(),
					req->data().size(), req->block() == 0 ? " (last block, verify)" : "");
			});
		}
		const FwAnswer a = FirmwareMgmt::acceptBlock(req->session(), ctx.requestPeer(), req->block(),
			req->declaredLength(), req->data().size());
		if (a.action == FwAction::Reply) sendData(ctx, a);
		if (a.action != FwAction::Run) return CMD_STOP;
		const uint64_t timeoutMs = req->block() == 0 ? kFwVerifyJobMs : kFwWriteJobMs;
		std::vector<uint8_t> data = req->data();       // copy: the message does not outlive this call
		const uint64_t id = ctx.runBlocking([job = a.job, data = std::move(data)] {
			auto r = std::make_unique<FwAnswerResult>();
			r->answer = FirmwareMgmt::storeBlock(*job, data);
			return std::unique_ptr<CCWorker::JobResult>(std::move(r));
		}, timeoutMs);
		return id != 0 ? CMD_CONTINUE : CMD_STOP;
	}

	int FwDataCommand::onJobResult(CCWorker::Context& ctx, uint64_t, std::unique_ptr<CCWorker::JobResult> result) {
		if (const FwAnswer* a = jobAnswer(result.get())) sendData(ctx, *a);
		return CMD_STOP;
	}

	int FwDataCommand::onJobTimeout(CCWorker::Context&, uint64_t) {
		LogPrint(WARN_LOG, "firmware update: the store job takes too long, no reply");
		return CMD_STOP;
	}

	int FwDataCommand::onMessage(CCWorker::Context&, const CCMessage::IMessage&) {
		return CMD_STOP;
	}

	int FwDataCommand::onTimeout(CCWorker::Context&, uint64_t) {
		return CMD_STOP;
	}

	// ---- FwUpdateApply ----
	FwApplyCommand::~FwApplyCommand() {
		finish();      // a callback that threw ends the command here
	}

	int FwApplyCommand::onStart(CCWorker::Context& ctx, const CCMessage::IMessage* initial) {
		const auto* req = dynamic_cast<const CCMessage::FwUpdateApply*>(initial);
		if (req == nullptr) return CMD_STOP;
		trace([&] {
			LogPrint(INFO_LOG, "firmware update: rx %s from %s: session %llx", CCMessage::msgIdName(req->getMsgID()),
				peerText(ctx.requestPeer()).c_str(), static_cast<unsigned long long>(req->session()));
		});
		const FwAnswer a = FirmwareMgmt::acceptApply(req->session(), ctx.requestPeer());
		if (a.action == FwAction::Reply) {
			auto rsp = std::make_unique<CCMessage::FwUpdateApplyReply>();
			rsp->setStatus(a.status);
			traceStatus(MSG_FW_APPLY_REPLY_ID, a.status);
			send(ctx, std::move(rsp));
		}
		if (a.action != FwAction::Run) return CMD_STOP;
		mJob = a.job;
		// Before the job: if this throws, nothing is queued and the client can send the request again.
		mPollTimer = ctx.startTimer(kFwApplyPollMs);
		// Queue the job first, answer after: Ok is only said for a job that is queued.
		// Known limit: runBlocking() arms the job deadline after the pool took the job. A throw there
		// ends the command while the job still runs: the image is applied, no notify and no restart.
		const uint64_t id = ctx.runBlocking([job = a.job] {
			FirmwareMgmt::apply(*job);                 // the result is read with applyResult()
			return std::unique_ptr<CCWorker::JobResult>();
		}, kFwApplyJobMs);
		if (id == 0) return CMD_STOP;                  // no reply; the module goes back to receiving
		bool answered = false;
		try {
			auto rsp = std::make_unique<CCMessage::FwUpdateApplyReply>();
			rsp->setStatus(FwResult::Ok);
			answered = ctx.reply(std::move(rsp));
			if (answered) traceStatus(MSG_FW_APPLY_REPLY_ID, FwResult::Ok);
		} catch (...) {
		}
		// The job is queued: this command still owes the notify and the restart.
		if (!answered) LogPrint(ERROR_LOG, "firmware update: cannot answer the apply request, applying anyway");
		return CMD_CONTINUE;
	}

	int FwApplyCommand::onJobResult(CCWorker::Context& ctx, uint64_t, std::unique_ptr<CCWorker::JobResult> result) {
		if (const auto* error = dynamic_cast<const CCWorker::JobError*>(result.get())) {
			LogPrint(ERROR_LOG, "firmware update: the apply job failed: %s", error->what.c_str());
		}
		if (mNotifying) return CMD_CONTINUE;           // late: the batches are already running
		return notifyIfDone(ctx, true);
	}

	int FwApplyCommand::onTimeout(CCWorker::Context& ctx, uint64_t timerId) {
		if (mNotifying) return timerId == mBatchTimer ? sendBatch(ctx) : CMD_CONTINUE;
		return timerId == mPollTimer ? notifyIfDone(ctx, false) : CMD_CONTINUE;
	}

	// jobEnded: the job has reported. Its deadline is gone with that, so there is nothing to wait for.
	int FwApplyCommand::notifyIfDone(CCWorker::Context& ctx, bool jobEnded) {
		ctx.cancelTimer(mPollTimer);
		FwResult result = FwResult::ApplyFail;
		if (!FirmwareMgmt::applyResult(mJob, result)) {
			if (!jobEnded) {
				try {
					mPollTimer = ctx.startTimer(kFwApplyPollMs);
				} catch (...) {
					LogPrint(ERROR_LOG, "firmware update: cannot ask again, waiting for the apply job");
				}
				return CMD_CONTINUE;
			}
			LogPrint(ERROR_LOG, "firmware update: the apply job ended without a result");
			result = FwResult::ApplyFail;
		}
		beginNotify(result);
		return sendBatch(ctx);
	}

	void FwApplyCommand::beginNotify(FwResult result) {
		mNotifying = true;
		mResult = result;
		mPeers = CCPeer::RemotePeerMgmt::listOnline();
		mNext = 0;
		trace([&] {
			LogPrint(INFO_LOG, "firmware update: tx %s: %s, to %zu peers", CCMessage::msgIdName(MSG_FW_APPLY_NOTIFY_ID),
				CCMessage::fwResultName(result), mPeers.size());
		});
	}

	// One notify to each of the next count peers. A peer that cannot be reached does not stop the rest.
	void FwApplyCommand::sendNext(CCWorker::Context& ctx, size_t count) {
		for (; count > 0 && mNext < mPeers.size(); --count, ++mNext) {
			try {
				auto notify = std::make_unique<CCMessage::FwUpdateApplyNotify>();
				notify->set(mResult, mJob->version());
				if (!ctx.sendNotify(std::move(notify), mPeers[mNext].peer)) ++mFailed;
			} catch (...) {
				++mFailed;
			}
		}
	}

	int FwApplyCommand::sendBatch(CCWorker::Context& ctx) {
		sendNext(ctx, kFwNotifyBatch);
		if (mNext < mPeers.size()) {
			mBatchTimer = ctx.startTimer(kFwNotifyGapMs);
			return CMD_CONTINUE;
		}
		if (mFailed != 0) {
			LogPrint(WARN_LOG, "firmware update: %zu of %zu notifies not sent", mFailed, mPeers.size());
		}
		finish();
		return CMD_STOP;
	}

	int FwApplyCommand::onJobTimeout(CCWorker::Context&, uint64_t) {
		LogPrint(ERROR_LOG, "firmware update: the apply job does not end, no notify");
		return CMD_STOP;
	}

	// The blocking pool has stopped: the job has run, or it never will. No timers here, so
	// everything left goes out in one pass.
	void FwApplyCommand::onShutdown(CCWorker::Context& ctx) {
		if (!mJob) return;
		try {
			if (!mNotifying) {
				FwResult result = FwResult::ApplyFail;
				if (!FirmwareMgmt::applyResult(mJob, result)) result = FwResult::ApplyFail;   // never ran
				beginNotify(result);
			}
			sendNext(ctx, mPeers.size());
			if (mFailed != 0) {
				LogPrint(WARN_LOG, "firmware update: %zu of %zu notifies not sent", mFailed, mPeers.size());
			}
		} catch (const std::exception& e) {
			LogPrint(ERROR_LOG, "firmware update: no notify at shutdown: %s", e.what());
		} catch (...) {
			LogPrint(ERROR_LOG, "firmware update: no notify at shutdown");
		}
		finish();
	}

	// restartDevice() if the result is Ok and the module still runs; does nothing the second time.
	void FwApplyCommand::finish() {
		if (!mJob) return;
		try {
			FirmwareMgmt::finishApply(mJob);
		} catch (...) {
			try {
				LogPrint(ERROR_LOG, "firmware update: cannot finish the apply");
			} catch (...) {
			}
		}
	}

	int FwApplyCommand::onMessage(CCWorker::Context&, const CCMessage::IMessage&) {
		return CMD_CONTINUE;      // no request is sent from here
	}

	// ---- FwUpdateStatus ----
	int FwStatusCommand::onStart(CCWorker::Context& ctx, const CCMessage::IMessage* initial) {
		const auto* req = dynamic_cast<const CCMessage::FwUpdateStatus*>(initial);
		if (req == nullptr) return CMD_STOP;
		trace([&] {
			LogPrint(INFO_LOG, "firmware update: rx %s from %s: session %llx", CCMessage::msgIdName(req->getMsgID()),
				peerText(ctx.requestPeer()).c_str(), static_cast<unsigned long long>(req->session()));
		});
		auto rsp = std::make_unique<CCMessage::FwUpdateStatusReply>();
		const FwResult status = FirmwareMgmt::status(req->session(), ctx.requestPeer());
		rsp->setStatus(status);
		traceStatus(MSG_FW_STATUS_REPLY_ID, status);
		send(ctx, std::move(rsp));
		return CMD_STOP;
	}

	int FwStatusCommand::onMessage(CCWorker::Context&, const CCMessage::IMessage&) {
		return CMD_STOP;
	}

	int FwStatusCommand::onTimeout(CCWorker::Context&, uint64_t) {
		return CMD_STOP;
	}

	// ---- FwUpdateAbort ----
	int FwAbortCommand::onStart(CCWorker::Context& ctx, const CCMessage::IMessage* initial) {
		const auto* req = dynamic_cast<const CCMessage::FwUpdateAbort*>(initial);
		if (req == nullptr) return CMD_STOP;
		trace([&] {
			LogPrint(INFO_LOG, "firmware update: rx %s from %s: session %llx", CCMessage::msgIdName(req->getMsgID()),
				peerText(ctx.requestPeer()).c_str(), static_cast<unsigned long long>(req->session()));
		});
		auto rsp = std::make_unique<CCMessage::FwUpdateAbortReply>();
		const FwResult status = FirmwareMgmt::abort(req->session(), ctx.requestPeer());
		rsp->setStatus(status);
		traceStatus(MSG_FW_ABORT_REPLY_ID, status);
		send(ctx, std::move(rsp));
		return CMD_STOP;
	}

	int FwAbortCommand::onMessage(CCWorker::Context&, const CCMessage::IMessage&) {
		return CMD_STOP;
	}

	int FwAbortCommand::onTimeout(CCWorker::Context&, uint64_t) {
		return CMD_STOP;
	}
}
