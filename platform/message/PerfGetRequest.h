#ifndef PERF_GET_REQUEST_H_CCPLATFORM
#define PERF_GET_REQUEST_H_CCPLATFORM
#include <stdint.h>
#include "IMessage.h"
#include "PerfMsgIds.h"

namespace CCMessage {
	// PERF_GET has no VALUE: it asks for every counter.
	class PerfGetRequest : public IIPBaseMessage {
		public:
			PerfGetRequest();
			// Returns 14; -1 if len != 14, Length != 0 or MsgID != MSG_PERF_GET_ID. Does not log.
			int decode(uint8_t buf[], uint16_t len) override;
			// Returns 14, or -1 if len is too small. Does not set Length or SEQ (the router does).
			int encode(uint8_t buf[], uint16_t len) const override;
	};
}
#endif
