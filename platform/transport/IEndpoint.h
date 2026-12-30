#ifndef IENDPOINT_H_CCPLATFORM
#define IENDPOINT_H_CCPLATFORM
#include <stdint.h>
#include <functional>
#include <memory>
#include <string>
#include "PeerAddress.h"

namespace CCTransport {
	// Largest payload of one datagram or FIFO frame (compile-time ceiling). Equal to
	// MessageRouter::kMaxMsgSize. UDP: a 2048-byte datagram exceeds a 1500-byte MTU and is
	// IP-fragmented on a real network; fine on loopback and LAN.
	constexpr int kMaxPayload = 2048;

	// Called on the endpoint's receive thread. buf is valid only during the call.
	using RxCallback = std::function<void(const uint8_t* buf, int len, uint64_t fromAddr)>;

	// A local endpoint that sends to and receives from peers named by a uint64_t address
	// whose meaning belongs to the endpoint type.
	//
	// close() is idempotent and may be called from any thread. When it returns on a thread
	// other than the receive thread, the callback is not running and will never run again.
	// Called from the callback itself it only marks the stop (logged as an ERROR) and the
	// receive loop ends when the callback returns; a later close() or the destructor joins.
	// An endpoint is opened at most once: open() after open() or close() returns false.
	class IEndpoint {
		public:
			virtual ~IEndpoint() = default;                 // implementations call close()
			virtual bool open(RxCallback onReceive) = 0;    // bind + start receiving; false on failure
			virtual int  sendTo(const uint8_t* buf, int len, uint64_t addr) = 0;   // >= 0 ok, < 0 failure
			virtual void close() = 0;
			virtual const char* kind() const = 0;           // "udp", "fifo"
	};

	std::unique_ptr<IEndpoint> createUdpEndpoint(const std::string& ip, uint16_t port);
	std::unique_ptr<IEndpoint> createFifoEndpoint(const std::string& path);
}
#endif
