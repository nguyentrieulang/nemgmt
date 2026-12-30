#ifndef PERF_GET_REPLY_H_CCPLATFORM
#define PERF_GET_REPLY_H_CCPLATFORM
#include <stddef.h>
#include <stdint.h>
#include <vector>
#include "IMessage.h"
#include "PerfMsgIds.h"

namespace CCMessage {
	constexpr size_t kPerfReplyMaxEntries = 64;     // limit of the wire format

	struct PerfEntry { uint16_t id = 0; uint64_t value = 0; };

	// VALUE = seq(4) age_ms(4) interval_ms(4) count(1) then count x { id(2) value(8) }.
	// Only counters that have a value are listed, so count 0 is a normal reply.
	class PerfGetReply : public IIPBaseMessage {
		public:
			PerfGetReply();

			uint32_t sampleSeq() const  { return mSeqNo; }       // 0: nothing collected yet
			uint32_t ageMs() const      { return mAgeMs; }
			uint32_t intervalMs() const { return mIntervalMs; }  // collect period of the server
			const std::vector<PerfEntry>& entries() const { return mEntries; }

			void setSample(uint32_t seq, uint32_t ageMs, uint32_t intervalMs);
			// false (nothing added): the reply is full or already has this id.
			bool add(uint16_t id, uint64_t value);

			// Returns 14 + Length; -1 if MsgID != MSG_PERF_GET_REPLY_ID, count > 64, Length != 13 + 10 * count,
			// len != 14 + Length or an id comes twice. An unknown id is not an error. A failed decode
			// leaves every field at its default. Does not log.
			int decode(uint8_t buf[], uint16_t len) override;
			// Returns 14 + Length, or -1 (nothing written) if len is too small. Does not set Length
			// or SEQ (the router does).
			int encode(uint8_t buf[], uint16_t len) const override;

		private:
			static constexpr uint16_t kFixedSize = 13, kEntrySize = 10;

			uint32_t mSeqNo = 0, mAgeMs = 0, mIntervalMs = 0;
			std::vector<PerfEntry> mEntries;
	};
}
#endif
