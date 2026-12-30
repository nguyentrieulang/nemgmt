#include <stdio.h>
#include <stdlib.h>
#include <sys/types.h>
#include <sys/socket.h>
#include <netdb.h>
#include <unistd.h>
#include <arpa/inet.h>
#include <strings.h>
#include <string.h>

#include "UDPConnection.h"
#include "../thread/IThread.h"
#include "../log/ILog.h"

using namespace CCThread ;
namespace CCTransport {

	void* udpRecv ( void* usrPtr) {
		uint8_t buf[2048] ;
		int bufLen  = 0 ;
		int receivLen = 0 ;
		IThread* thread = (IThread*) usrPtr;
		UDPConnection* conn = (UDPConnection*) thread->getUsrData() ;

		if ( conn != NULL ) {
			while ( thread->getStatus() == THREAD_RUNNING ) {
				bufLen = 2048 ;
				receivLen = 0 ;
				if ( conn->getState() == CONNECTED_STATE ) {
					receivLen = conn->ReceiveData(buf, bufLen ) ;
					if ( receivLen > 0 ) {
						;
					//	if ( conn->mCb != NULL ) 
					//		conn->mCb(buf, receivLen) ;
					}
				}
				if ( conn->getState() == DISCONNECTED_STATE ) {
					//delete conn ;
					break ;
				}
				if ( receivLen ==0 ) 
					usleep(50000) ;
			}
		}
		delete thread ;
		return NULL ;

	}

	UDPConnection::UDPConnection (char* ip, int16_t port, Receivecb_fp cb ) {
		snprintf(mIP,256, "%s", ip ) ;
		mPort = port ;
		mCb = cb;
		mFd = socket(AF_INET, SOCK_DGRAM, 0);
		setState(INIT_STATE ) ;


	}
	int UDPConnection::ReceiveData (uint8_t* buf, int inputlen ) {
		struct sockaddr_in addr ; 
		int len = sizeof( struct sockaddr_in ) ;
		uint32_t ip ;
		uint32_t port ;

	                int size = recvfrom ( mFd, buf, inputlen, MSG_WAITALL,
                                ( struct sockaddr *)&addr,(socklen_t *) &len);
                        if ( size > 0 && mCb != NULL ) {
				ip =  addr.sin_addr.s_addr;
				port = ntohs(addr.sin_port);
				mCb(buf, size, ip, port );
                        }


		return size ;
	}
	int UDPConnection::Bind () {
		int reuse = 1 ;
        	int ret = -1 ;
		struct sockaddr_in      serverAddr;
		IThread* thread = NULL;

		if ( mFd < 0 ) return ret ;
		ret = setsockopt(mFd, SOL_SOCKET, SO_REUSEADDR, &reuse, sizeof( int ) )   ;
                if ( ret < 0 ) {
                        LogPrint(DEBUG_LOG, "Set socket option SO_REUSE ADDR failure");
                        perror( "Set socket option SO_REUSE ADDR failure: ") ;
                        abort() ;
                }

                ret = setsockopt(mFd, SOL_SOCKET, SO_REUSEPORT, &reuse, sizeof( int ) )   ;
                if ( ret < 0 ){
                        LogPrint(DEBUG_LOG, "Set socket option SO_REUSE PORT failure");
                        perror( "Set socket option SO_REUSE PORT failure: ") ;
                        abort() ;
                }

		bzero((void *)&serverAddr, sizeof(serverAddr));
                serverAddr.sin_family = AF_INET;
            	inet_pton(AF_INET, mIP, &(serverAddr.sin_addr.s_addr ));;
                serverAddr.sin_port = htons(mPort);

		ret = bind(mFd , (struct sockaddr *)&serverAddr, sizeof(serverAddr)) ;
               	if ( ret  == -1){
                              //  close(mFd ) ;
                              //  vs_memory_free(conn) ;
                              //  vs_log_print(VS_LOG_CRIT,"Bind socket failt: %s", strerror(errno)) ;
                                perror("Bind socket failt: ");
                                abort() ;
                } else {
			setState(CONNECTED_STATE) ;
			thread = CCThread::ThreadFactory::createThread(NORMAL_PTHREAD,udpRecv,this, NULL, 0 ) ; 
			if ( thread != NULL ) 	
				thread->start () ;
		}
		return 0 ;
	}
	int UDPConnection::SendData (uint8_t* buf, int len, int port, uint32_t ip ) {
		struct sockaddr_in      servaddr;
		int ret = 0 ;
		memset(&servaddr, 0, sizeof(servaddr));

    		// Filling server information
    		servaddr.sin_family = AF_INET;
    		servaddr.sin_port = htons(port);
    		servaddr.sin_addr.s_addr = ip;
		ret = sendto(mFd, buf, len, MSG_CONFIRM, (const struct sockaddr *) &servaddr, sizeof(servaddr));

		return ret ;
	}
	UDPConnection::~UDPConnection () {
		if ( mFd < 0 )
		       close(mFd ) ;	

	}
}
