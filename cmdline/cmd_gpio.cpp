#include <stdio.h>
#include <string.h>

#include "app.h"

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

	void setGpioAction(App& app) {
		if (!needPeer(app)) return;
		uint8_t index = 0;
		nemgmt_gpio_timing_t t;
		memset(&t, 0, sizeof(t));
		t.struct_size = sizeof(t);
		if (!ask(app, "index", index) || !ask(app, "pOn", t.p_on) || !ask(app, "tOn", t.t_on)
				|| !ask(app, "pOff", t.p_off) || !ask(app, "tOff", t.t_off))
			return;
		run(app, "setGpio", [&app, index, &t] { return NEMGMT_API_setGpio(app.peer, index, &t, onResult, nullptr); });
	}

	void saveGpioAction(App& app) { status(app, "saveGpio", NEMGMT_API_saveGpio, true); }
	void clearGpioAction(App& app) { status(app, "clearGpio", NEMGMT_API_clearGpio, true); }
	void reloadGpioAction(App& app) { status(app, "reloadGpio", NEMGMT_API_reloadGpio, false); }
	void resetAction(App& app) { status(app, "resetSystem", NEMGMT_API_resetSystem, true); }

	void readGpioAction(App& app) {
		if (!needPeer(app)) return;
		if (!run(app, "readGpio", [&app] { return NEMGMT_API_readGpio(app.peer, onGpioList, nullptr); })) return;
		const ResultSlot& slot = resultSlot();
		printf("[cmdline] gpio count: %zu\n", slot.gpioCount);
		for (size_t i = 0; i < slot.gpioCount; ++i) {
			const nemgmt_gpio_entry_t& e = slot.gpio[i];
			printf("[cmdline] gpio %u: pOn=%u tOn=%u pOff=%u tOff=%u\n", e.index, e.p_on, e.t_on, e.p_off, e.t_off);
		}
	}

	void manualTestGpioAction(App& app) {
		uint8_t flag = 0;
		if (!needPeer(app) || !ask(app, "flag", flag)) return;
		run(app, "manualTestGpio", [&app, flag] { return NEMGMT_API_manualTestGpio(app.peer, flag, onResult, nullptr); });
	}

	void manualGpioMaskAction(App& app) {
		uint32_t m18 = 0, m1c = 0, m20 = 0;
		if (!needPeer(app) || !ask(app, "mask18", m18) || !ask(app, "mask1C", m1c) || !ask(app, "mask20", m20)) return;
		run(app, "manualGpioMask",
			[&app, m18, m1c, m20] { return NEMGMT_API_manualGpioMask(app.peer, m18, m1c, m20, onResult, nullptr); });
	}

	void setGpioCmdAction(App& app) {
		uint8_t regIndex = 0;
		uint32_t value = 0;
		if (!needPeer(app) || !ask(app, "reg index", regIndex) || !ask(app, "value", value)) return;
		run(app, "setGpioCmd",
			[&app, regIndex, value] { return NEMGMT_API_setGpioCmd(app.peer, regIndex, value, onResult, nullptr); });
	}
}
