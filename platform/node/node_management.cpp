#include "node_management.h"
#include "../log/ILog.h"
#include "../utils/utils.h"
using namespace CCThread ;
using namespace CCLock ;
namespace CCNode {
	void* nodeManagementThread ( void*  args) {
		IThread* nodeMgmtThread = (IThread*) args;
		NodeManagement* nodeMgmt = (NodeManagement*) nodeMgmtThread->getUsrData ();
		while ( nodeMgmtThread->getStatus() == THREAD_RUNNING ) {
			nodeMgmt->nodesStatusControl() ;
			usleep(1000000) ;
		}

		delete nodeMgmtThread;
		return NULL;

	}
	NodeManagement::NodeManagement (NodeType type,  uint32_t code, uint32_t id ) {
		mLock = LockFactory::createLock(MUTEX_LOCK) ;
		mThread = ThreadFactory::createThread(NORMAL_PTHREAD, nodeManagementThread,this, NULL,0 ) ;
 ;
		mLocalNode = new Node(type, id, code, SERVER_NODE ) ;
		;
	}
	NodeManagement* NodeManagement::getInstance() {
		if ( mInstancePtr == NULL ) 
			initialize (mType,  mId) ;
		return mInstancePtr ;
	}
	void NodeManagement::initialize( NodeType type, uint32_t id ){
		if ( mInstancePtr == NULL ) {
			mTCode = uint32_generator() ;
			mId = id ;
			mType = type ;
			mInstancePtr = new NodeManagement(type, mTCode,id) ;
		}
	}
	void NodeManagement::start ()  {
		if ( mThread != NULL ) 
			mThread->start() ;		
	}
	void NodeManagement::stop () {
		mThread->stop() ;
		;
	}	
	int NodeManagement::addNodeInfo(NodeType type,  uint32_t code, uint32_t id ){
		int rtn = 0 ;
		Node* node = NULL ;
		std::map<NodeType,Node*>::iterator it ;

		mLock->lock () ;
		
		it = mRemoteNode.find(type) ;
		if ( it != mRemoteNode.end() ) {
			node = it->second ;
			if ( node->getStatus() == DISCONNECT_STATUS ) {
				//Handler add new node callback 
			//	if ( node->getNodeRole() == 
			} else {
				if ( node->getTCode() != code ) {
					//Handler renew node 

				}
			}
		} else {
			Node* node =  new Node(type, id, code, CLIENT_NODE ) ;
			mRemoteNode.insert(std::pair<NodeType,Node*>(type, node ));


	//		   Session* session = new Session(transportId, deviceId) ;
          //              mControlSessionInfo.insert(std::pair<int,Session*>(transportId, session));
			

		}

		mLock->unlock() ;	
		return rtn ;
		/*
		 *
		 *     Session* session = NULL ;
                std::map<int , Session*>::iterator it;
                mSessionLock->lock() ;
        it = mControlSessionInfo.find(sessionHandle) ;
                if ( it != mControlSessionInfo.end ()) {
                        mSessionLock->unlock() ;
                        return (*it).second ;
                }
           else
           {
             mSessionLock->unlock() ;
             return NULL;
           }

	mLock->unlock() ;	
		 *
		 */

	}

	int NodeManagement::addNode(NodeType type,  uint32_t code, uint32_t id ){
		return NodeManagement::getInstance()->addNodeInfo(type, code, id) ;	
	}

	void NodeManagement::nodesStatusControl() {
		std::map<NodeType,Node*>::iterator it ;
		std::map<NodeType,Node*>::iterator it_next ;

		mLock->lock () ;
		for ( it = mRemoteNode.begin() ; it != mRemoteNode.end () ; it=it_next ) {
			++it_next ;
			(*it).second->updateRetry() ;
                        if ((*it).second->isExpired() ) {
                              //  (*it).second->expiredProcessing() ;
				if ( (*it).second->getNodeRole() == CLIENT_NODE ){
                              		mRemoteNode.erase(it) ;
			      	} 
			      	else
					(*it).second->setStatus(DISCONNECT_STATUS) ;
                        } else {
				if ( (*it).second->getStatus()== DISCONNECT_STATUS) {
					//Send register 
				} else {
					if ( (*it).second->getID() > mId) {
						//Send heart beat
					}
				}
			}

		}
		mLock->unlock() ;	
		/*
		 *
		 *      std::map<uint16_t , ICommand*> ::iterator it_next;
                mTransactionLock->lock();
                for (it=mTransaction.begin(), it_next = it ; it!=mTransaction.cend(); it=it_next){
                        ++it_next ;
                        if ((*it).second->isExpired() == SDK_EXPIRED) {
                                (*it).second->expiredProcessing() ;
                                 mTransaction.erase(it) ;
                        }
                }


		    std::map<int , Session*>::iterator it;
                Session* session;
                mSessionLock->lock() ;
                if ( TransportManagement::getInstance()->getInitStatus () > 0 ){
                        LogPrint("Transport Initialize: ON\n") ;
                } else  LogPrint("Transport Initialize: OFF\n") ;

                LogPrint("Total session: %d\n", mControlSessionInfo.size() ) ;
                for (it=mControlSessionInfo.begin(); it!=mControlSessionInfo.end(); ++it){
                        session = (*it).second  ;
                        if ( session == NULL ) {
                                LogPrint("       SessionID(%d) - DeviceUID(null)\n", (*it).first ) ;

                        } else
                                LogPrint("       SessionID(%d) - DeviceUID(%s)\n", (*it).first, (*it).second->getDeviceId()  ) ;

                }
                mSessionLock->unlock() ;
 		*/
	}

	NodeManagement* NodeManagement::mInstancePtr = NULL ;
	uint32_t NodeManagement::mTCode = 0 ;
	uint32_t NodeManagement::mId = 0;
	NodeType NodeManagement::mType = COMMON_NODE_TYPE ;

}

