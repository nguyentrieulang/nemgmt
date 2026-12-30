#ifndef PERF_GET_COMMAND_H_NEMGMT
#define PERF_GET_COMMAND_H_NEMGMT
#include <stdint.h>
#include <functional>
#include "ICommand.h"
#include "PerfPollCommand.h"
#include "../peermgmt/IPeer.h"

namespace CCCommand {
	// One PERF_GET, one outcome, then CMD_STOP. The sample is empty unless the result is Ok.
	class PerfGetCommand : public ICommand {
		public:
			// Runs on the worker: short, never blocks. An exception it throws is caught and logged.
			using ResultCallback = std::function<void(PerfPollResult, const PerfPollSample&)>;

			// timeoutMs 0: the default.
			PerfGetCommand(CCPeer::PeerPtr to, ResultCallback onResult, uint64_t timeoutMs = 2000);
			// Creates the command on a worker. false: not created, the callback never runs.
			static bool create(CCPeer::PeerPtr to, ResultCallback onResult, uint64_t timeoutMs = 2000);
			int  onStart       (CCWorker::Context& ctx, const CCMessage::IMessage* initial) override;
			int  onMessage     (CCWorker::Context& ctx, const CCMessage::IMessage& msg) override;
			int  onTimeout     (CCWorker::Context& ctx, uint64_t timerId) override;
			int  onReplyTimeout(CCWorker::Context& ctx, uint64_t tid) override;
			void onShutdown    (CCWorker::Context& ctx) override;

		private:
			// Runs the callback at most once. Never throws. Always returns CMD_STOP.
			int finish(PerfPollResult result, const PerfPollSample& sample);

			const CCPeer::PeerPtr mTo;
			ResultCallback mOnResult;
			const uint64_t mTimeoutMs;
	};
}
#endif
