#include "ApiResult.h"

#include <stdio.h>

#include "../../include/nemgmt_api.h"

namespace CCApi {
	// The report of a firmware update gives the number of the step as it is.
	static_assert(NEMGMT_FW_STEP_LOAD == static_cast<int>(CCCommand::FwStep::Load)
		&& NEMGMT_FW_STEP_OPEN == static_cast<int>(CCCommand::FwStep::Open)
		&& NEMGMT_FW_STEP_DATA == static_cast<int>(CCCommand::FwStep::Data)
		&& NEMGMT_FW_STEP_FINISH == static_cast<int>(CCCommand::FwStep::Finish)
		&& NEMGMT_FW_STEP_APPLY == static_cast<int>(CCCommand::FwStep::Apply)
		&& NEMGMT_FW_STEP_WAIT == static_cast<int>(CCCommand::FwStep::Wait)
		&& NEMGMT_FW_STEP_VERIFY == static_cast<int>(CCCommand::FwStep::Verify),
		"NEMGMT_FW_STEP_* must follow CCCommand::FwStep");

	int toResult(CCCommand::DeviceResult r) noexcept {
		using R = CCCommand::DeviceResult;
		switch (r) {
			case R::Ok:              return NEMGMT_OK;
			case R::DeviceFail:      return NEMGMT_ERR_DEVICE_FAIL;
			case R::DeviceBadFormat: return NEMGMT_ERR_DEVICE_FORMAT;
			case R::Timeout:         return NEMGMT_ERR_TIMEOUT;
			case R::SendFailed:      return NEMGMT_ERR_SEND;
			case R::InvalidArgument: return NEMGMT_ERR_ARG;
			case R::BadReply:        return NEMGMT_ERR_BAD_REPLY;
			case R::Cancelled:       return NEMGMT_ERR_CANCELLED;
		}
		return NEMGMT_ERR_INTERNAL;
	}

	int toResult(CCCommand::DeviceInfoResult r) noexcept {
		using R = CCCommand::DeviceInfoResult;
		switch (r) {
			case R::Ok:         return NEMGMT_OK;
			case R::Timeout:    return NEMGMT_ERR_TIMEOUT;
			case R::SendFailed: return NEMGMT_ERR_SEND;
			case R::BadReply:   return NEMGMT_ERR_BAD_REPLY;
		}
		return NEMGMT_ERR_INTERNAL;
	}

	int toResult(CCCommand::PerfPollResult r) noexcept {
		using R = CCCommand::PerfPollResult;
		switch (r) {
			case R::Ok:         return NEMGMT_OK;
			case R::Timeout:    return NEMGMT_ERR_TIMEOUT;
			case R::SendFailed: return NEMGMT_ERR_SEND;
			case R::BadReply:   return NEMGMT_ERR_BAD_REPLY;
			case R::Cancelled:  return NEMGMT_ERR_CANCELLED;
		}
		return NEMGMT_ERR_INTERNAL;
	}

	int toResult(CCCommand::FwOutcome o, bool stopping) noexcept {
		using O = CCCommand::FwOutcome;
		switch (o) {
			case O::Success:         return NEMGMT_OK;
			case O::ImageError:      return NEMGMT_ERR_FW_IMAGE;
			case O::VersionRefused:  return NEMGMT_ERR_FW_VERSION_REFUSED;
			case O::Rejected:        return NEMGMT_ERR_FW_REJECTED;
			case O::ServerBusy:      return NEMGMT_ERR_FW_SERVER_BUSY;
			case O::Unverified:      return NEMGMT_ERR_FW_UNVERIFIED;
			case O::TransferFailed:  return NEMGMT_ERR_FW_TRANSFER;
			case O::ApplyFailed:     return NEMGMT_ERR_FW_APPLY;
			case O::VersionMismatch: return NEMGMT_ERR_FW_VERSION_MISMATCH;
			case O::NoReply:         return NEMGMT_ERR_FW_NO_REPLY;
			case O::ResultTimeout:   return NEMGMT_ERR_FW_RESULT_TIMEOUT;
			case O::SendFailed:      return NEMGMT_ERR_SEND;
			case O::Cancelled:       return NEMGMT_ERR_CANCELLED;
			// A command destroyed by the shutdown reports Internal from its destructor.
			case O::Internal:        return stopping ? NEMGMT_ERR_CANCELLED : NEMGMT_ERR_INTERNAL;
		}
		return NEMGMT_ERR_INTERNAL;
	}

	void formatVersion(char (&out)[NEMGMT_VERSION_TEXT_MAX], uint32_t version) noexcept {
		snprintf(out, sizeof(out), "%u.%u.%u", static_cast<unsigned>(version >> 24),
			static_cast<unsigned>((version >> 16) & 0xFF), static_cast<unsigned>(version & 0xFFFF));
	}
}

extern "C" const char* NEMGMT_API_resultName(int result) {
	switch (result) {
		case NEMGMT_OK:                      return "ok";
		case NEMGMT_ERR_NOT_INIT:            return "not initialised";
		case NEMGMT_ERR_ALREADY_INIT:        return "already initialised";
		case NEMGMT_ERR_STOPPING:            return "stopping";
		case NEMGMT_ERR_ARG:                 return "invalid argument";
		case NEMGMT_ERR_BAD_PEER:            return "unknown peer";
		case NEMGMT_ERR_BIND:                return "cannot open port";
		case NEMGMT_ERR_CONFIG:              return "configuration error";
		case NEMGMT_ERR_WRONG_THREAD:        return "wrong thread";
		case NEMGMT_ERR_NO_MEMORY:           return "out of memory";
		case NEMGMT_ERR_NOT_ALLOWED:         return "not allowed";
		case NEMGMT_ERR_NO_BLOCKING_POOL:    return "no blocking pool";
		case NEMGMT_ERR_BUSY:                return "busy";
		case NEMGMT_ERR_TOO_MANY_PEERS:      return "too many peers";
		case NEMGMT_ERR_INTERNAL:            return "internal error";
		case NEMGMT_ERR_TIMEOUT:             return "timeout";
		case NEMGMT_ERR_SEND:                return "send failed";
		case NEMGMT_ERR_BAD_REPLY:           return "bad reply";
		case NEMGMT_ERR_DEVICE_FAIL:         return "device fail";
		case NEMGMT_ERR_DEVICE_FORMAT:       return "device bad format";
		case NEMGMT_ERR_CANCELLED:           return "cancelled";
		case NEMGMT_ERR_FW_IMAGE:            return "image error";
		case NEMGMT_ERR_FW_VERSION_REFUSED:  return "version refused";
		case NEMGMT_ERR_FW_REJECTED:         return "rejected";
		case NEMGMT_ERR_FW_SERVER_BUSY:      return "server busy";
		case NEMGMT_ERR_FW_UNVERIFIED:       return "unverified";
		case NEMGMT_ERR_FW_TRANSFER:         return "transfer failed";
		case NEMGMT_ERR_FW_APPLY:            return "apply failed";
		case NEMGMT_ERR_FW_VERSION_MISMATCH: return "version mismatch";
		case NEMGMT_ERR_FW_NO_REPLY:         return "no reply";
		case NEMGMT_ERR_FW_RESULT_TIMEOUT:   return "result timeout";
		default:                             return "unknown";
	}
}
