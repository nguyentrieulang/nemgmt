#ifndef SAMPLE_MSG_H_NEMGMT
#define SAMPLE_MSG_H_NEMGMT

#include "IMessage.h"
namespace CCMessage {
	class SampleMsg: public IIPBaseMessage {
		public:
			SampleMsg();
			~SampleMsg() ;
			int decode (uint8_t buf[], uint16_t len ); 
			int encode (uint8_t buf[], uint16_t len) const ;									

		private:
		
	};
}
#endif
