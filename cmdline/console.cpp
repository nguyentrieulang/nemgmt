#include "console.h"

#include <errno.h>
#include <poll.h>
#include <stdlib.h>
#include <unistd.h>

#include <chrono>
#include <utility>

namespace Cmdline {
	namespace {
		void drain(int fd) {
			char buf[64];
			for (;;) {
				const ssize_t n = read(fd, buf, sizeof(buf));
				if (n > 0 || (n < 0 && errno == EINTR)) continue;
				return;                          // EAGAIN
			}
		}
	}

	Console::Console(int signalFd, int resultFd)
		: mSignalFd(signalFd), mResultFd(resultFd), mTerminal(isatty(STDIN_FILENO) == 1) {}

	Console::Event Console::waitEvent(bool wantStdin, int timeoutMs) {
		using Clock = std::chrono::steady_clock;
		const Clock::time_point end = Clock::now() + std::chrono::milliseconds(timeoutMs);
		for (;;) {
			if (mSignalled) return Event::kSignal;
			pollfd fds[3] = {{mSignalFd, POLLIN, 0}, {mResultFd, POLLIN, 0}, {STDIN_FILENO, POLLIN, 0}};
			int wait = -1;
			if (timeoutMs >= 0) {
				const auto left = std::chrono::duration_cast<std::chrono::milliseconds>(end - Clock::now()).count();
				wait = left > 0 ? static_cast<int>(left) : 0;
			}
			const int n = poll(fds, wantStdin ? 3 : 2, wait);
			if (n < 0) {
				if (errno != EINTR) mSignalled = true;   // cannot wait any more: stop the app
				continue;
			}
			if (n == 0) return Event::kTimeout;
			if (fds[0].revents != 0) {
				drain(mSignalFd);
				mSignalled = true;
				continue;
			}
			if (fds[1].revents != 0) {
				drain(mResultFd);
				return Event::kResult;
			}
			return Event::kStdin;
		}
	}

	Console::Input Console::readLine(std::string& line) {
		for (;;) {
			// Lines already buffered must not be used after a signal: one of them may confirm a command.
			if (waitEvent(false, 0) == Event::kSignal) return Input::kSignal;
			const size_t eol = mBuffer.find('\n');
			if (eol != std::string::npos) {
				std::string text = mBuffer.substr(0, eol);
				mBuffer.erase(0, eol + 1);
				if (mSkip) {                     // the end of a line that was too long
					mSkip = false;
					continue;
				}
				if (text.size() > kMaxLine) return Input::kTooLong;
				if (!text.empty() && text.back() == '\r') text.pop_back();
				line = std::move(text);
				return Input::kLine;
			}
			if (mSkip) {
				mBuffer.clear();
			} else if (mBuffer.size() > kMaxLine) {
				mBuffer.clear();
				mSkip = true;
				return Input::kTooLong;
			}
			const Event event = waitEvent(true, -1);
			if (event == Event::kSignal) return Input::kSignal;
			if (event != Event::kStdin) continue;
			char buf[1024];
			const ssize_t n = read(STDIN_FILENO, buf, sizeof(buf));
			if (n > 0) {
				mBuffer.append(buf, static_cast<size_t>(n));
			} else if (n == 0 || (errno != EINTR && errno != EAGAIN)) {
				mBuffer.clear();
				mSkip = false;
				return Input::kEnd;
			}
		}
	}

	bool parseInteger(const char* text, long long min, long long max, long long& out) {
		std::string s(text);
		const size_t first = s.find_first_not_of(" \t");
		if (first == std::string::npos) return false;
		s = s.substr(first, s.find_last_not_of(" \t") - first + 1);
		const size_t digits = (s[0] == '-' || s[0] == '+') ? 1 : 0;
		const bool hex = s.compare(digits, 2, "0x") == 0 || s.compare(digits, 2, "0X") == 0;
		errno = 0;
		char* end = nullptr;
		const long long value = strtoll(s.c_str(), &end, hex ? 16 : 10);
		if (errno != 0 || end == s.c_str() || *end != '\0' || value < min || value > max) return false;
		out = value;
		return true;
	}
}
