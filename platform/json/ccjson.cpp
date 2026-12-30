#include "general_define.h"
#include "ccjson.h"
#include "json.hpp"


using namespace std ;
using namespace nlohmann;



int jsonGetAeId (const  char*  messResp, char* aeId, int size) {
	int rtn = FAIL_RT ;
	json messJsonResp = json::parse(messResp);
	bool isaeId = messJsonResp.contains("aeId");
	if ( isaeId == 1)
	{
		string AE_ID = messJsonResp["aeId"];
		strncpy (aeId, AE_ID.c_str(), size);
		rtn = SUCCESS_RT ;
	}
	return rtn ;
}

int jsonGetStringField (const  char*  messResp,char* fieldName, char* fieldValue, int size) {
	int rtn = FAIL_RT ;
	if ( messResp == nullptr || fieldName == nullptr || fieldValue == nullptr ) 
		return rtn ;
	json messJsonResp = json::parse(messResp);
	bool isFieldName = messJsonResp.contains(fieldName);
	if ( isFieldName == 1)
	{
		string field = messJsonResp[fieldName];
		strncpy (fieldValue, field.c_str(), size);
		rtn = SUCCESS_RT ;
	}
	return rtn ;
}


int sdkJsonGetInfoMsg (  char*  messResp, char* fieldName, int & info  ) {
	int rtn = FAIL_RT ;
	json messJsonResp = json::parse(messResp);
	bool isStatus = messJsonResp.contains(fieldName);
	if (isStatus == 1){
		info = messJsonResp[fieldName];
		rtn = SUCCESS_RT ;

	}
	return rtn ;

}


