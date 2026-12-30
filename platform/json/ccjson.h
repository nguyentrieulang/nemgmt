#ifndef CCJSON_H_HGJHWGEWNBWNMBWNMEBWMNBWMNEBWMNEBMW_591526082025
#define CCJSON_H_HGJHWGEWNBWNMBWNMEBWMNBWMNEBWMNEBMW_591526082025
#include <stdint.h>

int jsonGetAeId ( const char*  messResp, char* aeId, int size);
int jsonGetStringField (const  char*  messResp,char* fieldName, char* fieldValue, int size); 
int sdkJsonGetInfoMsg (  char*  messResp, char* fieldName, int & info  );
#endif
