#include "DeviceResponderBase.h"
#include <string.h>
#include <cstdio>
#include <memory>
#include "../log/ILog.h"
#include "../message/DeviceMsgFactory.h"
#include "../message/DeviceReply.h"
#include "../message/MsgNames.h"
#include "../worker/Context.h"

namespace CCCommand {
	size_t frameDeviceHw(uint8_t tag, const uint8_t* value, size_t valueLen, uint8_t* out, size_t cap) {
		if (valueLen > kDevHwMaxValueLen || (value == nullptr && valueLen > 0)) return 0;
		const size_t n = 1 + valueLen + 2;
		if (out == nullptr || cap < n) return 0;
		out[0] = tag;
		if (valueLen > 0) memcpy(out + 1, value, valueLen);
		out[1 + valueLen] = 0x0D;
		out[2 + valueLen] = 0x0A;
		return n;
	}

	std::string hwToHex(const uint8_t* p, size_t n) {
		static const char kDigits[] = "0123456789ABCDEF";
		std::string s;
		s.reserve(n * 3);
		for (size_t i = 0; i < n; i++) {
			if (i != 0) s.push_back(' ');
			s.push_back(kDigits[p[i] / 16]);
			s.push_back(kDigits[p[i] % 16]);
		}
		return s;
	}

	DeviceResponderBase::DeviceResponderBase(uint16_t requestId, bool readCommand)
		: mRequestId(requestId), mReadCommand(readCommand) {}

	int DeviceResponderBase::onStart(CCWorker::Context& ctx, const CCMessage::IMessage* initial) {
		using namespace CCMessage;
		const auto* req = dynamic_cast<const DeviceRequest*>(initial);
		if (req == nullptr || req->getMsgID() != mRequestId) {
			LogPrint(WARN_LOG, "device responder %s (0x%04x): initial message is not its device request",
				CCMessage::msgIdName(mRequestId), (unsigned)mRequestId);
			return CMD_STOP;
		}
		const char* const id = msgIdName(req->getMsgID());
		const unsigned long long tid = req->getTID();
		const uint8_t tag = devHwTag(mRequestId);
		const uint16_t replyId = devReplyId(tag);

		uint8_t status = DeviceReply::kOk;
		if (!req->isValid()) {
			printf("[server] dev %s tid %llx: INVALID fields, reply FAIL\n", id, tid);
			status = DeviceReply::kFail;
		} else {
			const std::string fields = describeRequest(*req);
			if (!fields.empty()) printf("[server] dev %s tid %llx: fields %s\n", id, tid, fields.c_str());
			uint8_t value[kDevHwMaxValueLen];
			const int v = encodeValue(*req, value, sizeof value);
			uint8_t hw[kDevHwMaxLen];
			const size_t n = v < 0 ? 0 : frameDeviceHw(tag, value, static_cast<size_t>(v), hw, sizeof hw);
			if (n == 0) {
				printf("[server] dev %s tid %llx: cannot encode, reply FAIL\n", id, tid);
				status = DeviceReply::kFail;
			} else {
				printf("[server] dev %s tid %llx: hw %s (not sent: no hardware yet)\n",
				       id, tid, hwToHex(hw, n).c_str());
				// No device behind the server yet: a read has no real data to return.
				status = mReadCommand ? DeviceReply::kFail : DeviceReply::kOk;
			}
		}

		std::unique_ptr<IMessage> made = makeDeviceMessage(replyId);
		auto* reply = dynamic_cast<DeviceReply*>(made.get());
		if (reply == nullptr) {
			LogPrint(WARN_LOG, "device responder: no reply class for %s (0x%04x)", msgIdName(replyId), replyId);
			fflush(stdout);
			return CMD_STOP;
		}
		made.release();
		std::unique_ptr<IIPBaseMessage> rsp(reply);
		reply->setStatus(status);
		bool ok = ctx.reply(std::move(rsp));
		printf("[server] reply %s status %u %s\n", msgIdName(replyId), (unsigned)status, ok ? "sent" : "FAILED");
		fflush(stdout);
		return CMD_STOP;
	}

	int DeviceResponderBase::onMessage(CCWorker::Context&, const CCMessage::IMessage&) {
		return CMD_STOP;
	}

	int DeviceResponderBase::onTimeout(CCWorker::Context&, uint64_t) {
		return CMD_STOP;
	}
}
