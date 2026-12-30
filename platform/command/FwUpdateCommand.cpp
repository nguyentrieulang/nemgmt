#include "FwUpdateCommand.h"

#include <errno.h>
#include <fcntl.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <unistd.h>
#include <algorithm>
#include <exception>
#include <system_error>
#include <utility>

#include "../log/ILog.h"
#include "../message/FwMessages.h"
#include "../message/GetDeviceInfoReply.h"
#include "../message/GetDeviceInfoRequest.h"
#include "../message/MsgNames.h"
#include "../utils/crc32.h"
#include "../worker/Context.h"
#include "../worker/worker.h"

using CCMessage::FwResult;
using std::chrono::steady_clock;

namespace CCCommand {
	namespace {
		constexpr uint64_t kMaxImageSize = 1024ull * 1024ull * 1024ull;
		constexpr uint64_t kMaxTimeMs = 1ull << 40;       // keeps the deadline arithmetic in range

		struct ImageResult : CCWorker::JobResult {
			std::shared_ptr<const std::vector<uint8_t>> data;
			uint32_t crc = 0;
			std::string error;                            // not empty: the image cannot be used
		};

		struct Fd {
			int fd;
			~Fd() { if (fd >= 0) ::close(fd); }
		};

		std::string errnoText(const char* what, int err) {
			return std::string(what) + ": " + std::generic_category().message(err);
		}

		bool sameTime(const struct timespec& a, const struct timespec& b) {
			return a.tv_sec == b.tv_sec && a.tv_nsec == b.tv_nsec;
		}

		// Runs on a pool thread.
		std::unique_ptr<CCWorker::JobResult> loadImage(const std::string& path) {
			auto out = std::make_unique<ImageResult>();
			// O_NONBLOCK: opening a FIFO must not wait for a writer.
			Fd file{::open(path.c_str(), O_RDONLY | O_CLOEXEC | O_NONBLOCK)};
			struct stat st;
			if (file.fd < 0) out->error = errnoText("open", errno);
			else if (::fstat(file.fd, &st) != 0) out->error = errnoText("fstat", errno);
			else if (!S_ISREG(st.st_mode)) out->error = "not a regular file";
			else if (st.st_size < 1 || static_cast<uint64_t>(st.st_size) > kMaxImageSize) {
				out->error = "the size is not in 1 byte .. 1 GiB";
			}
			if (!out->error.empty()) return out;

			auto data = std::make_shared<std::vector<uint8_t>>(static_cast<size_t>(st.st_size));
			size_t got = 0;
			while (got < data->size()) {
				const ssize_t n = ::read(file.fd, data->data() + got, data->size() - got);
				if (n > 0) {
					got += static_cast<size_t>(n);
				} else if (n == 0) {
					out->error = "the file became shorter while it was read";
					return out;
				} else if (errno != EINTR) {
					out->error = errnoText("read", errno);
					return out;
				}
			}
			out->crc = CCUtils::crc32(data->data(), data->size());
			out->data = std::move(data);
			// A file rewritten while it was read gives a mix of two images, with a CRC that matches it.
			struct stat after;
			if (::fstat(file.fd, &after) != 0) {
				out->error = errnoText("fstat", errno);
			} else if (after.st_size != st.st_size || !sameTime(after.st_mtim, st.st_mtim)
					|| !sameTime(after.st_ctim, st.st_ctim)) {
				out->error = "the file changed while it was read";
			}
			return out;
		}

		void normalizeTime(uint64_t& ms, uint64_t fallback) {
			if (ms == 0) ms = fallback;
			ms = std::min(ms, kMaxTimeMs);
		}
	}

	const char* fwOutcomeName(FwOutcome o) {
		switch (o) {
			case FwOutcome::Success:         return "success";
			case FwOutcome::ImageError:      return "image error";
			case FwOutcome::VersionRefused:  return "version invalid";
			case FwOutcome::Rejected:        return "rejected";
			case FwOutcome::ServerBusy:      return "server busy";
			case FwOutcome::Unverified:      return "unverified";
			case FwOutcome::TransferFailed:  return "transfer failed";
			case FwOutcome::ApplyFailed:     return "apply failed";
			case FwOutcome::VersionMismatch: return "version mismatch";
			case FwOutcome::NoReply:         return "no reply";
			case FwOutcome::ResultTimeout:   return "result timeout";
			case FwOutcome::SendFailed:      return "send failed";
			case FwOutcome::Cancelled:       return "cancelled";
			case FwOutcome::Internal:        return "internal error";
		}
		return "unknown";
	}

	const char* fwStepName(FwStep s) {
		switch (s) {
			case FwStep::Load:   return "load";
			case FwStep::Open:   return "open";
			case FwStep::Data:   return "data";
			case FwStep::Finish: return "finish";
			case FwStep::Apply:  return "apply";
			case FwStep::Wait:   return "wait";
			case FwStep::Verify: return "verify";
		}
		return "unknown";
	}

	FwUpdateCommand::FwUpdateCommand(CCPeer::PeerPtr server, std::string imagePath, uint32_t version,
	                                 FwUpdateOptions options, ResultCallback onResult)
		: mTo(std::move(server)), mPath(std::move(imagePath)), mVersion(version), mOptions(options),
		  mOnResult(std::move(onResult)) {
		const FwUpdateOptions defaults;
		normalizeTime(mOptions.replyTimeoutMs, defaults.replyTimeoutMs);
		normalizeTime(mOptions.openTimeoutMs, defaults.openTimeoutMs);
		normalizeTime(mOptions.busyRetryMs, defaults.busyRetryMs);
		normalizeTime(mOptions.finishTimeoutMs, defaults.finishTimeoutMs);
		normalizeTime(mOptions.statusIntervalMs, defaults.statusIntervalMs);
		normalizeTime(mOptions.resultTimeoutMs, defaults.resultTimeoutMs);
		if (mOptions.blockSize == 0) mOptions.blockSize = defaults.blockSize;
		mOptions.blockSize =
			std::min<uint32_t>(mOptions.blockSize, static_cast<uint32_t>(CCMessage::kFwMaxBlockData));
	}

	FwUpdateCommand::~FwUpdateCommand() {
		report(FwOutcome::Internal);
	}

	int FwUpdateCommand::onStart(CCWorker::Context& ctx, const CCMessage::IMessage*) {
		const std::string path = mPath;              // the job gets values only
		mJob = ctx.runBlocking([path] { return loadImage(path); }, kFwLoadTimeoutMs);
		if (mJob != 0) return CMD_CONTINUE;
		LogPrint(ERROR_LOG, "fw: cannot queue the image read");
		return finish(ctx, FwOutcome::ImageError);
	}

	int FwUpdateCommand::onJobResult(CCWorker::Context& ctx, uint64_t jobId,
	                                 std::unique_ptr<CCWorker::JobResult> r) {
		if (mStep != FwStep::Load || jobId != mJob) return CMD_CONTINUE;
		const auto* image = dynamic_cast<const ImageResult*>(r.get());
		if (image == nullptr || !image->error.empty() || !image->data) {
			const auto* thrown = dynamic_cast<const CCWorker::JobError*>(r.get());
			const char* why = image != nullptr ? image->error.c_str()
			                  : thrown != nullptr ? thrown->what.c_str() : "no result";
			LogPrint(ERROR_LOG, "fw: cannot read the image %s: %s", mPath.c_str(), why);
			return finish(ctx, FwOutcome::ImageError);
		}
		mImage = image->data;
		mCrc = image->crc;
		mBlockCount = static_cast<uint32_t>(
			(static_cast<uint64_t>(mImage->size()) + mOptions.blockSize - 1) / mOptions.blockSize);
		return goTo(ctx, FwStep::Open);
	}

	int FwUpdateCommand::onJobTimeout(CCWorker::Context& ctx, uint64_t jobId) {
		if (mStep != FwStep::Load || jobId != mJob) return CMD_CONTINUE;
		LogPrint(ERROR_LOG, "fw: reading the image %s takes too long", mPath.c_str());
		return finish(ctx, FwOutcome::ImageError);
	}

	int FwUpdateCommand::onTimeout(CCWorker::Context& ctx, uint64_t timerId) {
		if (timerId != mTimer) return CMD_CONTINUE;
		mTimer = 0;
		return sendStep(ctx);
	}

	int FwUpdateCommand::onReplyTimeout(CCWorker::Context& ctx, uint64_t tid) {
		if (tid != mTid) return CMD_CONTINUE;
		mTid = 0;
		return lost(ctx);
	}

	void FwUpdateCommand::onShutdown(CCWorker::Context& ctx) {
		finish(ctx, FwOutcome::Cancelled);
	}

	void FwUpdateCommand::received(FwResult result) {
		mResends = 0;
		mReport.hasResult = true;
		mReport.result = result;
	}

	int FwUpdateCommand::onMessage(CCWorker::Context& ctx, const CCMessage::IMessage& msg) {
		// Only the answer to the pending request drives the command: a notify, or anything else
		// handed to it, is ignored and the request keeps waiting.
		const auto* reply = dynamic_cast<const CCMessage::IIPBaseMessage*>(&msg);
		if (mTid == 0 || reply == nullptr || reply->getTID() != mTid) return CMD_CONTINUE;
		mTid = 0;                                    // consumed: no reply timeout will follow

		switch (mStep) {
			case FwStep::Open: {
				const auto* rsp = dynamic_cast<const CCMessage::FwUpdateReply*>(&msg);
				if (rsp == nullptr) break;
				received(rsp->status());
				if (rsp->status() == FwResult::Ok && rsp->session() != 0) {
					mSession = rsp->session();
					mBlock = 1;
					mHighBlock = 1;
					mStuck = mBusy = mReapply = 0;
					mOpenedAt = steady_clock::now();
					LogPrint(INFO_LOG, "fw: session opened, sending %u blocks", mBlockCount);
					return goTo(ctx, FwStep::Data);
				}
				if (rsp->status() == FwResult::Busy) {
					if (++mBusy > mOptions.busyRetries) return finish(ctx, FwOutcome::ServerBusy);
					return arm(ctx, mOptions.busyRetryMs);
				}
				if (rsp->status() == FwResult::VersionInvalid) return finish(ctx, FwOutcome::VersionRefused);
				return finish(ctx, FwOutcome::Rejected);
			}
			case FwStep::Data:
			case FwStep::Finish: {
				const auto* rsp = dynamic_cast<const CCMessage::FwDataReply*>(&msg);
				if (rsp == nullptr) break;
				received(rsp->status());
				if (rsp->status() == FwResult::Ok) {
					// The answer must name the block sent; block 0 is the end block.
					if (rsp->block() != (mStep == FwStep::Finish ? 0 : mBlock)) {
						return finish(ctx, FwOutcome::TransferFailed);
					}
					if (mStep == FwStep::Finish) return goTo(ctx, FwStep::Apply);
					// mStuck is never cleared inside a session, so that a server going back and forth
					// cannot keep the client busy for ever.
					mHighBlock = std::max(mHighBlock, static_cast<uint64_t>(mBlock) + 1);
					if (mBlock < mBlockCount) {
						++mBlock;
						return goTo(ctx, FwStep::Data);
					}
					const auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(
						steady_clock::now() - mOpenedAt).count();
					LogPrint(INFO_LOG, "fw: image sent, %u blocks in %llu ms",
						mBlockCount, static_cast<unsigned long long>(ms));
					return goTo(ctx, FwStep::Finish);
				}
				if (rsp->status() == FwResult::WrongBlock) return wrongBlock(ctx, rsp->block());
				if (rsp->status() == FwResult::UnknownSession) {
					mSession = 0;                        // gone: nothing to abort
					if (++mRestarts > kFwMaxRestarts) return finish(ctx, FwOutcome::TransferFailed);
					LogPrint(WARN_LOG, "fw: the server lost the session, opening again");
					return goTo(ctx, FwStep::Open);
				}
				return finish(ctx, FwOutcome::TransferFailed);
			}
			case FwStep::Apply: {
				const auto* rsp = dynamic_cast<const CCMessage::FwUpdateApplyReply*>(&msg);
				if (rsp == nullptr) break;
				received(rsp->status());
				if (rsp->status() == FwResult::Ok || rsp->status() == FwResult::Ongoing) {
					startWait();
					return arm(ctx, mOptions.statusIntervalMs);
				}
				if (rsp->status() == FwResult::UnknownSession) return goTo(ctx, FwStep::Verify);
				return finish(ctx, FwOutcome::ApplyFailed);
			}
			case FwStep::Wait: {
				const auto* rsp = dynamic_cast<const CCMessage::FwUpdateStatusReply*>(&msg);
				if (rsp == nullptr) break;
				received(rsp->status());
				if (rsp->status() == FwResult::Ongoing) {
					if (steady_clock::now() >= mWaitDeadline) return finish(ctx, FwOutcome::ResultTimeout);
					return arm(ctx, mOptions.statusIntervalMs);
				}
				if (rsp->status() == FwResult::Idle) return goTo(ctx, FwStep::Verify);
				if (rsp->status() == FwResult::Receiving) {       // the apply has not happened
					if (++mReapply > mOptions.maxResends) return finish(ctx, FwOutcome::ApplyFailed);
					return goTo(ctx, FwStep::Apply);
				}
				return finish(ctx, FwOutcome::ApplyFailed);
			}
			case FwStep::Verify: {
				const auto* rsp = dynamic_cast<const CCMessage::GetDeviceInfoReply*>(&msg);
				if (rsp == nullptr) break;
				// The VALUE comes from the network: parsed here, on the worker, never logged.
				uint32_t version = 0;
				bool parsed = false;
				try {
					parsed = rsp->parseBody(version);
				} catch (const std::exception& e) {
					LogPrint(ERROR_LOG, "fw: cannot read the device info: %s", e.what());
				}
				if (!parsed) return lost(ctx);           // a bad body: ask again
				mResends = 0;
				mReport.serverVersion = version;
				if (version == 0) return finish(ctx, FwOutcome::Unverified);
				return finish(ctx, version == mVersion ? FwOutcome::Success : FwOutcome::VersionMismatch);
			}
			case FwStep::Load:
				return CMD_CONTINUE;
		}
		// The right tid with the wrong class: the tid is used up, so no reply timeout will follow.
		if (!mClassWarned) {
			mClassWarned = true;
			LogPrint(WARN_LOG, "fw: unexpected reply %s (0x%04x) at step %s (messages not registered?)",
				CCMessage::msgIdName(reply->getMsgID()), static_cast<unsigned>(reply->getMsgID()), fwStepName(mStep));
		}
		// In Wait nothing counts the resends: ask again after the interval, not at once.
		if (mStep == FwStep::Wait) return arm(ctx, mOptions.statusIntervalMs);
		return lost(ctx);
	}

	// expected is untrusted: it is followed only inside the range the client has reached.
	int FwUpdateCommand::wrongBlock(CCWorker::Context& ctx, uint32_t expected) {
		const uint64_t sent = mStep == FwStep::Finish ? mBlockCount : mBlock;
		FwStep target = FwStep::Data;
		if (expected == 0) {
			target = FwStep::Finish;                         // the server has every byte
		} else if (expected > mBlockCount || expected > sent + 1) {
			LogPrint(ERROR_LOG, "fw: the server expects block %u, out of range", expected);
			return finish(ctx, FwOutcome::TransferFailed);
		}

		const uint64_t position = target == FwStep::Finish ? static_cast<uint64_t>(mBlockCount) + 1 : expected;
		if (position > mHighBlock) {
			mHighBlock = position;
		} else if (++mStuck > kFwMaxStuckBlocks) {
			LogPrint(ERROR_LOG, "fw: no progress at block %u", expected);
			return finish(ctx, FwOutcome::TransferFailed);
		}
		if (target == FwStep::Data) mBlock = expected;
		return goTo(ctx, target);
	}

	void FwUpdateCommand::startWait() {
		mStep = FwStep::Wait;
		mResends = 0;
		// One deadline for the whole command: applying again does not move it.
		if (mWaitDeadline == steady_clock::time_point{}) {
			mWaitDeadline = steady_clock::now() + std::chrono::milliseconds(mOptions.resultTimeoutMs);
		}
	}

	int FwUpdateCommand::lost(CCWorker::Context& ctx) {
		if (mStep == FwStep::Wait) return sendStep(ctx);     // sendStep checks the deadline
		if (mResends < mOptions.maxResends) {
			++mResends;
			return sendStep(ctx);
		}
		if (mStep == FwStep::Apply) {                        // the server may be applying
			startWait();
			return sendStep(ctx);
		}
		if (mStep == FwStep::Verify) return finish(ctx, FwOutcome::Unverified);
		return finish(ctx, FwOutcome::NoReply);
	}

	int FwUpdateCommand::goTo(CCWorker::Context& ctx, FwStep step) {
		mStep = step;
		mResends = 0;
		return sendStep(ctx);
	}

	int FwUpdateCommand::arm(CCWorker::Context& ctx, uint64_t ms) {
		mTimer = ctx.startTimer(ms);
		return mTimer != 0 ? CMD_CONTINUE : finish(ctx, FwOutcome::Internal);
	}

	int FwUpdateCommand::sendStep(CCWorker::Context& ctx) {
		if ((mStep == FwStep::Wait || mStep == FwStep::Apply)
				&& mWaitDeadline != steady_clock::time_point{} && steady_clock::now() >= mWaitDeadline) {
			return finish(ctx, FwOutcome::ResultTimeout);
		}
		std::unique_ptr<CCMessage::IIPBaseMessage> req;
		uint64_t timeoutMs = mOptions.replyTimeoutMs;
		switch (mStep) {
			case FwStep::Open: {
				auto m = std::make_unique<CCMessage::FwUpdateRequest>();
				m->set(mVersion, static_cast<uint32_t>(mImage->size()), mCrc);
				req = std::move(m);
				timeoutMs = mOptions.openTimeoutMs;
				break;
			}
			case FwStep::Data: {
				const uint64_t offset = static_cast<uint64_t>(mBlock - 1) * mOptions.blockSize;
				const size_t len = static_cast<size_t>(
					std::min<uint64_t>(mOptions.blockSize, mImage->size() - offset));
				auto m = std::make_unique<CCMessage::FwDataRequest>();
				m->set(mSession, mBlock, mImage->data() + offset, len);
				req = std::move(m);
				break;
			}
			case FwStep::Finish: {
				auto m = std::make_unique<CCMessage::FwDataRequest>();
				m->set(mSession, 0, nullptr, 0);
				req = std::move(m);
				timeoutMs = mOptions.finishTimeoutMs;
				break;
			}
			case FwStep::Apply: {
				auto m = std::make_unique<CCMessage::FwUpdateApply>();
				m->setSession(mSession);
				req = std::move(m);
				break;
			}
			case FwStep::Wait: {
				auto m = std::make_unique<CCMessage::FwUpdateStatus>();
				m->setSession(mSession);
				req = std::move(m);
				break;
			}
			case FwStep::Verify:
				req = std::make_unique<CCMessage::GetDeviceInfoRequest>();
				break;
			case FwStep::Load:
				return CMD_CONTINUE;
		}
		mTid = ctx.sendRequest(std::move(req), mTo, timeoutMs);
		if (mTid != 0) return CMD_CONTINUE;
		// The server may be restarting while it applies: keep asking until the deadline.
		if (mStep == FwStep::Wait) return arm(ctx, mOptions.statusIntervalMs);
		if (mStep == FwStep::Apply && mResends > 0) {    // an earlier one may have arrived
			startWait();
			return arm(ctx, mOptions.statusIntervalMs);
		}
		return finish(ctx, mStep == FwStep::Verify ? FwOutcome::Unverified : FwOutcome::SendFailed);
	}

	int FwUpdateCommand::finish(CCWorker::Context& ctx, FwOutcome o) {
		const bool open = mStep == FwStep::Data || mStep == FwStep::Finish
			|| mStep == FwStep::Apply || mStep == FwStep::Wait;
		if (o != FwOutcome::Success && mSession != 0 && open) {
			// Sent once and not waited for, to free the session on the server.
			try {
				auto abort = std::make_unique<CCMessage::FwUpdateAbort>();
				abort->setSession(mSession);
				if (ctx.sendRequest(std::move(abort), mTo, mOptions.replyTimeoutMs) == 0) {
					LogPrint(WARN_LOG, "fw: cannot send the abort");
				}
			} catch (const std::exception& e) {
				LogPrint(WARN_LOG, "fw: cannot send the abort: %s", e.what());
			} catch (...) {
				LogPrint(WARN_LOG, "fw: cannot send the abort");
			}
			mSession = 0;
		}
		mTid = 0;
		report(o);
		return CMD_STOP;
	}

	void FwUpdateCommand::report(FwOutcome o) {
		if (!mOnResult) return;
		ResultCallback onResult;
		onResult.swap(mOnResult);
		mReport.outcome = o;
		mReport.step = mStep;
		mReport.targetVersion = mVersion;
		try {
			onResult(mReport);
		} catch (const std::exception& e) {
			LogPrint(ERROR_LOG, "fw: the callback threw: %s", e.what());
		} catch (...) {
			LogPrint(ERROR_LOG, "fw: the callback threw");
		}
	}

	bool FwUpdateCommand::create(CCPeer::PeerPtr server, std::string imagePath, uint32_t version,
	                             FwUpdateOptions options, ResultCallback onResult) {
		return CCWorker::WorkerManagement::create<FwUpdateCommand>(nullptr, std::move(server), std::move(imagePath),
			version, options, std::move(onResult)).valid();
	}
}
