#include "LoadingState.h"
#include <string>
#include <iostream>
#include <filesystem>
#include <filesystem>
#include "inicpp.h"

namespace CCState {
	LoadingState::LoadingState(char* config_path) {
		if ( config_path != NULL ) {
			mConfigPath = std::string(config_path);
			mDbConfig = new INICfg::DbLoadingConfig (config_path);	
		}
	}
	void LoadingState::stateHandle (){
			;
	}
	LoadingState::~LoadingState() {
		if ( mDbConfig != nullptr ){ 
			delete mDbConfig ;
			mDbConfig = nullptr ;
		}
	}
}
