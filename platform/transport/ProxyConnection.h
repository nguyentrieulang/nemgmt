#ifndef PROXYCONNECTION_H_CCPLATFORM
#define PROXYCONNECTION_H_CCPLATFORM

#include "IConnection.h"

namespace CCTransport {
	class ProxyConnection: public IConnection{
		public:
			ProxyConnection ( IConnection* connection ) ;
			~ProxyConnection() ;
			int Bind ()  ;
			int SendData (uint8_t* buf, int len, int port, uint32_t ip ) ; 
			int ReceiveData	(uint8_t* buf, int len )  ;

		private:
			IConnection* mConn; 
	};
}

#endif
