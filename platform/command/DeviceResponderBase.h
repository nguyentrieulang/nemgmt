#ifndef DEVICE_RESPONDER_BASE_H_CCPLATFORM
#define DEVICE_RESPONDER_BASE_H_CCPLATFORM
#include <stddef.h>
#include <stdint.h>
#include <string>
#include "ICommand.h"
#include "../message/DeviceMsgIds.h"
#include "../message/DeviceRequest.h"

namespace CCCommand {
	// Largest hardware VALUE: MANUAL_GPIO_MASK, 3 x 4 bytes.
	constexpr size_t kDevHwMaxValueLen = 12;
	// Largest hardware message: TAG(1) + kDevHwMaxValueLen + CR LF(2) = 15.
	constexpr size_t kDevHwMaxLen = 1 + kDevHwMaxValueLen + 2;
	// UART tag of a device request id (0x1101 -> 0x01).
	constexpr uint8_t devHwTag(uint16_t requestId) {
		return static_cast<uint8_t>(requestId - CCMessage::kDevRequestBase);
	}

	// Frames one hardware (UART) message: TAG + value[0..valueLen) + 0x0D 0x0A (decision G12).
	// Knows nothing about any command. Pure, thread-safe, no logging.
	// Returns 1 + valueLen + 2, or 0 if valueLen > kDevHwMaxValueLen, value == nullptr with valueLen > 0,
	// out == nullptr or cap < the size needed (nothing written then).
	size_t frameDeviceHw(uint8_t tag, const uint8_t* value, size_t valueLen, uint8_t* out, size_t cap);
	// "01 05 80 01 00 02 0D 0A": upper-case hex bytes separated by one space; empty string for n == 0.
	std::string hwToHex(const uint8_t* p, size_t n);

	// Common part of the per-command server responders, step 2. One object per request, created by
	// MessageRouter::registerCommand<T>(T::kRequestId). onStart checks the request, asks the derived
	// command for its hardware VALUE (encodeValue), frames it, prints the hex on stdout (worker thread)
	// and replies with STATUS. Nothing is sent to the hardware yet (step 3a).
	// Demo/bring-up: prints to stdout; not for production.
	class DeviceResponderBase : public ICommand {
		public:
			int onStart   (CCWorker::Context& ctx, const CCMessage::IMessage* initial) final;    // CMD_STOP
			int onMessage (CCWorker::Context& ctx, const CCMessage::IMessage& msg) final; // CMD_STOP
			int onTimeout (CCWorker::Context& ctx, uint64_t timerId) final;                      // CMD_STOP
			uint16_t requestId()   const { return mRequestId; }
			bool     readCommand() const { return mReadCommand; }
		protected:
			// requestId: the 0x11xx id this command is registered for. readCommand: true for the read
			// commands, which have no hardware data yet and reply STATUS 1 (G14 a).
			DeviceResponderBase(uint16_t requestId, bool readCommand);
			// Writes this command's hardware VALUE (no TAG, no CR LF) for req into out (cap bytes).
			// Called on the worker thread only after req.getMsgID() == requestId() and req.isValid().
			// Returns the bytes written (0 for a command without VALUE), or -1 if req cannot be encoded.
			virtual int encodeValue(const CCMessage::DeviceRequest& req, uint8_t* out, size_t cap) const = 0;
			// The decoded request fields as text ("index=5 pOn=1 ..."), printed before the hardware hex line.
			// Called on the worker thread only after req.isValid(). Default: empty (commands without VALUE).
			virtual std::string describeRequest(const CCMessage::DeviceRequest& req) const {
				(void)req;
				return std::string();
			}
		private:
			uint16_t mRequestId;
			bool mReadCommand;
	};
}
#endif
