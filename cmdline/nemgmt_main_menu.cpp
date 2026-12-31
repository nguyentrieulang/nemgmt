#include "menu.h"

#include <stdio.h>

#include <string>

namespace Cmdline {
	namespace {
		template <size_t N>
		constexpr Menu menuOf(const char* title, const MenuItem (&items)[N]) { return Menu{title, items, N}; }

		const MenuItem kConnectionItems[] = {
			{1, "Open server", openServerAction, nullptr},
			{2, "Close", closeServerAction, nullptr},
			{3, "Online?", onlineAction, nullptr},
			{4, "Device info", deviceInfoAction, nullptr},
		};
		const MenuItem kGpioItems[] = {
			{1, "Set", setGpioAction, nullptr},
			{2, "Save", saveGpioAction, nullptr},
			{3, "Read", readGpioAction, nullptr},
			{4, "Clear", clearGpioAction, nullptr},
			{5, "Reload", reloadGpioAction, nullptr},
			{6, "Manual test", manualTestGpioAction, nullptr},
			{7, "Manual mask", manualGpioMaskAction, nullptr},
			{8, "Set cmd", setGpioCmdAction, nullptr},
		};
		const MenuItem kChipItems[] = {
			{1, "Flash id", readFlashIdAction, nullptr},
			{2, "RDAC", readRdacAction, nullptr},
			{3, "MAX2871", readMax2871Action, nullptr},
		};
		const MenuItem kRfItems[] = {
			{1, "DAC freq", setDacFreqAction, nullptr},
			{2, "DAC61416", setDac61416Action, nullptr},
			{3, "ADL4355", setAdl4355Action, nullptr},
		};
		const MenuItem kPerformanceItems[] = {{1, "CPU, RAM", performanceAction, nullptr}};
		const MenuItem kFirmwareItems[] = {{1, "Update", firmwareAction, nullptr}};
		const MenuItem kSystemItems[] = {{1, "Reset", resetAction, nullptr}};

		const Menu kConnection = menuOf("Connection", kConnectionItems);
		const Menu kGpio = menuOf("GPIO", kGpioItems);
		const Menu kChip = menuOf("Chip read", kChipItems);
		const Menu kRf = menuOf("RF / DAC", kRfItems);
		const Menu kPerformance = menuOf("Performance", kPerformanceItems);
		const Menu kFirmware = menuOf("Firmware", kFirmwareItems);
		const Menu kSystem = menuOf("System", kSystemItems);

		const MenuItem kMainItems[] = {
			{1, "Connection", nullptr, &kConnection},
			{2, "GPIO", nullptr, &kGpio},
			{3, "Chip read", nullptr, &kChip},
			{4, "RF / DAC", nullptr, &kRf},
			{5, "Performance", nullptr, &kPerformance},
			{6, "Firmware", nullptr, &kFirmware},
			{7, "System", nullptr, &kSystem},
		};
		const Menu kMain = menuOf("Main menu", kMainItems);

		void show(const Menu& menu) {
			printf("\n== %s ==\n", menu.title);
			for (size_t i = 0; i < menu.count; ++i) printf("  %d %s\n", menu.items[i].key, menu.items[i].title);
			printf("  0 %s\n> ", &menu == &kMain ? "Quit" : "Back");
			fflush(stdout);
		}
	}

	const Menu& mainMenu() { return kMain; }

	bool runMenu(App& app, const Menu& menu) {
		while (!app.stop) {
			printNotifies();
			show(menu);
			std::string line;
			const Console::Input input = app.console.readLine(line);
			if (input == Console::Input::kSignal) {
				interrupted(app);
				break;
			}
			if (input == Console::Input::kEnd) {
				printf("\n");
				stopApp(app, kExitOk);
				break;
			}
			if (input == Console::Input::kTooLong) {
				lineTooLong(app);
				continue;
			}
			long long key = 0;
			const MenuItem* chosen = nullptr;
			// c_str() would cut the line at a NUL byte.
			if (line.find('\0') == std::string::npos && parseInteger(line.c_str(), 0, 1000, key)) {
				if (key == 0) {
					if (&menu == &kMain) stopApp(app, kExitOk);
					return !app.stop;
				}
				for (size_t i = 0; i < menu.count; ++i)
					if (menu.items[i].key == key) chosen = &menu.items[i];
			}
			if (chosen == nullptr) {
				badInput(app, "no such menu entry");
			} else if (chosen->action != nullptr) {
				chosen->action(app);
			} else {
				runMenu(app, *chosen->sub);
			}
		}
		return false;
	}
}
