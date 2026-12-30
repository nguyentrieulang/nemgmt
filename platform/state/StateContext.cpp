#include <unistd.h>
#include <stdlib.h>
#include "StateContext.h"

namespace CCState {
	StateContext::StateContext () {
		mState = nullptr;
	} 
	StateContext::~StateContext () {
	
	}
	void StateContext::setState (std::unique_ptr<IState> state) {
		mState = std::move(state) ;
	}
	int16_t StateContext::getCurrentStateId () {

		if ( mState == nullptr ) return -1 ;
		return mState->getStateId () ;
	}
	void StateContext::stateHandle () {
		if ( mState != nullptr ) 
			mState->stateHandle () ;
	}
}
