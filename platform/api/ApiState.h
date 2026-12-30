#ifndef API_STATE_H_NEMGMT
#define API_STATE_H_NEMGMT
#include <stddef.h>
#include <stdint.h>
#include <atomic>
#include <memory>
#include <string>
#include <unordered_map>
#include "../command/CommandTypes.h"
#include "../command/FwUpdateCommand.h"
#include "../lock/ILock.h"
#include "../peermgmt/IPeer.h"
#include "../../include/nemgmt_api.h"

// Internal to platform/api. The lock guards phase, calls, peers and nextPeer only: nothing of
// the platform, no callback and no LogPrint runs while it is held.
namespace CCApi {
	struct PeerEntry {
		enum State : uint8_t { kOpening, kOpen, kClosing };
		State                 state = kOpening;   // kOpening: the handle is not given out yet
		CCPeer::PeerPtr       peer;
		CCCommand::CommandRef heartbeat;
		std::string           ip;
		uint16_t              port = 0;
	};

	struct ApiState {
		enum Phase : uint8_t { kUninit, kIniting, kRunning, kStopping };
		ApiState();
		std::unique_ptr<CCLock::ILock>      lock;
		std::unique_ptr<CCLock::ICondition> cond;
		Phase    phase = kUninit;
		size_t   calls = 0;                       // calls inside the API
		std::unordered_map<nemgmt_peer_t, PeerEntry> peers;
		nemgmt_peer_t nextPeer = 1;               // never reset, never reused
		std::atomic<bool> stopping{false};        // read by ~Ticket without the lock
		// Written by init before kRunning, read only through a CallGate:
		uint32_t channel = 0;
		std::string localIp;
		uint16_t localPort = 0;
		std::string serverIp;
		uint16_t serverPort = 0;
		CCCommand::FwUpdateOptions fwOptions;
		size_t   blockingThreads = 0;             // 0: no blocking pool, updateFirmware is refused
		uint32_t heartbeatMs = 0;
		bool ownLog = false;                      // this library opened the log
	};
	ApiState& apiState();                         // never destroyed

	// One call inside the API: deinit waits until there is none. Declare it first in a function,
	// so that it goes away last.
	class CallGate {
		public:
			CallGate();
			~CallGate();
			int error() const { return mError; }  // NEMGMT_OK, NOT_INIT or STOPPING
			CallGate(const CallGate&) = delete;
			CallGate& operator=(const CallGate&) = delete;
		private:
			int mError = NEMGMT_OK;
	};

	// Null: unknown handle, or a peer that openPeer has not finished.
	CCPeer::PeerPtr findPeer(nemgmt_peer_t peer);
}
#endif
