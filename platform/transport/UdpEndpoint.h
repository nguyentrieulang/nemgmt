#ifndef UDP_ENDPOINT_H_CCPLATFORM
#define UDP_ENDPOINT_H_CCPLATFORM
#include <memory>
#include <string>
#include "../lock/ILock.h"
#include "../log/LogRateLimit.h"
#include "IEndpoint.h"
#include "RxThread.h"

namespace CCTransport {
	// A UDP socket bound to ip:port with a stoppable receive thread.
	// Addresses are udpAddress() values. Datagrams over kMaxPayload are dropped on receive.
	class UdpEndpoint : public IEndpoint {
		public:
			UdpEndpoint(const std::string& ip, uint16_t port);
			~UdpEndpoint() override;
			bool open(RxCallback onReceive) override;
			int  sendTo(const uint8_t* buf, int len, uint64_t addr) override;
			void close() override;
			const char* kind() const override { return "udp"; }

		private:
			void onReadable();       // receive thread

			const std::string mIp;
			const uint16_t mPort;
			std::unique_ptr<CCLock::ILock> mLock;   // guards mFd and mState, never held around the callback
			int mFd = -1;
			enum class State { Fresh, Open, Closed } mState = State::Fresh;
			RxCallback mCallback;    // set before the thread starts, read only by it
			CCLog::LogRateLimit mOversizeLimit;   // receive thread only
			CCLog::LogRateLimit mSendFailLimit;   // guarded by mLock
			RxThread mRx;
	};
}
#endif
