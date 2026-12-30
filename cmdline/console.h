#ifndef CONSOLE_H_NEMGMT
#define CONSOLE_H_NEMGMT
#include <stddef.h>
#include <string>

// Input of the app: stdin, the signal pipe and the wake pipe of the callbacks in one poll().
namespace Cmdline {
	class Console {
		public:
			enum class Event { kStdin, kResult, kSignal, kTimeout };
			enum class Input { kLine, kEnd, kSignal, kTooLong };
			static constexpr size_t kMaxLine = 4096;

			// Both descriptors are the read ends of non-blocking pipes.
			Console(int signalFd, int resultFd);
			bool terminal() const { return mTerminal; }
			// timeoutMs < 0: no limit. After the first signal every call returns kSignal.
			Event waitEvent(bool wantStdin, int timeoutMs);
			// One line without "\n" or "\r\n". kEnd: end of input, an unfinished line is dropped.
			// kTooLong is returned once, the rest of that line is skipped by the next call.
			Input readLine(std::string& line);

		private:
			const int mSignalFd;
			const int mResultFd;
			const bool mTerminal;
			bool mSignalled = false;
			bool mSkip = false;          // inside a line that is too long
			std::string mBuffer;
	};

	// Decimal or 0x hex, spaces around it allowed, within [min, max]. False: out untouched.
	bool parseInteger(const char* text, long long min, long long max, long long& out);
}
#endif
