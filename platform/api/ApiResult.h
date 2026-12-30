#ifndef API_RESULT_H_NEMGMT
#define API_RESULT_H_NEMGMT
#include <stdint.h>
#include "../command/DeviceCommandTypes.h"
#include "../command/FwUpdateCommand.h"
#include "../command/GetDeviceInfoCommand.h"
#include "../command/PerfPollCommand.h"
#include "../../include/nemgmt_define.h"

// Internal to platform/api: results and versions of the platform as the public header has them.
// Nothing here allocates or throws.
namespace CCApi {
	int toResult(CCCommand::DeviceResult r) noexcept;
	int toResult(CCCommand::DeviceInfoResult r) noexcept;
	int toResult(CCCommand::PerfPollResult r) noexcept;
	int toResult(CCCommand::FwOutcome o, bool stopping) noexcept;
	// "a.b.c"
	void formatVersion(char (&out)[NEMGMT_VERSION_TEXT_MAX], uint32_t version) noexcept;
}
#endif
