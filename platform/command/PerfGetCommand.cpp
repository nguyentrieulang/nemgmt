#include "PerfGetCommand.h"

#include <exception>
#include <memory>
#include <utility>

#include "../log/ILog.h"
#include "../message/PerfGetReply.h"
#include "../message/PerfGetRequest.h"
#include "../worker/Context.h"
#include "../worker/worker.h"

namespace CCCommand {
	namespace {
		constexpr uint64_t kDefaultTimeoutMs = 2000;
	}

	PerfGetCommand::PerfGetCommand(CCPeer::PeerPtr to, ResultCallback onResult, uint64_t timeoutMs)
		: mTo(std::move(to)), mOnResult(std::move(onResult)),
		  mTimeoutMs(timeoutMs != 0 ? timeoutMs : kDefaultTimeoutMs) {
	}

	int PerfGetCommand::finish(PerfPollResult result, const PerfPollSample& sample) {
		// Taken out first: a second call finds it empty.
		ResultCallback onResult;
		onResult.swap(mOnResult);
		try {
			if (onResult) onResult(result, sample);
		} catch (const std::exception& e) {
			LogPrint(ERROR_LOG, "perf: the get callback threw: %s", e.what());
		} catch (...) {
			LogPrint(ERROR_LOG, "perf: the get callback threw an unknown exception");
		}
		return CMD_STOP;
	}

	int PerfGetCommand::onStart(CCWorker::Context& ctx, const CCMessage::IMessage*) {
		uint64_t tid = 0;
		// An exception that left onStart would stop the command without running the callback.
		try {
			tid = ctx.sendRequest(std::make_unique<CCMessage::PerfGetRequest>(), mTo, mTimeoutMs);
		} catch (const std::exception& e) {
			LogPrint(ERROR_LOG, "perf: cannot send the request: %s", e.what());
		} catch (...) {
			LogPrint(ERROR_LOG, "perf: cannot send the request");
		}
		if (tid == 0) return finish(PerfPollResult::SendFailed, PerfPollSample());
		return CMD_CONTINUE;
	}

	int PerfGetCommand::onMessage(CCWorker::Context&, const CCMessage::IMessage& msg) {
		try {
			const auto* rsp = dynamic_cast<const CCMessage::PerfGetReply*>(&msg);
			if (rsp != nullptr) {
				PerfPollSample sample;
				sample.seq = rsp->sampleSeq();
				sample.ageMs = rsp->ageMs();
				sample.intervalMs = rsp->intervalMs();
				sample.values = rsp->entries();
				dropImplausiblePerfValues(sample.values);
				return finish(PerfPollResult::Ok, sample);
			}
		} catch (const std::exception& e) {
			LogPrint(ERROR_LOG, "perf: cannot use the reply: %s", e.what());
		} catch (...) {
			LogPrint(ERROR_LOG, "perf: cannot use the reply");
		}
		return finish(PerfPollResult::BadReply, PerfPollSample());
	}

	int PerfGetCommand::onTimeout(CCWorker::Context&, uint64_t) {
		return CMD_CONTINUE;   // no timer of its own
	}

	int PerfGetCommand::onReplyTimeout(CCWorker::Context&, uint64_t) {
		return finish(PerfPollResult::Timeout, PerfPollSample());
	}

	void PerfGetCommand::onShutdown(CCWorker::Context&) {
		finish(PerfPollResult::Cancelled, PerfPollSample());
	}

	bool PerfGetCommand::create(CCPeer::PeerPtr to, ResultCallback onResult, uint64_t timeoutMs) {
		return CCWorker::WorkerManagement::create<PerfGetCommand>(nullptr, std::move(to), std::move(onResult),
			timeoutMs).valid();
	}
}
