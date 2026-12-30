#ifndef TID_TABLE_H_CCPLATFORM
#define TID_TABLE_H_CCPLATFORM
#include <stddef.h>
#include <stdint.h>
#include <optional>
#include "../command/CommandTypes.h"

namespace CCWorker {
	// Process-wide routing table. Mutex inside. It does NOT decide the outcome of a request:
	// the owning worker's TxLedger does (its pending-tx map). erase() is only called from TxLedger.cpp.
	class TidTable {
		public:
			static constexpr size_t kMaxPendingTx = 1u << 20;

			// Inserts owner under a fresh tid != 0. Returns 0 if the table is full.
			// tid = (seq << 32) | rnd. seq is a wrapping counter; rnd comes from secureRandom32()
			// unless a test replaced it. A colliding or zero tid is skipped, and the sequence
			// advances after 16 collisions so a constant generator still terminates.
			static uint64_t allocAndInsert(CCCommand::CommandRef owner);

			// Copy of the owner, or empty. Does not erase.
			static std::optional<CCCommand::CommandRef> find(uint64_t tid);

			static void   erase(uint64_t tid);
			static size_t size();

			// Test hooks. nullptr restores secureRandom32().
			static void setRandomForTest(uint32_t (*fn)());
			static void setSeqForTest(uint32_t seq);
	};
}
#endif
