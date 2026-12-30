#include "TidTable.h"
#include <memory>
#include <unordered_map>
#include <utility>
#include "../lock/ILock.h"
#include "SecureRandom.h"

namespace CCWorker {
	namespace {
		struct State {
			std::unordered_map<uint64_t, CCCommand::CommandRef> map;
			uint32_t nextSeq = 0;
			uint32_t (*rnd)() = &secureRandom32;
			std::unique_ptr<CCLock::ILock> lock;
			State() : lock(CCLock::LockFactory::createLock(STD_MUTEX_LOCK)) {}
		};

		State& state() {
			static State s;
			return s;
		}
	}

	uint64_t TidTable::allocAndInsert(CCCommand::CommandRef owner) {
		State& s = state();
		CCLock::LockGuard g(*s.lock);
		if (s.map.size() >= kMaxPendingTx) return 0;
		// Bounded by the table size: each sequence value collides with at most one live tid
		// per random value, and the table holds far fewer entries than 2^32 sequences.
		uint32_t seq = s.nextSeq++;
		for (;;) {
			for (int i = 0; i < 16; ++i) {
				uint32_t rnd = s.rnd();
				uint64_t tid = (static_cast<uint64_t>(seq) << 32) | rnd;
				if (tid != 0 && s.map.find(tid) == s.map.end()) {
					s.map.emplace(tid, owner);
					return tid;
				}
			}
			seq = s.nextSeq++;
		}
	}

	std::optional<CCCommand::CommandRef> TidTable::find(uint64_t tid) {
		State& s = state();
		CCLock::LockGuard g(*s.lock);
		auto it = s.map.find(tid);
		if (it == s.map.end()) return std::nullopt;
		return it->second;
	}

	void TidTable::erase(uint64_t tid) {
		State& s = state();
		CCLock::LockGuard g(*s.lock);
		s.map.erase(tid);
	}

	size_t TidTable::size() {
		State& s = state();
		CCLock::LockGuard g(*s.lock);
		return s.map.size();
	}

	void TidTable::setRandomForTest(uint32_t (*fn)()) {
		State& s = state();
		CCLock::LockGuard g(*s.lock);
		s.rnd = fn ? fn : &secureRandom32;
	}

	void TidTable::setSeqForTest(uint32_t seq) {
		State& s = state();
		CCLock::LockGuard g(*s.lock);
		s.nextSeq = seq;
	}
}
