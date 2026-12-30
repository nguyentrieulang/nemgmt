#ifndef SAMPLE_PERIODIC_REQUEST_COMMAND_H_CCPLATFORM
#define SAMPLE_PERIODIC_REQUEST_COMMAND_H_CCPLATFORM
#include <cstdint>
#include "ICommand.h"
#include "../peermgmt/IPeer.h"

namespace CCCommand {
	// Sends one SampleMsg request to `to` right away and then every periodMs; prints each
	// reply or reply-timeout. Lives until shutdown. Keep replyTimeoutMs < periodMs.
	// Demo command: prints to stdout on the worker thread; not for production.
	class SamplePeriodicRequestCommand : public ICommand {
		public:
			explicit SamplePeriodicRequestCommand(CCPeer::PeerPtr to, uint64_t periodMs = 5000, uint64_t replyTimeoutMs = 3000);
			// Creates the command on a worker; it starts at once. false: not created.
			static bool create(CCPeer::PeerPtr to, uint64_t periodMs = 5000, uint64_t replyTimeoutMs = 3000);
			int onStart        (CCWorker::Context& ctx, const CCMessage::IMessage* initial) override;
			int onMessage      (CCWorker::Context& ctx, const CCMessage::IMessage& msg) override;
			int onTimeout      (CCWorker::Context& ctx, uint64_t timerId) override;
			int onReplyTimeout (CCWorker::Context& ctx, uint64_t tid) override;
		private:
			// Sends one request and re-arms the timer. CMD_STOP if the timer cannot be armed.
			int sendOne(CCWorker::Context& ctx);

			CCPeer::PeerPtr     mTo;
			uint64_t mPeriodMs;
			uint64_t mReplyTimeoutMs;
			uint64_t mSent = 0;
			uint64_t mReceived = 0;
			uint64_t mTimeouts = 0;
	};
}
#endif
