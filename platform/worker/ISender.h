#ifndef ISENDER_H_CCPLATFORM
#define ISENDER_H_CCPLATFORM
#include "../message/IMessage.h"
#include "../peermgmt/IPeer.h"

namespace CCWorker {
	// Installed with WorkerManagement::SetSender. send() must not block for long.
	// The only re-entry it may cause is post() / create() (a synchronous loopback).
	class ISender {
		public:
			virtual ~ISender() = default;
			// >= 0 on success, < 0 on failure. Does not take ownership of msg.
			virtual int send(const CCPeer::IPeer& to, const CCMessage::IIPBaseMessage& msg) = 0;
	};
}
#endif
