#ifndef STATECONTEXT_H_AHGJHAGSJGAJ
#define STATECONTEXT_H_AHGJHAGSJGAJ
#include <stdint.h>
#include "IState.h"
#include <memory>


namespace CCState {
	class StateContext {
		public:
			StateContext () ;
			~ StateContext () ;
			void setState (std::unique_ptr<IState> state) ;
			int16_t getCurrentStateId () ;
			void stateHandle () ;
		private:
			std::unique_ptr<IState>	mState ;

	};	
}
#endif 
