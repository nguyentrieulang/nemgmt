#ifndef SAMPLE_REQUEST_COMMAND_H_CCPLATFORM
#define SAMPLE_REQUEST_COMMAND_H_CCPLATFORM
#include "ICommand.h"
#include "../peermgmt/IPeer.h"

namespace CCCommand {
	// Sends one sample request to `to` and waits for the reply (or its timeout).
	class SampleRequestCommand : public ICommand {
		public:
			explicit SampleRequestCommand(CCPeer::PeerPtr to);
			// Creates the command on a worker; it starts at once. false: not created.
			static bool create(CCPeer::PeerPtr to);
			int onStart        (CCWorker::Context& ctx, const CCMessage::IMessage* initial) override;
			int onMessage      (CCWorker::Context& ctx, const CCMessage::IMessage& msg) override;
			int onTimeout      (CCWorker::Context& ctx, uint64_t timerId) override;
			int onReplyTimeout (CCWorker::Context& ctx, uint64_t tid) override;
		private:
			CCPeer::PeerPtr mTo;
	};
}
#endif
