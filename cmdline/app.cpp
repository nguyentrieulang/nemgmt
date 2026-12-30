#include "app.h"

#include <stdio.h>
#include <string.h>

namespace Cmdline {
	void stopApp(App& app, int exitCode) {
		if (app.stop) return;
		app.stop = true;
		app.exitCode = exitCode;
	}

	void badInput(App& app, const char* why) {
		printf("[cmdline] invalid input: %s\n", why);
		if (!app.console.terminal()) stopApp(app, kExitError);
	}

	void lineTooLong(App& app) {
		printf("[cmdline] line too long, ignored\n");
		if (!app.console.terminal()) stopApp(app, kExitError);
	}

	void interrupted(App& app) {
		printf("\n[cmdline] interrupted\n");
		stopApp(app, kExitSignal);
	}

	bool askText(App& app, const char* prompt, std::string& out) {
		if (app.stop) return false;
		printf("%s: ", prompt);
		fflush(stdout);
		switch (app.console.readLine(out)) {
			case Console::Input::kLine:
				if (out.find('\0') == std::string::npos) return true;
				badInput(app, "the line contains a NUL byte");
				return false;
			case Console::Input::kSignal:
				interrupted(app);
				return false;
			case Console::Input::kTooLong:
				lineTooLong(app);
				return false;
			case Console::Input::kEnd:
				printf("\n[cmdline] end of input inside a command\n");
				if (!app.console.terminal()) stopApp(app, kExitError);
				return false;
		}
		return false;
	}

	bool askInteger(App& app, const char* prompt, long long min, long long max, long long& out) {
		std::string text;
		if (!askText(app, prompt, text)) return false;
		if (parseInteger(text.c_str(), min, max, out)) return true;
		char why[128];
		snprintf(why, sizeof(why), "%s must be a number from %lld to %lld", prompt, min, max);
		badInput(app, why);
		return false;
	}

	bool askConfirm(App& app, const char* name) {
		nemgmt_address_t to;
		memset(&to, 0, sizeof(to));
		to.struct_size = sizeof(to);
		if (NEMGMT_API_getPeerAddress(app.peer, &to) != NEMGMT_OK) return false;
		char prompt[128];
		snprintf(prompt, sizeof(prompt), "Send %s to %s:%u? type yes", name, to.ip, static_cast<unsigned>(to.port));
		std::string answer;
		if (!askText(app, prompt, answer)) return false;
		if (answer == "yes") {
			app.confirmed = true;
			return true;
		}
		printf("[cmdline] not sent\n");
		return false;
	}

	bool needPeer(App& app) {
		if (app.peer != 0) return true;
		printf("[cmdline] no server open\n");
		// From a pipe the parameters of the command follow: they must not be read as menu keys.
		if (!app.console.terminal()) stopApp(app, kExitError);
		return false;
	}

	int openServer(App& app, const char* ip, uint16_t port) {
		nemgmt_peer_t peer = 0;
		int rc = NEMGMT_API_openPeer(ip, port, &peer);
		if (rc != NEMGMT_OK) {
			printf("[cmdline] error openPeer: %s\n", NEMGMT_API_resultName(rc));
			return rc;
		}
		app.peer = peer;
		nemgmt_address_t to;
		memset(&to, 0, sizeof(to));
		to.struct_size = sizeof(to);
		rc = NEMGMT_API_getPeerAddress(peer, &to);
		if (rc != NEMGMT_OK) return rc;
		printf("[cmdline] server %s:%u\n", to.ip, static_cast<unsigned>(to.port));
		// Nobody typed the address. A misspelled [network] section leaves the default one.
		if (ip == nullptr && !app.serverFromArgs && strncmp(to.ip, "127.", 4) == 0) {
			if (app.iniName != nullptr)
				printf("[cmdline] warning: server address is loopback; check [network] in %s\n", app.iniName);
			else
				printf("[cmdline] no ini file, server is this machine; use -c or -s\n");
		}
		return NEMGMT_OK;
	}

	bool sendAndWait(App& app, const char* name, const std::function<int()>& call) {
		const bool confirmed = app.confirmed;
		app.confirmed = false;
		if (app.stop) return false;
		resetResultSlot();
		const int rc = call();
		if (rc != NEMGMT_OK) {
			printf("[cmdline] error %s: %s\n", name, NEMGMT_API_resultName(rc));
			return false;
		}
		// stdin is not polled: lines sent ahead through a pipe stay where they are.
		while (!resultSlot().ready.load()) {
			if (app.console.waitEvent(false, -1) == Console::Event::kSignal && !resultSlot().ready.load()) {
				interrupted(app);
				if (confirmed) printMayHaveRun(NEMGMT_ERR_CANCELLED);
				return false;
			}
		}
		return true;
	}

	bool run(App& app, const char* name, const std::function<int()>& call) {
		if (!sendAndWait(app, name, call)) return false;
		printf("[cmdline] result %s: %s\n", name, NEMGMT_API_resultName(resultSlot().result));
		return resultSlot().result == NEMGMT_OK;
	}

	void printMayHaveRun(int result) {
		if (result == NEMGMT_ERR_TIMEOUT || result == NEMGMT_ERR_CANCELLED || result == NEMGMT_ERR_SEND
				|| result == NEMGMT_ERR_INTERNAL || result == NEMGMT_ERR_BAD_REPLY)
			printf("[cmdline] the command may already have run on the server\n");
	}
}
