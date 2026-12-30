#ifndef DBLOADINGCONFIG_H_AJHSAKJSHKAJSMBNDMNFMD
#define DBLOADINGCONFIG_H_AJHSAKJSHKAJSMBNDMNFMD 
#include <stdint.h>
#include <string>
namespace INICfg {
	 class DbLoadingConfig {
		public:
			DbLoadingConfig ( char* config_path ) ;
			~DbLoadingConfig () ;
			std::string getValue (std::string part,  std::string key) ;
		private:
			void* mIni ;
			std::string mConfigPath;

	};
}

#endif 
