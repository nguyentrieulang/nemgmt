#ifndef API_CALL_H_NEMGMT
#define API_CALL_H_NEMGMT
#include <stdint.h>
#include <atomic>
#include <exception>
#include <functional>
#include <memory>
#include <utility>
#include "../log/ILog.h"

// Internal to platform/api: "a command that was accepted gets exactly one callback".
namespace CCApi {
	// Decides who runs the one callback of a command. Lock free, every change retries.
	class CallState {
		public:
			enum State : uint8_t { kNew, kAccepted, kReported, kLost };
			// API thread, after create() returned true. New -> Accepted: true; already Reported:
			// true; Lost (the command side is gone, no callback): false.
			bool accept();
			// Command side: New|Accepted -> Reported: true, the caller runs the callback.
			bool claimReport();
			// Command side gone without a report: New -> Lost: false; Accepted -> Reported: true.
			bool claimDrop();
		private:
			std::atomic<State> mState{kNew};
	};

	bool inCallback();            // this thread runs a callback of the application
	class CallbackScope {
		public:
			CallbackScope();
			~CallbackScope();
			CallbackScope(const CallbackScope&) = delete;
			CallbackScope& operator=(const CallbackScope&) = delete;
	};

	// Runs fn in a CallbackScope. Nothing it throws gets out.
	template <class F>
	void runCallback(F&& fn) noexcept {
		CallbackScope scope;
		try {
			fn();
		} catch (const std::exception& e) {
			LogPrint(ERROR_LOG, "api: a callback threw: %s", e.what());
		} catch (...) {
			LogPrint(ERROR_LOG, "api: a callback threw");
		}
	}

	// Held only by the command side (inside the std::function of the command). The last copy of
	// the shared_ptr going away without a report means "the command died".
	class Ticket {
		public:
			// onDrop(result) calls the callback of the application without data.
			Ticket(std::shared_ptr<CallState> state, std::function<void(int result)> onDrop);
			~Ticket();   // if claimDrop(): onDrop(CANCELLED while stopping, else INTERNAL)
			Ticket(const Ticket&) = delete;
			Ticket& operator=(const Ticket&) = delete;
			// call: only the callback of the application, with data already converted.
			template <class F>
			void report(F&& call) {
				if (mState->claimReport()) runCallback(std::forward<F>(call));
			}
		private:
			const std::shared_ptr<CallState> mState;
			const std::function<void(int)> mOnDrop;
	};
}
#endif
