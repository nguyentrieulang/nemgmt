#include "DbLoadingConfig.h"
#include <string>
#include <iostream>
#include <filesystem>
#include <filesystem>
#include "inicpp.h"


namespace INICfg {
	DbLoadingConfig::DbLoadingConfig ( char* config_path) {
		ini::IniFile* pIni = NULL ;
		if ( config_path != NULL ) {
			mConfigPath = std::string(config_path);
			mIni = nullptr ;	
			if ( std::filesystem::exists(mConfigPath) 
				&& std::filesystem::is_regular_file(mConfigPath) 
				&& (mIni != nullptr)){
				
				pIni = new ini::IniFile;
				pIni->load(mConfigPath) ; 
				mIni = pIni ;	

			}
		}
	};
	DbLoadingConfig::~DbLoadingConfig () {
		ini::IniFile* pIni = NULL ;
		if ( mIni != nullptr ){ 
			ini::IniFile* pIni = (ini::IniFile*)mIni   ;
			delete pIni ;
			mIni = nullptr ;
		}

	};
	std::string DbLoadingConfig::getValue (std::string part,  std::string key) {
		ini::IniFile* pIni = NULL ;
		if ( mIni != nullptr ) {
			ini::IniFile* pIni = (ini::IniFile*)mIni   ;
			(*pIni)[part][key].as<std::string>();
		}
		return nullptr ;
	};


};
