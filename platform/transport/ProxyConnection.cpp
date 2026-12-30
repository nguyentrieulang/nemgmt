#include "ProxyConnection.h"
#include <stdint.h>
#include <stdio.h>

namespace CCTransport {
	ProxyConnection::ProxyConnection (IConnection* connection) {
		mConn = connection ;
	};
	ProxyConnection::~ProxyConnection() {
		if ( mConn != NULL ) 
			delete mConn ;
	}
	int ProxyConnection::Bind () {
		if ( mConn != NULL ) 
			return mConn->Bind () ;
		return -1 ;
	}
	int ProxyConnection::SendData (uint8_t* buf, int len, int port, uint32_t ip ) {
		if ( mConn != NULL ){ 
			return mConn->SendData (buf, len, port, ip) ;
		}
		return -1 ;

	}
	int ProxyConnection::ReceiveData(uint8_t* buf, int len )  {
		if ( mConn != NULL ) 
			return mConn->ReceiveData (buf, len) ;
		return -1 ;

	}

		
}
