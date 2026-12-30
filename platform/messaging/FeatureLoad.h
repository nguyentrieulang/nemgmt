#ifndef FEATURE_LOAD_H_NEMGMT
#define FEATURE_LOAD_H_NEMGMT
#include <stdint.h>

namespace CCMessaging {
	// Result of a load function. kOff: enabled is false, nothing was touched; a module loaded before
	// keeps running (turn it off with stop...() and unload...()).
	enum class LoadResult : uint8_t { kOn, kOff, kFailed };
}
#endif
