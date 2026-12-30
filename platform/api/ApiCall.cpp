#include "ApiCall.h"
#include "ApiState.h"
#include "../../include/nemgmt_define.h"

namespace CCApi {
	namespace {
		thread_local int tCallbackDepth = 0;
	}

	bool CallState::accept() {
		State s = mState.load();
		for (;;) {
			if (s == kLost) return false;
			if (s != kNew) return true;
			if (mState.compare_exchange_strong(s, kAccepted)) return true;
		}
	}

	bool CallState::claimReport() {
		State s = mState.load();
		for (;;) {
			if (s != kNew && s != kAccepted) return false;
			if (mState.compare_exchange_strong(s, kReported)) return true;
		}
	}

	bool CallState::claimDrop() {
		State s = mState.load();
		for (;;) {
			if (s == kNew) {
				if (mState.compare_exchange_strong(s, kLost)) return false;
			} else if (s == kAccepted) {
				if (mState.compare_exchange_strong(s, kReported)) return true;
			} else {
				return false;
			}
		}
	}

	bool inCallback() { return tCallbackDepth > 0; }
	CallbackScope::CallbackScope() { ++tCallbackDepth; }
	CallbackScope::~CallbackScope() { --tCallbackDepth; }

	Ticket::Ticket(std::shared_ptr<CallState> state, std::function<void(int result)> onDrop)
		: mState(std::move(state)), mOnDrop(std::move(onDrop)) {}

	Ticket::~Ticket() {
		if (!mState->claimDrop()) return;
		const int code = apiState().stopping.load() ? NEMGMT_ERR_CANCELLED : NEMGMT_ERR_INTERNAL;
		runCallback([this, code] { mOnDrop(code); });
	}
}
