#ifndef TIME_UTILS_H_CPPPLATFORM
#define TIME_UTILS_H_CPPPLATFORM
#include <unistd.h>

#include <stdint.h>
namespace CCUtils {
	class TimeUtils {
		public:
			static uint64_t getCurrentTime(void) ;
			static uint64_t getCurrentTimeMs(void);
			static char* getCurrentTimeStr (void) ;
			static uint64_t getCurrentTimeMics(void);
	};
}

#endif 
