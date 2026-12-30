#ifndef FW_MGMT_CONFIG_H_CCPLATFORM
#define FW_MGMT_CONFIG_H_CCPLATFORM
#include <stdint.h>
#include <functional>
#include <memory>
#include "IFirmwareStore.h"

// Apart from FirmwareTypes.h so that the command layer does not see the store.
namespace CCFirmware {
	struct FwMgmtConfig {                    // a zero limit takes its default
		std::shared_ptr<IFirmwareStore> store;       // required
		std::function<uint32_t()>       random32;    // required; may throw; any thread
		uint32_t maxImageSize     = 128u * 1024u * 1024u;
		uint64_t sessionTimeoutMs = 300000;          // from the end of the store open up to FwUpdateApply
	};
}
#endif
