#include "PerfQueryCommand.h"

#include <chrono>
#include <limits>
#include <memory>
#include <utility>

#include "../lock/ILock.h"
#include "../log/ILog.h"
#include "../log/LogRateLimit.h"
#include "../message/PerfGetReply.h"
#include "../message/PerfGetRequest.h"
#include "../performancemgmt/PerfCounterIds.h"
#include "../performancemgmt/PerformanceMgmt.h"
#include "../worker/Context.h"

namespace CCCommand {
	static_assert(CCPerformance::kPerfMaxCounters <= CCMessage::kPerfReplyMaxEntries,
	              "every counter of the module must fit in one reply");

	namespace {
		// One limiter for the process: the command lives for one callback, on any worker.
		void logNotSent(size_t bytes) {
			static std::unique_ptr<CCLock::ILock> lock(CCLock::LockFactory::createLock(STD_MUTEX_LOCK));
			static CCLog::LogRateLimit limit;          // guarded by lock
			uint64_t dropped = 0;
			{
				CCLock::LockGuard guard(*lock);
				if (!limit.allow(std::chrono::steady_clock::now(), dropped)) return;
			}
			LogPrint(WARN_LOG, "perf: cannot send the reply of %zu bytes, check the message limit of the router "
				"(%llu more not logged)", bytes, static_cast<unsigned long long>(dropped));
		}
	}

	int PerfQueryCommand::onStart(CCWorker::Context& ctx, const CCMessage::IMessage* initial) {
		const auto* req = dynamic_cast<const CCMessage::PerfGetRequest*>(initial);
		if (req == nullptr) return CMD_STOP;
		const std::shared_ptr<const CCPerformance::PerfSnapshot> snapshot = CCPerformance::PerformanceMgmt::latest();
		if (!snapshot) return CMD_STOP;

		uint32_t ageMs = 0;
		if (snapshot->seq != 0) {
			const auto age = std::chrono::duration_cast<std::chrono::milliseconds>(
				std::chrono::steady_clock::now() - snapshot->sampledAt).count();
			const auto top = std::numeric_limits<uint32_t>::max();
			if (age > 0) ageMs = static_cast<uint64_t>(age) < top ? static_cast<uint32_t>(age) : top;
		}
		auto rsp = std::make_unique<CCMessage::PerfGetReply>();
		rsp->setSample(snapshot->seq, ageMs, snapshot->intervalMs);
		for (const CCPerformance::PerfValue& v : snapshot->values) {
			if (v.valid) rsp->add(v.id, v.value);
		}
		const size_t bytes = CCMessage::kMsgHeaderSize + 13 + 10 * rsp->entries().size();   // see PerfGetReply
		if (!ctx.reply(std::move(rsp))) logNotSent(bytes);
		return CMD_STOP;
	}

	int PerfQueryCommand::onMessage(CCWorker::Context&, const CCMessage::IMessage&) {
		return CMD_STOP;
	}

	int PerfQueryCommand::onTimeout(CCWorker::Context&, uint64_t) {
		return CMD_STOP;
	}
}
