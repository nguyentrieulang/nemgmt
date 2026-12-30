#include "RemotePeerMgmt.h"

#include <exception>
#include <map>
#include <memory>
#include <utility>

#include "../lock/ILock.h"
#include "../log/ILog.h"
#include "../log/LogRateLimit.h"
#include "../thread/IThread.h"

using CCLock::LockFactory;
using CCLock::LockGuard;
using std::chrono::steady_clock;

// Lock rule of this module: the lock is a leaf. Under it: no log, no call into transport, and no
// peer object is created or destroyed.

namespace CCPeer {
	namespace {
		constexpr uint32_t kMaxPeriodMs = 3600000;
		constexpr size_t kMaxPeersLimit = 4096;
		constexpr uint64_t kPeriodsToOffline = 3;

		struct State {
			std::unique_ptr<CCLock::ILock>      lock{LockFactory::createLock(STD_MUTEX_LOCK)};
			std::unique_ptr<CCLock::ICondition> cond{LockFactory::createCondition()};   // wakes on stop
			std::map<uint32_t, RemotePeer>      rows;                 // key: peer_id            (lock)
			PeerMgmtConfig                      cfg;                  //                         (lock)
			bool                                inited = false;       //                         (lock)
			bool                                stopping = false;     //                         (lock)
			CCLog::LogRateLimit                 fullLimit;            //                         (lock)
			CCLog::LogRateLimit                 changedLimit;         // moved and replaced rows (lock)
			CCLog::LogRateLimit                 joinedLimit;          //                         (lock)
			std::unique_ptr<CCThread::IThread>  checker;              // main thread only
		};

		State& state() {
			static State* s = new State;     // never destroyed: receive threads and workers use it
			return *s;
		}

		bool expired(const State& s, const RemotePeer& row, steady_clock::time_point now) {
			const std::chrono::milliseconds limit(
				static_cast<int64_t>(kPeriodsToOffline * s.cfg.periodMs));
			return now - row.lastHeartbeat > limit;
		}

		void expire(State& s) {
			std::vector<RemotePeer> gone;            // destroyed, with its peers, outside the lock
			{
				LockGuard guard(*s.lock);
				const auto now = steady_clock::now();
				for (auto it = s.rows.begin(); it != s.rows.end();) {
					if (!expired(s, it->second, now)) {
						++it;
						continue;
					}
					gone.push_back(it->second);      // before erase: a throw loses nothing
					it = s.rows.erase(it);
				}
			}
			for (const RemotePeer& row : gone) {
				LogPrint(INFO_LOG, "PeerMgmt: peer %u left, %s",
				         (unsigned)row.peer->peerId(), row.peer->info().c_str());
			}
		}

		void* checkerMain(void* arg) {
			auto* thread = static_cast<CCThread::IThread*>(arg);
			State& s = *static_cast<State*>(thread->getUsrData());
			for (;;) {
				{
					LockGuard guard(*s.lock);
					const auto deadline = steady_clock::now() + std::chrono::milliseconds(s.cfg.checkMs);
					while (!s.stopping && steady_clock::now() < deadline) {
						s.cond->waitUntil(*s.lock, deadline);
					}
					if (s.stopping) return nullptr;
				}
				try {
					expire(s);
				} catch (const std::exception& e) {
					LogPrint(WARN_LOG, "PeerMgmt: check failed: %s", e.what());
				} catch (...) {
					LogPrint(WARN_LOG, "PeerMgmt: check failed: unknown exception");
				}
			}
		}
	}

	bool RemotePeerMgmt::start(const PeerMgmtConfig& cfg) {
		if (cfg.periodMs < 1 || cfg.periodMs > kMaxPeriodMs ||
		    cfg.checkMs < 1 || cfg.checkMs > kMaxPeriodMs ||
		    cfg.maxPeers < 1 || cfg.maxPeers > kMaxPeersLimit) {
			LogPrint(ERROR_LOG, "PeerMgmt: bad configuration, period %u ms, check %u ms, %zu peers",
			         (unsigned)cfg.periodMs, (unsigned)cfg.checkMs, cfg.maxPeers);
			return false;
		}
		State& s = state();
		bool already = false;
		{
			LockGuard guard(*s.lock);
			already = s.inited;
		}
		if (already) {
			LogPrint(ERROR_LOG, "PeerMgmt: already initialised");
			return false;
		}
		try {
			s.checker.reset(CCThread::ThreadFactory::createThread(
				STD_THREAD, checkerMain, &s, nullptr, 0));
			if (!s.checker) {
				LogPrint(ERROR_LOG, "PeerMgmt: no thread");
				return false;
			}
			{
				LockGuard guard(*s.lock);
				s.cfg = cfg;
				s.stopping = false;
				s.inited = true;
			}
			s.checker->start();
		} catch (const std::exception& e) {
			std::map<uint32_t, RemotePeer> old;  // rows added meanwhile: destroyed outside the lock
			{
				LockGuard guard(*s.lock);
				old.swap(s.rows);
				s.inited = false;
			}
			s.checker.reset();
			LogPrint(ERROR_LOG, "PeerMgmt: init failed: %s", e.what());
			return false;
		}
		return true;
	}

	void RemotePeerMgmt::stop() {
		State& s = state();
		{
			LockGuard guard(*s.lock);
			s.stopping = true;
			s.cond->notifyAll();
		}
		if (s.checker) {
			s.checker->join();               // outside the lock
			s.checker.reset();
		}
	}

	void RemotePeerMgmt::reset() {
		stop();
		State& s = state();
		std::map<uint32_t, RemotePeer> old;  // destroyed outside the lock
		{
			LockGuard guard(*s.lock);
			old.swap(s.rows);
			s.inited = false;
		}
	}

	SeenResult RemotePeerMgmt::heartbeatSeen(uint32_t peerId, const PeerPtr& from) {
		if (peerId == 0 || !from || !from->sendable()) return SeenResult::Ignored;
		State& s = state();
		{
			// The common case: same peer, same address. No allocation.
			LockGuard guard(*s.lock);
			if (!s.inited || s.stopping) return SeenResult::Ignored;
			const auto now = steady_clock::now();
			const auto it = s.rows.find(peerId);
			if (it != s.rows.end() && !expired(s, it->second, now) &&
			    it->second.peer->sameAddress(*from)) {
				it->second.lastHeartbeat = now;
				return SeenResult::Refreshed;
			}
		}

		const PeerPtr tagged = from->withPeerId(peerId);    // allocates: outside the lock
		PeerPtr oldA;                                       // old peers: destroyed after the lock
		PeerPtr oldB;
		SeenResult result = SeenResult::Added;
		bool replaced = false;
		bool logJoin = false;
		bool logChange = false;
		bool logFull = false;
		uint64_t dropped = 0;
		size_t maxPeers = 0;
		{
			// The whole rule, everything read again.
			LockGuard guard(*s.lock);
			if (!s.inited || s.stopping) return SeenResult::Ignored;
			const auto now = steady_clock::now();
			auto a = s.rows.find(peerId);
			if (a != s.rows.end() && !expired(s, a->second, now) && a->second.peer->sameAddress(*from)) {
				a->second.lastHeartbeat = now;
				return SeenResult::Refreshed;
			}
			auto b = s.rows.begin();                        // the other row with this address
			while (b != s.rows.end() && (b == a || !b->second.peer->sameAddress(*from))) ++b;

			if (a == s.rows.end() && b == s.rows.end() && s.rows.size() >= s.cfg.maxPeers) {
				maxPeers = s.cfg.maxPeers;
				logFull = s.fullLimit.allow(now, dropped);
				result = SeenResult::Full;
			} else {
				if (a == s.rows.end()) {
					s.rows.emplace(peerId, RemotePeer{tagged, now, now});
				} else {
					if (expired(s, a->second, now)) a->second.joinedAt = now;
					else result = SeenResult::AddressChanged;
					oldA = std::move(a->second.peer);
					a->second.peer = tagged;
					a->second.lastHeartbeat = now;
				}
				replaced = b != s.rows.end();
				if (replaced) {                             // after the insert: a throw loses nothing
					oldB = std::move(b->second.peer);
					s.rows.erase(b);
				}
				if (result == SeenResult::AddressChanged || replaced) {
					logChange = s.changedLimit.allow(now, dropped);
				} else {
					logJoin = s.joinedLimit.allow(now, dropped);
				}
			}
		}

		const unsigned long long more = dropped;
		if (logJoin) {
			LogPrint(INFO_LOG, "PeerMgmt: peer %u joined, %s (%llu more not logged)",
			         (unsigned)peerId, tagged->info().c_str(), more);
		}
		if (logChange && result == SeenResult::AddressChanged) {
			if (replaced) {
				LogPrint(WARN_LOG,
				         "PeerMgmt: peer %u now at %s (was %s), removed peer %u (%llu more not logged)",
				         (unsigned)peerId, tagged->info().c_str(), oldA->info().c_str(),
				         (unsigned)oldB->peerId(), more);
			} else {
				LogPrint(WARN_LOG, "PeerMgmt: peer %u now at %s (was %s) (%llu more not logged)",
				         (unsigned)peerId, tagged->info().c_str(), oldA->info().c_str(), more);
			}
		} else if (logChange) {
			LogPrint(WARN_LOG, "PeerMgmt: peer %u at %s replaced peer %u (%llu more not logged)",
			         (unsigned)peerId, tagged->info().c_str(), (unsigned)oldB->peerId(), more);
		}
		if (logFull) {
			LogPrint(WARN_LOG, "PeerMgmt: peer list is full (%zu), peer %u refused (%llu more not logged)",
			         maxPeers, (unsigned)peerId, more);
		}
		return result;
	}

	std::vector<RemotePeer> RemotePeerMgmt::listOnline() {
		State& s = state();
		std::vector<RemotePeer> out;
		LockGuard guard(*s.lock);
		const auto now = steady_clock::now();
		out.reserve(s.rows.size());
		for (const auto& entry : s.rows) {
			if (!expired(s, entry.second, now)) out.push_back(entry.second);
		}
		return out;
	}

	std::optional<RemotePeer> RemotePeerMgmt::find(uint32_t peerId) {
		State& s = state();
		LockGuard guard(*s.lock);
		const auto it = s.rows.find(peerId);
		if (it == s.rows.end() || expired(s, it->second, steady_clock::now())) return std::nullopt;
		return it->second;
	}

	std::optional<RemotePeer> RemotePeerMgmt::findByAddress(const IPeer& peer) {
		if (!peer.sendable()) return std::nullopt;
		State& s = state();
		LockGuard guard(*s.lock);
		const auto now = steady_clock::now();
		for (const auto& entry : s.rows) {
			// At most one row has this address.
			if (!entry.second.peer->sameAddress(peer)) continue;
			if (expired(s, entry.second, now)) break;
			return entry.second;
		}
		return std::nullopt;
	}
}
