#include <stdio.h>

#include <chrono>
#include <string>

#include "nemgmt_main_menu.h"

namespace Cmdline {
	namespace {
		const char* stepName(int step) {
			static const char* const kNames[] = {"load", "open", "data", "finish", "apply", "wait", "verify"};
			return step >= NEMGMT_FW_STEP_LOAD && step <= NEMGMT_FW_STEP_VERIFY ? kNames[step] : "unknown";
		}

		void printReport(int result, const nemgmt_fw_report_t& r) {
			char code[16] = "none";
			if (r.has_code != 0) snprintf(code, sizeof(code), "%d", r.last_code);
			printf("[cmdline] firmware result: %s (target %s, server %s, step %s, last code %s)\n",
				result == NEMGMT_OK ? "success" : NEMGMT_API_resultName(result), r.target_version,
				r.server_version[0] != '\0' ? r.server_version : "unknown", stepName(r.step), code);
		}

		// The command can conclude before the notify arrives: give it a moment.
		void waitNotify(App& app) {
			using Clock = std::chrono::steady_clock;
			const Clock::time_point end = Clock::now() + std::chrono::seconds(2);
			while (printNotifies() == 0) {
				const auto left = std::chrono::duration_cast<std::chrono::milliseconds>(end - Clock::now()).count();
				if (left <= 0) return;
				if (app.console.waitEvent(false, static_cast<int>(left)) == Console::Event::kSignal) {
					interrupted(app);
					return;
				}
			}
		}
	}

	nemgmt_prompt_t* nemgmt_firmware_request_handler(uint32_t, void* user_data) {
		App& app = appOf(user_data);
		if (!needPeer(app)) return NULL;
		std::string path, version;
		if (!askText(app, "image file", path) || !askText(app, "version (major.minor.patch)", version)) return NULL;
		if (!askConfirm(app, "updateFirmware")) return NULL;
		printNotifies();     // older ones do not answer this update
		if (!sendAndWait(app, "updateFirmware", [&app, &path, &version] {
				return NEMGMT_API_updateFirmware(app.peer, path.c_str(), version.c_str(), onFirmware, nullptr);
			})) {
			app.firmwarePending = app.stop;
			return NULL;
		}
		const ResultSlot& slot = resultSlot();
		if (!slot.hasData) {
			printf("[cmdline] firmware result: %s\n", NEMGMT_API_resultName(slot.result));
			return NULL;
		}
		printReport(slot.result, slot.data.fw);
		printMayHaveRun(slot.result);
		// The server was told to apply and its result never came.
		if (slot.data.fw.step >= NEMGMT_FW_STEP_APPLY
				&& (slot.result == NEMGMT_ERR_FW_RESULT_TIMEOUT || slot.result == NEMGMT_ERR_FW_NO_REPLY))
			printf("[cmdline] the server may still apply the image; check its version\n");
		if (slot.result == NEMGMT_OK || slot.result == NEMGMT_ERR_FW_VERSION_MISMATCH) waitNotify(app);
		return NULL;
	}
}
