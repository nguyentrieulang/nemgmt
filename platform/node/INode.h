#ifndef INODE_H_CCPLATFORM
#define INODE_H_CCPLATFORM
#include <stdint.h>

typedef enum {
	COMMON_NODE_TYPE = 0,
	OAM_NODE_TYPE = 1,
	IND_NODE_TYPE
} NodeType ;

namespace CCNode {
	class INode {
		public:
			INode( NodeType type, uint32_t id, uint32_t code ): mType(type), mId(id) , mTCode(code) {;};
			uint32_t getType() const { return mType ;} ;
		      	uint32_t getID () const { return mId ;};
			uint32_t getTCode() const { return mTCode ;} ;	
			virtual ~INode (){;} ;
		private:
			NodeType mType ;
			uint32_t mId ;
			uint32_t mTCode ;

	};
}

#endif
