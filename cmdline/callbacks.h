#ifndef CALLBACKS_H_NEMGMT
#define CALLBACKS_H_NEMGMT
#include <stddef.h>
#include <atomic>

#include "nemgmt_api.h"

// Every callback the app gives to the library. A callback only copies into static storage and
// writes one byte to the wake pipe: it never prints.
namespace Cmdline {
	// The one command the app waits for. Static, so that a "cancelled" callback during
	// NEMGMT_API_deinit still has somewhere to write.
	struct ResultSlot {
		std::atomic<bool> ready{false};
		int  result = 0;
		bool hasData = false;
		union Data {
			nemgmt_flash_id_t    flash;
			nemgmt_rdac_t        rdac;
			nemgmt_max2871_t     max;
			nemgmt_device_info_t info;
			nemgmt_perf_t        perf;
			nemgmt_fw_report_t   fw;
		} data;
		size_t gpioCount = 0;
		nemgmt_gpio_entry_t gpio[NEMGMT_GPIO_MAX_ENTRIES];
	};

	ResultSlot& resultSlot();
	void resetResultSlot();                 // only while no command is pending
	void setWakeFd(int writeFd);            // non-blocking, before NEMGMT_API_init

	// Prints and forgets the firmware notifies received so far. Returns how many.
	int printNotifies();

	void onResult(int result, void* user);
	void onGpioList(int result, const nemgmt_gpio_list_t* list, void* user);
	void onFlashId(int result, const nemgmt_flash_id_t* id, void* user);
	void onRdac(int result, const nemgmt_rdac_t* rdac, void* user);
	void onMax2871(int result, const nemgmt_max2871_t* regs, void* user);
	void onDeviceInfo(int result, const nemgmt_device_info_t* info, void* user);
	void onPerf(int result, const nemgmt_perf_t* perf, void* user);
	void onFirmware(int result, const nemgmt_fw_report_t* report, void* user);
	void onNotify(int status, const char* version, void* user);
}
#endif
