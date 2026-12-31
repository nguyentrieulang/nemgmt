#include <stdio.h>
#include <string.h>

#include "nemgmt_main_menu.h"

namespace Cmdline {
	namespace {
		// A command without parameters whose reply is only the status. risky: it changes what the
		// server keeps or runs, so it is confirmed first.
		void status(App& app, const char* name, int (*send)(nemgmt_peer_t, nemgmt_result_cb, void*), bool risky) {
			if (!needPeer(app) || (risky && !askConfirm(app, name))) return;
			if (!sendAndWait(app, name, [&app, send] { return send(app.peer, onResult, nullptr); })) return;
			printf("[cmdline] result %s: %s\n", name, NEMGMT_API_resultName(resultSlot().result));
			if (risky) printMayHaveRun(resultSlot().result);
		}
	}

	nemgmt_prompt_t* nemgmt_set_gpio_request_handler(uint32_t, void* user_data) {
		App& app = appOf(user_data);
		if (!needPeer(app)) return NULL;
		uint8_t index = 0;
		nemgmt_gpio_timing_t t;
		memset(&t, 0, sizeof(t));
		t.struct_size = sizeof(t);
		if (!ask(app, "index", index) || !ask(app, "pOn", t.p_on) || !ask(app, "tOn", t.t_on)
				|| !ask(app, "pOff", t.p_off) || !ask(app, "tOff", t.t_off))
			return NULL;
		run(app, "setGpio", [&app, index, &t] { return NEMGMT_API_setGpio(app.peer, index, &t, onResult, nullptr); });
		return NULL;
	}

	nemgmt_prompt_t* nemgmt_save_gpio_request_handler(uint32_t, void* user_data) {
		status(appOf(user_data), "saveGpio", NEMGMT_API_saveGpio, true);
		return NULL;
	}
	nemgmt_prompt_t* nemgmt_clear_gpio_request_handler(uint32_t, void* user_data) {
		status(appOf(user_data), "clearGpio", NEMGMT_API_clearGpio, true);
		return NULL;
	}
	nemgmt_prompt_t* nemgmt_reload_gpio_request_handler(uint32_t, void* user_data) {
		status(appOf(user_data), "reloadGpio", NEMGMT_API_reloadGpio, false);
		return NULL;
	}
	nemgmt_prompt_t* nemgmt_reset_device_request_handler(uint32_t, void* user_data) {
		status(appOf(user_data), "resetSystem", NEMGMT_API_resetSystem, true);
		return NULL;
	}

	nemgmt_prompt_t* nemgmt_read_gpio_request_handler(uint32_t, void* user_data) {
		App& app = appOf(user_data);
		if (!needPeer(app)) return NULL;
		if (!run(app, "readGpio", [&app] { return NEMGMT_API_readGpio(app.peer, onGpioList, nullptr); })) return NULL;
		const ResultSlot& slot = resultSlot();
		printf("[cmdline] gpio count: %zu\n", slot.gpioCount);
		for (size_t i = 0; i < slot.gpioCount; ++i) {
			const nemgmt_gpio_entry_t& e = slot.gpio[i];
			printf("[cmdline] gpio %u: pOn=%u tOn=%u pOff=%u tOff=%u\n", e.index, e.p_on, e.t_on, e.p_off, e.t_off);
		}
		return NULL;
	}

	nemgmt_prompt_t* nemgmt_manual_test_gpio_request_handler(uint32_t, void* user_data) {
		App& app = appOf(user_data);
		uint8_t flag = 0;
		if (!needPeer(app) || !ask(app, "flag", flag)) return NULL;
		run(app, "manualTestGpio", [&app, flag] { return NEMGMT_API_manualTestGpio(app.peer, flag, onResult, nullptr); });
		return NULL;
	}

	nemgmt_prompt_t* nemgmt_manual_gpio_mask_request_handler(uint32_t, void* user_data) {
		App& app = appOf(user_data);
		uint32_t m18 = 0, m1c = 0, m20 = 0;
		if (!needPeer(app) || !ask(app, "mask18", m18) || !ask(app, "mask1C", m1c) || !ask(app, "mask20", m20)) return NULL;
		run(app, "manualGpioMask",
			[&app, m18, m1c, m20] { return NEMGMT_API_manualGpioMask(app.peer, m18, m1c, m20, onResult, nullptr); });
		return NULL;
	}

	nemgmt_prompt_t* nemgmt_set_gpio_cmd_request_handler(uint32_t, void* user_data) {
		App& app = appOf(user_data);
		uint8_t regIndex = 0;
		uint32_t value = 0;
		if (!needPeer(app) || !ask(app, "reg index", regIndex) || !ask(app, "value", value)) return NULL;
		run(app, "setGpioCmd",
			[&app, regIndex, value] { return NEMGMT_API_setGpioCmd(app.peer, regIndex, value, onResult, nullptr); });
		return NULL;
	}
}
