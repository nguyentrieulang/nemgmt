#ifndef DEVICE_COMMAND_TYPES_H_NEMGMT
#define DEVICE_COMMAND_TYPES_H_NEMGMT
#include <stdint.h>
#include "../message/DeviceReply.h"

namespace CCCommand {
	enum class DeviceResult {
		Ok, DeviceFail, DeviceBadFormat,   // STATUS 0, 1, 2
		Timeout,                           // no reply within the timeout
		SendFailed,                        // not sent, or an exception while building or sending:
		                                   // the request may still have gone out
		InvalidArgument,                   // request.isValid() was false: nothing was sent
		BadReply,                          // reply of an unexpected type or MsgID
		Cancelled                          // shutdown before a result
	};

	// Maps the STATUS byte of a decoded reply to a result.
	inline DeviceResult deviceResultFromStatus(uint8_t status) {
		switch (status) {
			case CCMessage::DeviceReply::kOk:         return DeviceResult::Ok;
			case CCMessage::DeviceReply::kFail:       return DeviceResult::DeviceFail;
			case CCMessage::DeviceReply::kBadFormat:  return DeviceResult::DeviceBadFormat;
			default:                                  return DeviceResult::BadReply;
		}
	}

	// Per-command reply timeouts in ms [ASSUMPTION, to be confirmed by FPGA: question 7 of the proposal].
	constexpr uint64_t kDevTimeoutDefaultMs  = 1000;   // fast register writes and reads
	constexpr uint64_t kDevTimeoutFlashMs    = 5000;   // SAVE_GPIO, CLEAR_GPIO (flash erase/write)
	constexpr uint64_t kDevTimeoutReadGpioMs = 5000;   // READ_GPIO (up to 100 entries)
	constexpr uint64_t kDevTimeoutResetMs    = 15000;  // RESET_SYSTEM (link drops, design reloads)
}
#endif
