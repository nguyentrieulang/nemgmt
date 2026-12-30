#ifndef NODE_H_CCPLATFORM
#define NODE_H_CCPLATFORM 
#include <stdint.h>
#include "INode.h"

#define NODE_MAX_RETRY 3 
typedef enum {
	DISCONNECT_STATUS = 0 ,
	CONNECTED_STATUS = 1
} NodeStatusType ;
typedef enum {
	SERVER_NODE = 0 ,
	CLIENT_NODE = 1 
} NodeRoleType  ;
namespace CCNode {
	class Node: public INode {
		public:
			Node (NodeType type, uint32_t id, uint32_t code, NodeRoleType nodeRoleType )  ;
			uint32_t getIP() const { return mIP; };
			int	getPort () const  { return mPort;} ;
			void setIP( uint32_t ip ) { mIP = ip ; } ;
			void setPort( int port ) { mPort = port ;};
			~Node() ;
			void updateRetry () ;
			void cleanRetry() ;
			bool isExpired () ;
			void setStatus ( NodeStatusType status ) {
				mStatus = status ;
			}
			NodeStatusType getStatus () const { return mStatus ;} ;
		
			void setNodeRole( NodeRoleType nodeRole ) { mNodeRole = nodeRole; };
			NodeRoleType getNodeRole() const { return mNodeRole ;} ;	
		private:
			int	mPort;
			uint32_t mIP;
			uint32_t mRetry ;
			NodeStatusType mStatus ;
			NodeRoleType mNodeRole ;
				
	};
}
#endif

