#ifndef SAMPLECOMMAND_H_CCPLATFROM
#define SAMPLECOMMAND_H_CCPLATFROM
#include "ICommand.h"
namespace CCCommand {
	class SampleCommand: public ICommand {
		public:
			SampleCommand () ;
			~SampleCommand () override ;
			int onStart   (CCWorker::Context& ctx, const CCMessage::IMessage* initial) override ;
			int onMessage (CCWorker::Context& ctx, const CCMessage::IMessage& msg) override ;
			int onTimeout (CCWorker::Context& ctx, uint64_t timerId) override ;
		private:
			uint64_t mTimer = 0 ;
	};
}
#endif
