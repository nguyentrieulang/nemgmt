#ifndef UDPCONNECTION_H_CCPLATFORM
#define UDPCONNECTION_H_CCPLATFORM

#include "IConnection.h"

namespace CCTransport {
	class UDPConnection: public IConnection {
		public:
			UDPConnection(char* ip, int16_t port, Receivecb_fp cb  ) ;
			int Bind () ;
			//int SendData(uint8_t* buf, int len ) ;
			int SendData (uint8_t* buf, int len, int port, uint32_t ip ) ;
			int ReceiveData	(uint8_t* buf, int len ) ;
		//	ConnectionState getState()  ;
		//	void	setState(ConnectionState state) ;

			~UDPConnection () ;
			Receivecb_fp mCb ;

		private:
			char	mIP[256];
			int16_t mPort ;
			int 	mFd;
			//UdpReceiveCB mCb ;
	};	
}
#endif
