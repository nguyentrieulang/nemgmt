#ifndef FW_CLIENT_INI_H_CCPLATFORM
#define FW_CLIENT_INI_H_CCPLATFORM
#include <string>
#include "../command/FwUpdateCommand.h"

// Apart from FirmwareIni.h: the client needs no firmwaremgmt header.
namespace CCMessaging {
	// [fwupdate] reply_timeout_ms, open_timeout_ms, busy_retries, busy_retry_ms, max_resends,
	// block_size. A missing section or key keeps the value in options. false (options unchanged,
	// reason logged): the file cannot be read or a value is bad. Never throws.
	bool readFwClientIni(const std::string& path, CCCommand::FwUpdateOptions& options);
}
#endif
