#include <inttypes.h>
#include <stdio.h>

#include "nemgmt_main_menu.h"

namespace Cmdline {
	nemgmt_prompt_t* nemgmt_read_flash_id_request_handler(uint32_t, void* user_data) {
		App& app = appOf(user_data);
		if (!needPeer(app)) return NULL;
		if (!run(app, "readFlashId", [&app] { return NEMGMT_API_readFlashId(app.peer, onFlashId, nullptr); })) return NULL;
		const nemgmt_flash_id_t& id = resultSlot().data.flash;
		printf("[cmdline] flash id: mfg 0x%04x type 0x%04x capacity 0x%04x\n", id.mfg_id, id.mem_type, id.mem_capacity);
		return NULL;
	}

	nemgmt_prompt_t* nemgmt_read_rdac_request_handler(uint32_t, void* user_data) {
		App& app = appOf(user_data);
		if (!needPeer(app)) return NULL;
		if (!run(app, "readRdac", [&app] { return NEMGMT_API_readRdac(app.peer, onRdac, nullptr); })) return NULL;
		printf("[cmdline] rdac: %u\n", resultSlot().data.rdac.value);
		return NULL;
	}

	nemgmt_prompt_t* nemgmt_read_max2871_request_handler(uint32_t, void* user_data) {
		App& app = appOf(user_data);
		if (!needPeer(app)) return NULL;
		if (!run(app, "readMax2871", [&app] { return NEMGMT_API_readMax2871(app.peer, onMax2871, nullptr); })) return NULL;
		const nemgmt_max2871_t& r = resultSlot().data.max;
		printf("[cmdline] max2871: reg6 0x%08" PRIx32 " status %u die %u adc %u adcv %u vco %u\n", r.reg6,
			r.read_status, r.die, r.adc, r.adcv, r.vco);
		return NULL;
	}

	nemgmt_prompt_t* nemgmt_set_dac_freq_request_handler(uint32_t, void* user_data) {
		App& app = appOf(user_data);
		uint32_t mhz = 0;
		if (!needPeer(app) || !ask(app, "frequency MHz", mhz)) return NULL;
		run(app, "setDacFreq", [&app, mhz] { return NEMGMT_API_setDacFreq(app.peer, mhz, onResult, nullptr); });
		return NULL;
	}

	nemgmt_prompt_t* nemgmt_set_dac61416_request_handler(uint32_t, void* user_data) {
		App& app = appOf(user_data);
		uint8_t device = 0, channel = 0, range = 0;
		uint16_t code = 0;
		if (!needPeer(app) || !ask(app, "device", device) || !ask(app, "channel", channel) || !ask(app, "range", range)
				|| !ask(app, "code", code))
			return NULL;
		run(app, "setDac61416", [&app, device, channel, range, code] {
			return NEMGMT_API_setDac61416(app.peer, device, channel, range, code, onResult, nullptr);
		});
		return NULL;
	}

	nemgmt_prompt_t* nemgmt_set_adl4355_request_handler(uint32_t, void* user_data) {
		App& app = appOf(user_data);
		uint8_t channel = 0, fast = 0;
		int8_t gain = 0;
		if (!needPeer(app) || !ask(app, "channel", channel) || !ask(app, "gain dB", gain)
				|| !ask(app, "fast attack", fast))
			return NULL;
		run(app, "setAdl4355", [&app, channel, gain, fast] {
			return NEMGMT_API_setAdl4355(app.peer, channel, gain, fast, onResult, nullptr);
		});
		return NULL;
	}

	nemgmt_prompt_t* nemgmt_performance_request_handler(uint32_t, void* user_data) {
		App& app = appOf(user_data);
		if (!needPeer(app)) return NULL;
		if (!run(app, "getPerformance", [&app] { return NEMGMT_API_getPerformance(app.peer, onPerf, nullptr); })) return NULL;
		const nemgmt_perf_t& p = resultSlot().data.perf;
		if (p.seq == 0) {
			printf("[cmdline] perf: the server has not collected a sample yet (interval %" PRIu32 " ms)\n",
				p.interval_ms);
			return NULL;
		}
		char cpu[32] = "n/a";
		if (p.has_cpu != 0)
			snprintf(cpu, sizeof(cpu), "%u.%02u %%", p.cpu_centi_percent / 100, p.cpu_centi_percent % 100);
		char used[32] = "n/a";
		if (p.has_ram_used != 0) snprintf(used, sizeof(used), "%" PRIu64, p.ram_used_kib / 1024);
		char total[32] = "n/a";
		if (p.has_ram_total != 0) snprintf(total, sizeof(total), "%" PRIu64, p.ram_total_kib / 1024);
		printf("[cmdline] perf: cpu %s, ram %s/%s MiB, seq %" PRIu32 ", age %" PRIu32 " ms, interval %" PRIu32 " ms\n",
			cpu, used, total, p.seq, p.age_ms, p.interval_ms);
		for (size_t i = 0; i < p.counter_count; ++i) {
			const uint16_t id = p.counter_id[i];
			if (id == NEMGMT_PERF_ID_CPU || id == NEMGMT_PERF_ID_RAM_USED || id == NEMGMT_PERF_ID_RAM_TOTAL)
				continue;   // on the line above
			printf("[cmdline] counter %u: %" PRIu64 "\n", id, p.counter_value[i]);
		}
		return NULL;
	}
}
