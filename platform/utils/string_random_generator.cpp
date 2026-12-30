#include "string_random_generator.h"
#include <string.h>
#include <string>
#include <ctime>
#include <cstdlib>

char* random_string (int length) {
	const char charset[] = "abcdefghijklmnopqrstuvwxyz"
        	"ABCDEFGHIJKLMNOPQRSTUVWXYZ"
		"0123456789";
    size_t charset_size = sizeof(charset) - 1;
    char *str = (char*) malloc(length + 1); 
    if (!str) return NULL;
    srand((unsigned int)time(NULL));;
    for (size_t i = 0; i < length; i++) {
        int key = rand() % charset_size;
        str[i] = charset[key];
    }
    str[length] = '\0';
    return str;
}
