#ifndef IFIRMWARE_STORE_H_CCPLATFORM
#define IFIRMWARE_STORE_H_CCPLATFORM
#include <stddef.h>
#include <stdint.h>
#include <atomic>
#include "FirmwareTypes.h"

namespace CCFirmware {
	// Storage behind a firmware update, called by FirmwareMgmt only. No method throws.
	// begin/write/verify/apply run on blocking-pool threads, discard on a pool thread, the cleaner
	// thread, or the main thread (Init). Never two at the same time. Every blocking call inside
	// needs its own timeout.
	class IFirmwareStore {
		public:
			virtual ~IFirmwareStore() = default;
			virtual FwStoreResult begin(uint32_t length) = 0;    // room for length bytes, drops any staged image
			virtual FwStoreResult write(uint32_t offset, const uint8_t* data, size_t len) = 0;
			virtual FwStoreResult verify(uint32_t length, uint32_t crc, const std::atomic<bool>& cancel) = 0;
			virtual FwStoreResult apply(uint32_t version) = 0;   // all or nothing
			virtual FwStoreResult discard() = 0;                 // valid with nothing staged
			virtual uint32_t      runningVersion() = 0;          // called once by Init
	};
}
#endif
