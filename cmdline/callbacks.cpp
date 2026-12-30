#include "callbacks.h"

#include <stdio.h>
#include <string.h>
#include <unistd.h>

#include <mutex>

namespace Cmdline {
	namespace {
		struct Notify {
			int  status;
			char version[NEMGMT_VERSION_TEXT_MAX];
		};
		constexpr size_t kNotifies = 8;     // the oldest one goes first

		ResultSlot gSlot;
		int gWakeFd = -1;
		std::mutex gNotifyLock;
		Notify gNotify[kNotifies];
		size_t gFirst = 0;
		size_t gCount = 0;

		void wake() {
			const char byte = 0;
			// A full pipe (EAGAIN) wakes the reader all the same.
			const ssize_t n = write(gWakeFd, &byte, 1);
			(void)n;
		}

		void complete(int result, bool hasData) {
			gSlot.result = result;
			gSlot.hasData = hasData;
			gSlot.ready.store(true);
			wake();
		}

		template <class T>
		void completeWith(int result, const T* data, T& to) {
			if (data != nullptr) to = *data;
			complete(result, data != nullptr);
		}
	}

	ResultSlot& resultSlot() { return gSlot; }

	void resetResultSlot() {
		gSlot.ready.store(false);
		gSlot.result = 0;
		gSlot.hasData = false;
		gSlot.gpioCount = 0;
	}

	void setWakeFd(int writeFd) { gWakeFd = writeFd; }

	int printNotifies() {
		Notify copy[kNotifies];
		size_t n = 0;
		{
			std::lock_guard<std::mutex> g(gNotifyLock);
			for (; n < gCount; ++n) copy[n] = gNotify[(gFirst + n) % kNotifies];
			gFirst = 0;
			gCount = 0;
		}
		for (size_t i = 0; i < n; ++i)
			printf("[cmdline] firmware notify: status %d, version %s\n", copy[i].status, copy[i].version);
		return static_cast<int>(n);
	}

	void onResult(int result, void*) { complete(result, false); }

	void onGpioList(int result, const nemgmt_gpio_list_t* list, void*) {
		if (list != nullptr) {
			gSlot.gpioCount = list->count < NEMGMT_GPIO_MAX_ENTRIES ? list->count : NEMGMT_GPIO_MAX_ENTRIES;
			if (gSlot.gpioCount != 0) memcpy(gSlot.gpio, list->entries, gSlot.gpioCount * sizeof(gSlot.gpio[0]));
		}
		complete(result, list != nullptr);
	}

	void onFlashId(int result, const nemgmt_flash_id_t* id, void*) { completeWith(result, id, gSlot.data.flash); }
	void onRdac(int result, const nemgmt_rdac_t* rdac, void*) { completeWith(result, rdac, gSlot.data.rdac); }
	void onMax2871(int result, const nemgmt_max2871_t* regs, void*) { completeWith(result, regs, gSlot.data.max); }
	void onDeviceInfo(int result, const nemgmt_device_info_t* info, void*) { completeWith(result, info, gSlot.data.info); }
	void onPerf(int result, const nemgmt_perf_t* perf, void*) { completeWith(result, perf, gSlot.data.perf); }
	void onFirmware(int result, const nemgmt_fw_report_t* report, void*) { completeWith(result, report, gSlot.data.fw); }

	void onNotify(int status, const char* version, void*) {
		{
			std::lock_guard<std::mutex> g(gNotifyLock);
			if (gCount == kNotifies) {
				gFirst = (gFirst + 1) % kNotifies;
				--gCount;
			}
			Notify& to = gNotify[(gFirst + gCount++) % kNotifies];
			to.status = status;
			snprintf(to.version, sizeof(to.version), "%s", version);
		}
		wake();
	}
}
