#ifndef FILE_FIRMWARE_STORE_H_CCPLATFORM
#define FILE_FIRMWARE_STORE_H_CCPLATFORM
#include <stddef.h>
#include <stdint.h>
#include <atomic>
#include <string>
#include "IFirmwareStore.h"

namespace CCFirmware {
	struct FileFirmwareStoreConfig {
		std::string dir;                                 // absolute
		uint32_t defaultVersion = 0;                     // used when running.version does not exist
		uint32_t maxImageSize   = 128u * 1024u * 1024u;
		uint64_t reserveBytes   = 16u * 1024u * 1024u;   // free space that must remain
	};

	// The default store. IT ONLY WRITES FILES AND INSTALLS NOTHING: apply() renames the image to
	// current.img and records its version in running.version. A device that has to install it must
	// give its own IFirmwareStore, or it reports the new version while it still runs the old one.
	// One process per directory, enforced by a lock on the directory. The app must ignore SIGXFSZ,
	// so that a file size limit is reported as kNoSpace instead of killing the process.
	// Calls are serialised by FirmwareMgmt. Every file has a fixed name and is reached through a
	// descriptor of the directory.
	class FileFirmwareStore final : public IFirmwareStore {
		public:
			explicit FileFirmwareStore(FileFirmwareStoreConfig cfg);
			~FileFirmwareStore() override;               // closes descriptors (unlocks), deletes nothing
			FileFirmwareStore(const FileFirmwareStore&) = delete;
			FileFirmwareStore& operator=(const FileFirmwareStore&) = delete;
			// Main thread, once, before any other call. Checks (creates) and locks dir, reads
			// running.version.
			// false: the reason has been logged.
			bool open();
			FwStoreResult begin(uint32_t length) override;
			FwStoreResult write(uint32_t offset, const uint8_t* data, size_t len) override;
			FwStoreResult verify(uint32_t length, uint32_t crc, const std::atomic<bool>& cancel) override;
			FwStoreResult apply(uint32_t version) override;
			FwStoreResult discard() override;
			uint32_t runningVersion() override;          // the value read by open()
		private:
			bool prepareDir();
			bool readRunningVersion();
			bool writeVersionTmp(uint32_t ver);
			void closeStaged();

			FileFirmwareStoreConfig mCfg;
			int mDirFd = -1, mFd = -1;                   // mFd: staged.img
			uint32_t mSize = 0, mRunning = 0;
			bool mVerified = false;
	};
}
#endif
