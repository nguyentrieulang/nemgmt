#include "PerformanceMgmt.h"

#include <algorithm>
#include <chrono>
#include <exception>
#include <set>
#include <utility>

#include "../lock/ILock.h"
#include "../log/ILog.h"
#include "../thread/IThread.h"
#include "CpuUsageSource.h"
#include "MemorySource.h"
#include "PerfCounterIds.h"
#include "PerfMgmtConfig.h"

using CCLock::LockFactory;
using CCLock::LockGuard;

// Lock rule of this module: the one lock is a leaf. Under it pointers are only swapped or copied:
// no allocation, no log, no file, and no old snapshot is destroyed.

namespace CCPerformance {
	namespace {
		constexpr uint32_t kDefaultIntervalMs = 30000;
		constexpr uint32_t kDefaultHistorySize = 16;
		constexpr uint32_t kMaxHistorySize = 1024;
		constexpr std::chrono::milliseconds kSecondReadDelay{1000};   // gives the first CPU value early

		// The counters of the module. A new one: an id in PerfCounterIds.h and a source here.
		std::vector<std::unique_ptr<ICounterSource>> builtInSources() {
			std::vector<std::unique_ptr<ICounterSource>> sources;
			sources.push_back(std::make_unique<CpuUsageSource>());
			sources.push_back(std::make_unique<MemorySource>());
			return sources;
		}
	}

	struct PerfCore {
		using SnapshotPtr = std::shared_ptr<const PerfSnapshot>;

		struct Source {
			std::unique_ptr<ICounterSource> source;
			size_t first = 0;                     // its place in ids
			size_t count = 0;
			bool failed = false;
		};

		PerfCore()
			: lock(LockFactory::createLock(STD_MUTEX_LOCK)),
			  cond(LockFactory::createCondition()) {}
		// An app that exits without Stop()/Reset() must not destroy a running thread.
		~PerfCore() { stop(); }

		// ---- set by Init, never changed while the collector runs ----
		uint32_t intervalMs = kDefaultIntervalMs;
		std::vector<uint16_t> ids;
		std::unique_ptr<CCLock::ILock> lock;
		std::unique_ptr<CCLock::ICondition> cond;     // wakes the collector on stop

		// ---- collector thread only ----
		std::vector<Source> sources;
		uint32_t seq = 0;                             // of the last published round
		bool firstRound = true;
		bool skipping = false;                        // the last round was not published

		// ---- guarded by lock ----
		std::vector<SnapshotPtr> ring;                // size fixed by Init
		size_t next = 0;                              // the slot written next: the oldest one when full
		size_t used = 0;
		SnapshotPtr newest;
		bool stopped = false;

		std::unique_ptr<CCThread::IThread> collector; // main thread only

		void publish(SnapshotPtr snapshot) {
			// What these two drop is destroyed after the lock is released.
			SnapshotPtr oldSlot = snapshot;
			SnapshotPtr oldNewest = std::move(snapshot);
			LockGuard guard(*lock);
			ring[next].swap(oldSlot);
			newest.swap(oldNewest);
			next = (next + 1) % ring.size();
			if (used < ring.size()) ++used;
		}

		// true: every value of the group was read. values: the group's part of the snapshot.
		static bool collectGroup(Source& s, std::vector<PerfValue>& out, PerfValue* values) {
			try {
				s.source->collect(out);
			} catch (...) {
				return false;
			}
			if (out.size() != s.count) return false;
			bool all = true;
			for (size_t i = 0; i < s.count; ++i) {
				values[i].valid = out[i].valid;
				values[i].value = out[i].valid ? out[i].value : 0;
				all = all && out[i].valid;
			}
			return all;
		}

		void collectRound() {
			auto snapshot = std::make_shared<PerfSnapshot>();
			snapshot->intervalMs = intervalMs;
			snapshot->values.resize(ids.size());
			for (size_t i = 0; i < ids.size(); ++i) snapshot->values[i].id = ids[i];

			for (Source& s : sources) {
				const auto begin = snapshot->values.begin() + s.first;
				std::vector<PerfValue> out(begin, begin + s.count);
				const bool ok = collectGroup(s, out, snapshot->values.data() + s.first);
				// A rate has no value from one read: what is missing in the first round is not a failure.
				if (firstRound && !ok) continue;
				if (ok == !s.failed) continue;
				s.failed = !ok;
				if (ok) LogPrint(INFO_LOG, "perf: source %s reads again", s.source->name());
				else LogPrint(WARN_LOG, "perf: source %s failed", s.source->name());
			}
			firstRound = false;

			snapshot->sampledAt = std::chrono::steady_clock::now();
			snapshot->seq = seq + 1;
			publish(std::move(snapshot));
			++seq;
		}

		// false: stop was asked.
		bool waitUntil(std::chrono::steady_clock::time_point deadline) {
			LockGuard guard(*lock);
			while (!stopped && std::chrono::steady_clock::now() < deadline) {
				cond->waitUntil(*lock, deadline);
			}
			return !stopped;
		}

		void collectLoop() {
			const std::chrono::milliseconds interval(intervalMs);
			std::chrono::steady_clock::time_point deadline;
			bool first = true;
			for (;;) {
				try {
					collectRound();
					if (skipping) LogPrint(INFO_LOG, "perf: rounds are published again");
					skipping = false;
				} catch (...) {
					// This round is skipped, seq does not move, the next one tries again. Logged once.
					if (!skipping) LogPrint(WARN_LOG, "perf: round skipped, out of memory or a source threw");
					skipping = true;
				}
				const auto now = std::chrono::steady_clock::now();
				if (first) {
					deadline = now + std::min(kSecondReadDelay, interval);
					first = false;
				} else {
					deadline += interval;
					if (deadline <= now) deadline = now + interval;   // late: no catching up
				}
				if (!waitUntil(deadline)) return;
			}
		}

		static void* collectorMain(void* arg) {
			auto* thread = static_cast<CCThread::IThread*>(arg);
			// A raw pointer is enough: stop(), at the latest in the destructor, joins this thread.
			static_cast<PerfCore*>(thread->getUsrData())->collectLoop();
			return nullptr;
		}

		void stop() {
			{
				LockGuard guard(*lock);
				stopped = true;
				cond->notifyAll();
			}
			if (collector) collector->join();         // outside the lock
		}
	};

	namespace {
		std::shared_ptr<PerfCore> gCore;              // accessed with std::atomic_load and friends

		std::shared_ptr<PerfCore> current() { return std::atomic_load(&gCore); }
	}

	bool PerformanceMgmt::Init(PerfMgmtConfig cfg) {
		if (current()) {
			LogPrint(ERROR_LOG, "perf: already initialised");
			return false;
		}
		try {
			if (cfg.sources.empty()) cfg.sources = builtInSources();

			auto core = std::make_shared<PerfCore>();
			if (cfg.intervalMs != 0) core->intervalMs = cfg.intervalMs;

			std::set<uint16_t> seen;
			core->sources.reserve(cfg.sources.size());
			for (auto& source : cfg.sources) {
				if (!source) {
					LogPrint(ERROR_LOG, "perf: null counter source");
					return false;
				}
				const std::vector<uint16_t> ids = source->ids();
				for (const uint16_t id : ids) {
					if (!seen.insert(id).second) {
						LogPrint(ERROR_LOG, "perf: counter %u given twice", (unsigned)id);
						return false;
					}
				}
				PerfCore::Source entry;
				entry.first = core->ids.size();
				entry.count = ids.size();
				entry.source = std::move(source);
				core->ids.insert(core->ids.end(), ids.begin(), ids.end());
				core->sources.push_back(std::move(entry));
			}
			if (core->ids.empty() || core->ids.size() > kPerfMaxCounters) {
				LogPrint(ERROR_LOG, "perf: %zu counters, 1 to %zu are allowed",
				         core->ids.size(), kPerfMaxCounters);
				return false;
			}

			uint32_t history = cfg.historySize == 0 ? kDefaultHistorySize : cfg.historySize;
			if (history > kMaxHistorySize) {
				LogPrint(WARN_LOG, "perf: history cut to %u rounds", (unsigned)kMaxHistorySize);
				history = kMaxHistorySize;
			}
			core->ring.resize(history);
			auto empty = std::make_shared<PerfSnapshot>();
			empty->intervalMs = core->intervalMs;
			core->newest = std::move(empty);

			core->collector.reset(CCThread::ThreadFactory::createThread(
				STD_THREAD, PerfCore::collectorMain, core.get(), nullptr, 0));
			if (!core->collector) {
				LogPrint(ERROR_LOG, "perf: no thread");
				return false;
			}
			core->collector->start();
			std::atomic_store(&gCore, core);
		} catch (const std::exception& e) {
			LogPrint(ERROR_LOG, "perf: init failed: %s", e.what());
			return false;
		} catch (...) {
			LogPrint(ERROR_LOG, "perf: init failed: unknown exception");
			return false;
		}
		return true;
	}

	void PerformanceMgmt::Stop() {
		if (auto core = current()) core->stop();
	}

	void PerformanceMgmt::Reset() {
		auto core = std::atomic_exchange(&gCore, std::shared_ptr<PerfCore>());
		if (!core) return;
		core->stop();
		// Here, on the main thread: a reader may hold the core a moment longer.
		core->sources.clear();
	}

	std::shared_ptr<const PerfSnapshot> PerformanceMgmt::latest() {
		auto core = current();
		if (!core) return nullptr;
		LockGuard guard(*core->lock);
		return core->newest;
	}

	std::vector<std::shared_ptr<const PerfSnapshot>> PerformanceMgmt::history() {
		std::vector<std::shared_ptr<const PerfSnapshot>> rounds;
		auto core = current();
		if (!core) return rounds;
		const size_t size = core->ring.size();        // fixed: read without the lock
		rounds.reserve(size);
		{
			LockGuard guard(*core->lock);
			const size_t oldest = (core->next + size - core->used) % size;
			for (size_t i = 0; i < core->used; ++i) rounds.push_back(core->ring[(oldest + i) % size]);
		}
		return rounds;
	}
}
