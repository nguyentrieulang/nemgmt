#ifndef ICONNECTION_H_CCPLATFORM
#define ICONNECTION_H_CCPLATFORM
#include <stdint.h>

typedef enum {
	INIT_STATE,
	CONNECTING_STATE,
	CONNECTED_STATE,
	DISCONNECTED_STATE
} ConnectionState ;

typedef enum {
	UDP_TYPE,
	UNIX_TYPE,
	TCP_TYPE,
	SCTP_TYPE
} ConnectionType ;


typedef void (* Receivecb_fp) ( uint8_t* buf, int len,  uint32_t ip, int16_t port ) ; 

namespace CCTransport {
	class IConnection {
		public:
			virtual int Bind () = 0  ;
			virtual int SendData (uint8_t* buf, int len, int port, uint32_t ip ) = 0; 
			virtual int ReceiveData	(uint8_t* buf, int len ) = 0 ;
			virtual ~IConnection () { ;} ;
			ConnectionState getState() const { return mState;} ;
			void	setState(ConnectionState state) { mState = state ;} ;
		private:
			ConnectionState mState ;
	};

	class ConnectionFactory
        {
                public:
                static IConnection* createConnection(ConnectionType connType, char* ip, int16_t port, Receivecb_fp) ;
        };

}

#endif
