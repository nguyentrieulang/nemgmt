#include <time.h>
#include <stdarg.h>
#include <string.h>
#include <stdio.h>
#include <sys/stat.h>
#include "time_utils.h"
#include <sys/time.h>

namespace CCUtils {
	uint64_t TimeUtils::getCurrentTime(void){
        	clockid_t clk_id = CLOCK_MONOTONIC_RAW;
        	struct timespec current_time;
        	uint64_t eval_time = 0 ;
        	clock_gettime(clk_id, &current_time );
        	eval_time = current_time.tv_sec*1000000000 +  (current_time.tv_nsec ) ;
        	return eval_time ;
	}

	uint64_t TimeUtils::getCurrentTimeMs(void){
        	clockid_t clk_id = CLOCK_MONOTONIC_RAW;
        	struct timespec current_time;
        	uint64_t eval_time = 0 ;
        	clock_gettime(clk_id, &current_time );
        	eval_time = current_time.tv_sec*1000 +  (current_time.tv_nsec /1000000) ;
        	return eval_time ;
	}
	uint64_t TimeUtils::getCurrentTimeMics(void){
        	clockid_t clk_id = CLOCK_MONOTONIC_RAW;
        	struct timespec current_time;
        	uint64_t eval_time = 0 ;
        	clock_gettime(clk_id, &current_time );
        	eval_time = current_time.tv_sec*1000000 +  (current_time.tv_nsec /1000) ;
        	return eval_time ;
	}

	char* TimeUtils::getCurrentTimeStr (void) {
		static char buf_time[128] ;
		struct timeval mTime;
    		gettimeofday(&mTime, NULL);
   		struct tm st_tm = {0};
    		struct tm *ptm = localtime_r((const time_t *)&mTime.tv_sec, &st_tm);
   		snprintf(buf_time,128,"%04d_%02d_%02d_%02d_%02d_%02d", st_tm.tm_year+1900,st_tm.tm_mon+1, 
				st_tm.tm_mday,	st_tm.tm_hour, st_tm.tm_min,  st_tm.tm_sec);
		return buf_time ;

	}
}

