#ifndef FW_MSG_IDS_H_CCPLATFORM
#define FW_MSG_IDS_H_CCPLATFORM
#include <stddef.h>
#include <stdint.h>
#include "IMessage.h"

// Result codes and size limits of the firmware update protocol, version 2.
// The MSG_FW_*_ID macros are in IMessage.h.
namespace CCMessage {
	// One type for every reply and the notify. A received value outside this list is kept as is
	// and treated as a failure.
	enum class FwResult : uint8_t {
		Ok = 0, Busy = 1, WrongBlock = 2, WriteFail = 3, DataInvalid = 4, UnknownSession = 5,
		CrcMismatch = 6, ApplyFail = 7, UnfinishImage = 8, Ongoing = 9, Idle = 10, Receiving = 11,
		VersionInvalid = 12     // open refused: not newer than the running version
	};

	constexpr size_t kFwDataFixedSize = 14;     // session 8 + block 4 + dataLength 2
	constexpr size_t kFwMaxBlockData  = 2020;   // 2048 - 14 (header) - 14

	// Text of a result for logs and the console; "unknown" for a value outside the list.
	inline const char* fwResultName(FwResult r) {
		switch (r) {
			case FwResult::Ok:             return "ok";
			case FwResult::Busy:           return "busy";
			case FwResult::WrongBlock:     return "wrong block";
			case FwResult::WriteFail:      return "write fail";
			case FwResult::DataInvalid:    return "data invalid";
			case FwResult::UnknownSession: return "unknown session";
			case FwResult::CrcMismatch:    return "crc mismatch";
			case FwResult::ApplyFail:      return "apply fail";
			case FwResult::UnfinishImage:  return "unfinished image";
			case FwResult::Ongoing:        return "ongoing";
			case FwResult::Idle:           return "idle";
			case FwResult::Receiving:      return "receiving";
			case FwResult::VersionInvalid: return "version invalid";
		}
		return "unknown";
	}
}
#endif
