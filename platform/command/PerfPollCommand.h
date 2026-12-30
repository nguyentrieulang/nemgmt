#ifndef PERF_POLL_COMMAND_H_NEMGMT
#define PERF_POLL_COMMAND_H_NEMGMT
#include <stdint.h>
#include <functional>
#include <vector>
#include "ICommand.h"
#include "../peermgmt/IPeer.h"
#include "../message/PerfGetReply.h"

namespace CCCommand {
	// Cancelled: reported by PerfGetCommand only (shutdown).
	enum class PerfPollResult : uint8_t { Ok, Timeout, SendFailed, BadReply, Cancelled };

	// One answer of the server. Empty (all zero) unless the result is Ok.
	struct PerfPollSample {
		uint32_t seq = 0;                             // 0: the server has collected nothing yet
		uint32_t ageMs = 0;
		uint32_t intervalMs = 0;
		std::vector<CCMessage::PerfEntry> values;     // counters that have a plausible value
	};

	struct PerfPollConfig {
		uint64_t periodMs = 60000;                    // 0: the default
		uint64_t replyTimeoutMs = 2000;               // 0: the default; at most half of periodMs
	};

	// The values come from the network: drops the ones that cannot be true, so that the app can
	// use what it gets (divide by ram_total, for one).
	void dropImplausiblePerfValues(std::vector<CCMessage::PerfEntry>& values);

	// Asks `to` for its counters right away and then every periodMs. Lives until shutdown.
	class PerfPollCommand : public ICommand {
		public:
			// Runs on the worker: short, never blocks. An exception it throws is caught and logged.
			using SampleCallback = std::function<void(PerfPollResult, const PerfPollSample&)>;

			PerfPollCommand(CCPeer::PeerPtr to, PerfPollConfig config, SampleCallback onSample);
			// Creates the command on a worker; it starts at once. false: not created.
			static bool create(CCPeer::PeerPtr to, PerfPollConfig config, SampleCallback onSample);
			int onStart       (CCWorker::Context& ctx, const CCMessage::IMessage* initial) override;
			int onMessage     (CCWorker::Context& ctx, const CCMessage::IMessage& msg) override;
			int onTimeout     (CCWorker::Context& ctx, uint64_t timerId) override;
			int onReplyTimeout(CCWorker::Context& ctx, uint64_t tid) override;

		private:
			// Arms the next period, then sends one request. CMD_STOP only if the timer cannot be armed.
			int poll(CCWorker::Context& ctx);
			// Never throws.
			void report(PerfPollResult result, const PerfPollSample& sample);

			const CCPeer::PeerPtr mTo;
			PerfPollConfig mConfig;
			const SampleCallback mOnSample;
	};
}
#endif
