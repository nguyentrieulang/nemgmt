#ifndef ISTATE_H_AJMNMBDMNSBDNMS
#define ISTATE_H_AJMNMBDMNSBDNMS

#include <stdint.h>

namespace CCState {
	class IState { 
		public:
			virtual ~IState () = default ;
			int16_t getStateId() { return mStateId ;};
			virtual void stateHandle () =0 ;
		private :
			void setStateId ( int16_t state) { mStateId = state;} 
			int16_t mStateId ;
			

	};
}

#endif
