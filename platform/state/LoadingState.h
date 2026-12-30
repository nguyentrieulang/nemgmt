#ifndef LOADINGSTATE_H_HGDHGSDJSJNMNAMBSM
#define LOADINGSTATE_H_HGDHGSDJSJNMNAMBSM

#include <stdint.h>
#include <string>
#include <map>
#include "IState.h"
#include "State.h"
#include "../ini/ConfigLoad.h"
//#define CONFIG_PATH_LENGTH	512

namespace CCState {
	class LoadingState: public IState { 
		public:
			LoadingState( char* config_path ) ; 
			void stateHandle () ;
			~ LoadingState () ;
		private :
			std::string mConfigPath;
			INICfg::DbLoadingConfig* mDbConfig ;					
			

	};
}

#endif
