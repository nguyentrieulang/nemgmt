#include <stdio.h>

#include <string>

#include "nemgmt_main_menu.h"

namespace Cmdline {
	nemgmt_prompt_t* nemgmt_open_server_request_handler(uint32_t, void* user_data) {
		App& app = appOf(user_data);
		std::string ip, portText;
		if (!askText(app, "ip (empty: configured server)", ip)) return NULL;
		if (!askText(app, "port (empty: configured server)", portText)) return NULL;
		long long port = 0;
		if (!portText.empty() && !parseInteger(portText.c_str(), 1, 65535, port)) {
			badInput(app, "port must be a number from 1 to 65535");
			return NULL;
		}
		// The old one first. A peer that cannot be closed now stays the current one.
		if (app.peer != 0) {
			const int rc = NEMGMT_API_closePeer(app.peer);
			if (rc != NEMGMT_OK) {
				printf("[cmdline] error closePeer: %s\n", NEMGMT_API_resultName(rc));
				return NULL;
			}
			app.peer = 0;
		}
		openServer(app, ip.empty() ? nullptr : ip.c_str(), static_cast<uint16_t>(port));
		return NULL;
	}

	nemgmt_prompt_t* nemgmt_close_server_request_handler(uint32_t, void* user_data) {
		App& app = appOf(user_data);
		if (!needPeer(app)) return NULL;
		const int rc = NEMGMT_API_closePeer(app.peer);
		if (rc != NEMGMT_OK) {
			printf("[cmdline] error closePeer: %s\n", NEMGMT_API_resultName(rc));
			return NULL;
		}
		app.peer = 0;
		printf("[cmdline] server closed\n");
		return NULL;
	}

	nemgmt_prompt_t* nemgmt_online_request_handler(uint32_t, void* user_data) {
		App& app = appOf(user_data);
		if (!needPeer(app)) return NULL;
		int online = 0;
		const int rc = NEMGMT_API_isOnline(app.peer, &online);
		if (rc != NEMGMT_OK) printf("[cmdline] error isOnline: %s\n", NEMGMT_API_resultName(rc));
		else printf("[cmdline] online: %s\n", online != 0 ? "yes" : "no");
		return NULL;
	}

	nemgmt_prompt_t* nemgmt_device_info_request_handler(uint32_t, void* user_data) {
		App& app = appOf(user_data);
		if (!needPeer(app)) return NULL;
		if (!run(app, "getDeviceInfo", [&app] { return NEMGMT_API_getDeviceInfo(app.peer, onDeviceInfo, nullptr); }))
			return NULL;
		const nemgmt_device_info_t& info = resultSlot().data.info;
		printf("[cmdline] device info: fwVersion %s\n", info.has_fw_version != 0 ? info.fw_version : "unknown");
		return NULL;
	}
}
