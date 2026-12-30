#include "Node.h"
#include "../utils/utils.h"

using namespace CCUtils ;

namespace CCNode {
	Node::Node ( NodeType type, uint32_t id, uint32_t code , NodeRoleType nodeRole ):INode ( type, id, code )  {
		mRetry = 0 ;
		mNodeRole = nodeRole ;

	};
	Node::~Node () {
		;
	}


	void Node::updateRetry () {
		if ( mRetry <= NODE_MAX_RETRY ) 
			mRetry++ ;
	}

	void Node::cleanRetry () {
		if ( mRetry <= NODE_MAX_RETRY ) 
			mRetry = 0 ;
	}
	bool Node::isExpired () {
		return ( mRetry > NODE_MAX_RETRY ) ;
	}

}
