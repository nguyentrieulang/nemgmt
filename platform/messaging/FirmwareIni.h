#ifndef FIRMWARE_INI_H_CCPLATFORM
#define FIRMWARE_INI_H_CCPLATFORM
#include <string>
#include "FirmwareFeature.h"

namespace CCMessaging {
	// Server keys of [fwupdate]: enabled, dir (absolute), version ("a.b.c"), max_image_mb (1..1024),
	// session_timeout_s (1..86400). The client keys of the section are skipped; any other key is
	// warned about and skipped. A file without the section changes nothing. false (reason logged):
	// the file cannot be read or a value is invalid; cfg is then unchanged. Never throws.
	bool readFirmwareIni(const std::string& path, FirmwareConfig& cfg);
}
#endif
