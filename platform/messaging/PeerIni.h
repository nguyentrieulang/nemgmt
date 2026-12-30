#ifndef PEER_INI_H_CCPLATFORM
#define PEER_INI_H_CCPLATFORM
#include <string>
#include "PeerFeature.h"

namespace CCMessaging {
	// Section [peer]. An absent section or key keeps the value; an unknown key is ignored with a
	// warning. false (reason logged, cfg unchanged): the file cannot be read or a value is invalid.
	// Never throws.
	bool readPeerIni(const std::string& path, PeerConfig& cfg);
}
#endif
