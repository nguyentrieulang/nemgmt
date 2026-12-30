#ifndef APP_H_NEMGMT
#define APP_H_NEMGMT
#include <stdint.h>
#include <functional>
#include <limits>
#include <string>

#include "callbacks.h"
#include "console.h"

namespace Cmdline {
	constexpr int kExitOk = 0, kExitError = 1, kExitSignal = 130;

	struct App {
		Console&      console;
		const char*   iniName = nullptr;       // -c, or null
		nemgmt_peer_t peer = 0;                // the server the commands go to, 0: none
		bool          serverFromArgs = false;  // -s
		bool          confirmed = false;       // the next command was confirmed: it changes the device
		bool          stop = false;
		int           exitCode = kExitOk;
		bool          firmwarePending = false; // interrupted while a firmware update ran

		explicit App(Console& c) : console(c) {}
	};

	void stopApp(App& app, int exitCode);
	// A line that cannot be used. Without a terminal the app stops (exit 1): the lines that follow
	// belong to the command and must not be read as menu keys.
	void badInput(App& app, const char* why);
	void lineTooLong(App& app);
	void interrupted(App& app);

	// The next line, a parameter of the command. False: drop the command.
	bool askText(App& app, const char* prompt, std::string& out);
	bool askInteger(App& app, const char* prompt, long long min, long long max, long long& out);
	// An integer within what T holds. The rules of a command are checked by the API.
	template <class T>
	bool ask(App& app, const char* prompt, T& out) {
		long long value = 0;
		if (!askInteger(app, prompt, std::numeric_limits<T>::min(), std::numeric_limits<T>::max(), value))
			return false;
		out = static_cast<T>(value);
		return true;
	}
	bool askConfirm(App& app, const char* name);       // true only for "yes"

	bool needPeer(App& app);
	// Opens the peer (ip null and port 0: the configured server) and prints its address.
	int openServer(App& app, const char* ip, uint16_t port);

	// Calls the function (name: without its NEMGMT_API_ prefix) and waits for the callback.
	// False: nothing to print (refused by the call, or interrupted).
	bool sendAndWait(App& app, const char* name, const std::function<int()>& call);
	// sendAndWait, then "result <name>: ...". True: the result is NEMGMT_OK.
	bool run(App& app, const char* name, const std::function<int()>& call);
	// For the commands that change the device: after these results it may still have run.
	void printMayHaveRun(int result);

	// Menu actions.
	void openServerAction(App& app);
	void closeServerAction(App& app);
	void onlineAction(App& app);
	void deviceInfoAction(App& app);
	void setGpioAction(App& app);
	void saveGpioAction(App& app);
	void readGpioAction(App& app);
	void clearGpioAction(App& app);
	void reloadGpioAction(App& app);
	void manualTestGpioAction(App& app);
	void manualGpioMaskAction(App& app);
	void setGpioCmdAction(App& app);
	void readFlashIdAction(App& app);
	void readRdacAction(App& app);
	void readMax2871Action(App& app);
	void setDacFreqAction(App& app);
	void setDac61416Action(App& app);
	void setAdl4355Action(App& app);
	void performanceAction(App& app);
	void firmwareAction(App& app);
	void resetAction(App& app);
}
#endif
