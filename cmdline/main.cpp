// nemgmt command line: a menu over the client API (include/nemgmt_api.h).
// Usage: cmdline [-c file.ini] [-s ip[:port]] [-l ip[:port]]
//   -c   ini file: [log] [network] [peer] [worker] [fwupdate]
//   -s   address of the server, wins over [network] server_ip/server_port
//   -l   address of this board, wins over [network] local_ip/local_port
// Exit: 0 quit or end of input, 1 cannot start or bad input from a pipe, 130 interrupted.
#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>

#include <string>

#include "app.h"
#include "nemgmt_main_menu.h"

using namespace Cmdline;

namespace {
	int gSignalFd = -1;

	// Only wakes the main loop. A second signal of the kind takes the default action
	// (SA_RESETHAND): the shutdown may hang.
	void onSignal(int) {
		const int saved = errno;
		const char byte = 0;
		const ssize_t n = write(gSignalFd, &byte, 1);
		(void)n;
		errno = saved;
	}

	bool makePipe(int (&fd)[2]) {
		if (pipe(fd) != 0) return false;
		for (int end : fd) {
			if (fcntl(end, F_SETFL, O_NONBLOCK) != 0 || fcntl(end, F_SETFD, FD_CLOEXEC) != 0) return false;
		}
		return true;
	}

	void installSignals() {
		struct sigaction action;
		memset(&action, 0, sizeof(action));
		action.sa_handler = onSignal;
		sigemptyset(&action.sa_mask);
		action.sa_flags = SA_RESETHAND | SA_RESTART;
		sigaction(SIGINT, &action, nullptr);
		sigaction(SIGTERM, &action, nullptr);
		signal(SIGPIPE, SIG_IGN);
	}

	struct Address {
		std::string ip;
		uint16_t port = 0;             // 0: from the ini file
		bool given = false;
	};

	bool parseAddress(const char* text, Address& out) {
		const std::string s(text);
		const size_t colon = s.rfind(':');
		out.ip = s.substr(0, colon);
		out.port = 0;
		out.given = true;
		if (out.ip.empty()) return false;
		if (colon == std::string::npos) return true;
		long long port = 0;
		if (!parseInteger(s.c_str() + colon + 1, 1, 65535, port)) return false;
		out.port = static_cast<uint16_t>(port);
		return true;
	}

	// The line reader of the shell: the Console, so a signal and the end of input are seen at the menu.
	// A line the shell buffer cannot hold as a string is refused, never cut.
	int readShellLine(char* buf, size_t size, void* user_data) {
		App& app = appOf(user_data);
		std::string line;
		switch (app.console.readLine(line)) {
			case Console::Input::kLine:
				if (line.size() >= size || line.find('\0') != std::string::npos) return NEMGMT_SHELL_INVALID;
				memcpy(buf, line.c_str(), line.size() + 1);
				return NEMGMT_SHELL_LINE;
			case Console::Input::kTooLong:
				lineTooLong(app);
				return NEMGMT_SHELL_INVALID;
			case Console::Input::kSignal:
				interrupted(app);
				return NEMGMT_SHELL_END;
			case Console::Input::kEnd:
				printf("\n");
				return NEMGMT_SHELL_END;
		}
		return NEMGMT_SHELL_END;
	}

	// From a pipe the lines after a bad one may belong to a command: they must not be read as keys.
	void shellInputInvalid(void* user_data) {
		App& app = appOf(user_data);
		if (!app.console.terminal()) stopApp(app, kExitError);
	}

	int usage(const char* program) {
		printf("usage: %s [-c file.ini] [-s ip[:port]] [-l ip[:port]]\n", program);
		return kExitError;
	}
}

int main(int argc, char** argv) {
	setvbuf(stdout, nullptr, _IOLBF, 0);       // prompts are flushed where they are printed
	const char* ini = nullptr;
	Address server, local;
	for (int i = 1; i < argc; i += 2) {
		if (i + 1 >= argc) return usage(argv[0]);
		if (strcmp(argv[i], "-c") == 0) ini = argv[i + 1];
		else if (strcmp(argv[i], "-s") == 0) { if (!parseAddress(argv[i + 1], server)) return usage(argv[0]); }
		else if (strcmp(argv[i], "-l") == 0) { if (!parseAddress(argv[i + 1], local)) return usage(argv[0]); }
		else return usage(argv[0]);
	}

	int signalPipe[2], wakePipe[2];
	if (!makePipe(signalPipe) || !makePipe(wakePipe)) {
		printf("[cmdline] cannot create a pipe: %s\n", strerror(errno));
		return kExitError;
	}
	gSignalFd = signalPipe[1];
	setWakeFd(wakePipe[1]);
	installSignals();

	nemgmt_config_t cfg;
	memset(&cfg, 0, sizeof(cfg));
	cfg.struct_size = sizeof(cfg);
	cfg.ini_path = ini;
	if (server.given) {
		cfg.server_ip = server.ip.c_str();
		cfg.server_port = server.port;
	}
	if (local.given) {
		cfg.local_ip = local.ip.c_str();
		cfg.local_port = local.port;
	}
	cfg.fw_notify = onNotify;
	int rc = NEMGMT_API_init(&cfg);
	if (rc != NEMGMT_OK) {
		printf("[cmdline] error init: %s\n", NEMGMT_API_resultName(rc));
		if (rc == NEMGMT_ERR_CONFIG)
			printf("[cmdline] check the ini file; for a server on another board set local_ip in [network]\n");
		return kExitError;
	}
	printf("[cmdline] version %s\n", NEMGMT_API_getVersion());

	Console console(signalPipe[0], wakePipe[0]);
	App app(console);
	app.iniName = ini;
	app.serverFromArgs = server.given;
	nemgmt_address_t mine;
	memset(&mine, 0, sizeof(mine));
	mine.struct_size = sizeof(mine);
	if (NEMGMT_API_getLocalAddress(&mine) == NEMGMT_OK) {
		printf("[cmdline] local %s:%u\n", mine.ip, static_cast<unsigned>(mine.port));
		if (strcmp(mine.ip, "0.0.0.0") == 0)
			printf("[cmdline] warning: local_ip 0.0.0.0 listens on every network interface\n");
	}
	rc = openServer(app, nullptr, 0);
	if (rc != NEMGMT_OK) {
		if (rc == NEMGMT_ERR_CONFIG)
			printf("[cmdline] a server on another board needs this board's address: set local_ip in [network]\n");
		stopApp(app, kExitError);
	}

	const nemgmt_shell_config_t shell = {readShellLine, shellInputInvalid, &app};
	nemgmt_shell_set_config(&shell);
	nemgmt_prompt_t* prompt = nemgmt_main_menu_shell_get_global_prompt();
	while (prompt != NULL && !app.stop) {
		printNotifies();
		prompt = nemgmt_prompt_dump("   ", prompt);
	}

	rc = NEMGMT_API_deinit();
	if (rc != NEMGMT_OK) printf("[cmdline] error deinit: %s\n", NEMGMT_API_resultName(rc));
	const ResultSlot& slot = resultSlot();
	if (app.firmwarePending && slot.ready.load() && slot.hasData && slot.data.fw.step >= NEMGMT_FW_STEP_APPLY)
		printf("[cmdline] the server may still apply the image; check its version\n");
	printf("[cmdline] bye\n");
	return app.exitCode;
}
