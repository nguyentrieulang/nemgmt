#include <stdio.h>

#include <string>

#include "app.h"

namespace Cmdline {
	void openServerAction(App& app) {
		std::string ip, portText;
		if (!askText(app, "ip (empty: configured server)", ip)) return;
		if (!askText(app, "port (empty: configured server)", portText)) return;
		long long port = 0;
		if (!portText.empty() && !parseInteger(portText.c_str(), 1, 65535, port)) {
			badInput(app, "port must be a number from 1 to 65535");
			return;
		}
		// The old one first. A peer that cannot be closed now stays the current one.
		if (app.peer != 0) {
			const int rc = NEMGMT_API_closePeer(app.peer);
			if (rc != NEMGMT_OK) {
				printf("[cmdline] error closePeer: %s\n", NEMGMT_API_resultName(rc));
				return;
			}
			app.peer = 0;
		}
		openServer(app, ip.empty() ? nullptr : ip.c_str(), static_cast<uint16_t>(port));
	}

	void closeServerAction(App& app) {
		if (!needPeer(app)) return;
		const int rc = NEMGMT_API_closePeer(app.peer);
		if (rc != NEMGMT_OK) {
			printf("[cmdline] error closePeer: %s\n", NEMGMT_API_resultName(rc));
			return;
		}
		app.peer = 0;
		printf("[cmdline] server closed\n");
	}

	void onlineAction(App& app) {
		if (!needPeer(app)) return;
		int online = 0;
		const int rc = NEMGMT_API_isOnline(app.peer, &online);
		if (rc != NEMGMT_OK) printf("[cmdline] error isOnline: %s\n", NEMGMT_API_resultName(rc));
		else printf("[cmdline] online: %s\n", online != 0 ? "yes" : "no");
	}

	void deviceInfoAction(App& app) {
		if (!needPeer(app)) return;
		if (!run(app, "getDeviceInfo", [&app] { return NEMGMT_API_getDeviceInfo(app.peer, onDeviceInfo, nullptr); }))
			return;
		const nemgmt_device_info_t& info = resultSlot().data.info;
		printf("[cmdline] device info: fwVersion %s\n", info.has_fw_version != 0 ? info.fw_version : "unknown");
	}
}
