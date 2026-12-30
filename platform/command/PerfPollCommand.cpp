#include "PerfPollCommand.h"

#include <algorithm>
#include <exception>
#include <memory>
#include <utility>

#include "../log/ILog.h"
#include "../message/PerfGetRequest.h"
#include "../performancemgmt/PerfCounterIds.h"
#include "../worker/Context.h"
#include "../worker/worker.h"

namespace CCCommand {
	namespace {
		// The values come from the network: drop the ones that cannot be true, so that the app can
		// use what it gets (divide by ram_total, for one).
		void dropImplausible(std::vector<CCMessage::PerfEntry>& values) {
			using CCMessage::PerfEntry;
			const PerfEntry* used = nullptr;
			const PerfEntry* total = nullptr;
			for (const PerfEntry& e : values) {
				if (e.id == CCPerformance::kPerfRamUsed) used = &e;
				if (e.id == CCPerformance::kPerfRamTotal) total = &e;
			}
			const bool badRam = total != nullptr && (total->value == 0 || (used != nullptr && used->value > total->value));
			values.erase(std::remove_if(values.begin(), values.end(), [badRam](const PerfEntry& e) {
				if (e.id == CCPerformance::kPerfCpuUsage) return e.value > 10000;
				return badRam && (e.id == CCPerformance::kPerfRamUsed || e.id == CCPerformance::kPerfRamTotal);
			}), values.end());
		}
	}

	PerfPollCommand::PerfPollCommand(CCPeer::PeerPtr to, PerfPollConfig config, SampleCallback onSample)
		: mTo(std::move(to)), mConfig(config), mOnSample(std::move(onSample)) {
		if (mConfig.periodMs == 0) mConfig.periodMs = PerfPollConfig().periodMs;
		if (mConfig.replyTimeoutMs == 0) mConfig.replyTimeoutMs = PerfPollConfig().replyTimeoutMs;
		// At most one request waits for its reply.
		mConfig.replyTimeoutMs = std::max<uint64_t>(1, std::min(mConfig.replyTimeoutMs, mConfig.periodMs / 2));
	}

	void PerfPollCommand::report(PerfPollResult result, const PerfPollSample& sample) {
		try {
			if (mOnSample) mOnSample(result, sample);
		} catch (const std::exception& e) {
			LogPrint(ERROR_LOG, "perf: the poll callback threw: %s", e.what());
		} catch (...) {
			LogPrint(ERROR_LOG, "perf: the poll callback threw an unknown exception");
		}
	}

	int PerfPollCommand::poll(CCWorker::Context& ctx) {
		// The timer first: whatever goes wrong with the request, the next period still comes.
		uint64_t timer = 0;
		try {
			timer = ctx.startTimer(mConfig.periodMs);
		} catch (...) {
		}
		if (timer == 0) {
			LogPrint(ERROR_LOG, "perf: cannot arm the period timer, polling stops");
			return CMD_STOP;
		}
		uint64_t tid = 0;
		try {
			tid = ctx.sendRequest(std::make_unique<CCMessage::PerfGetRequest>(), mTo, mConfig.replyTimeoutMs);
		} catch (const std::exception& e) {
			LogPrint(ERROR_LOG, "perf: cannot send the request: %s", e.what());
		} catch (...) {
			LogPrint(ERROR_LOG, "perf: cannot send the request");
		}
		if (tid == 0) report(PerfPollResult::SendFailed, PerfPollSample());
		return CMD_CONTINUE;
	}

	int PerfPollCommand::onStart(CCWorker::Context& ctx, const CCMessage::IMessage*) {
		return poll(ctx);
	}

	int PerfPollCommand::onTimeout(CCWorker::Context& ctx, uint64_t) {
		return poll(ctx);
	}

	int PerfPollCommand::onMessage(CCWorker::Context&, const CCMessage::IMessage& msg) {
		const auto* rsp = dynamic_cast<const CCMessage::PerfGetReply*>(&msg);
		if (rsp == nullptr) {
			report(PerfPollResult::BadReply, PerfPollSample());
			return CMD_CONTINUE;
		}
		try {
			PerfPollSample sample;
			sample.seq = rsp->sampleSeq();
			sample.ageMs = rsp->ageMs();
			sample.intervalMs = rsp->intervalMs();
			sample.values = rsp->entries();
			dropImplausible(sample.values);
			report(PerfPollResult::Ok, sample);
		} catch (const std::exception& e) {
			LogPrint(ERROR_LOG, "perf: cannot use the reply: %s", e.what());
		}
		return CMD_CONTINUE;
	}

	int PerfPollCommand::onReplyTimeout(CCWorker::Context&, uint64_t) {
		report(PerfPollResult::Timeout, PerfPollSample());
		return CMD_CONTINUE;
	}

	bool PerfPollCommand::create(CCPeer::PeerPtr to, PerfPollConfig config, SampleCallback onSample) {
		return CCWorker::WorkerManagement::create<PerfPollCommand>(nullptr, std::move(to), config, std::move(onSample)).valid();
	}
}
