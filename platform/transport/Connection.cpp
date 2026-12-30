#include "IConnection.h"
#include "UDPConnection.h"
#include <stdint.h>
#include <stdio.h>

namespace CCTransport {
	IConnection* ConnectionFactory::createConnection(ConnectionType connType, char* ip, int16_t port, Receivecb_fp cb){
		switch ( connType ) {
			case UDP_TYPE:
				return (IConnection*) ( new UDPConnection( ip, port, cb )) ; 
				break ;
			default:
				return NULL ;
		}		
	}	
}
