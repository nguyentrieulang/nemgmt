#ifndef NODE_MANAGEMENT_H_CCPLATFORM
#define NODE_MANAGEMENT_H_CCPLATFORM
#include "../lock/ILock.h"
#include "../thread/IThread.h"
#include "Node.h"
#include <map>

namespace CCNode {
	class NodeManagement {
		public:
			static NodeManagement* getInstance() ;
			static void initialize( NodeType type, uint32_t id ); 
			static int addNode(NodeType type,  uint32_t code, uint32_t id );
			void nodesStatusControl() ;

		private:
			NodeManagement ( NodeType type, uint32_t code, uint32_t id ) ;
			void start () ;
			void stop () ;
			int addNodeInfo(NodeType type,  uint32_t code, uint32_t id );

		//	void nodesStatusControl() ;
			Node*	mLocalNode ;
			std::map<NodeType,Node*> mRemoteNode ; 
			static NodeManagement* mInstancePtr ;
			static uint32_t mTCode ;
			static uint32_t mId ;
			static NodeType mType ;
			CCLock::ILock* mLock;
			CCThread::IThread* mThread ;
	};	
}
#endif
