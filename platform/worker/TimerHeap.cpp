#include "TimerHeap.h"
#include <new>

namespace CCWorker {
	uint64_t TimerHeap::add(CCCommand::CmdId cmd, Clock::time_point now, uint64_t ms,
	                        TimerKind kind, uint64_t arg) {
		if (ms > kMaxTimerMs) ms = kMaxTimerMs;
		// kMaxTimerMs milliseconds fits in int64, so the duration itself does not overflow.
		Clock::time_point deadline = now + std::chrono::milliseconds(
			static_cast<std::chrono::milliseconds::rep>(ms));
		uint64_t id = mNextId++;
		try {
			mActive[id] = Owner{cmd, kind, arg};
			mByCmd[cmd].insert(id);
			mHeap.push(Entry{deadline, id, cmd, kind, arg});
		} catch (...) {
			// Strong guarantee on bad_alloc. unregister() only erases (no allocation, does not throw):
			// it drops mActive[id], drops id from mByCmd and removes a set left empty by operator[].
			// A failed push leaves the heap unchanged; nextDeadline() lazily skips ids not in mActive.
			unregister(id, cmd);
			throw;
		}
		return id;
	}

	bool TimerHeap::cancel(CCCommand::CmdId cmd, uint64_t timerId) {
		auto it = mActive.find(timerId);
		if (it == mActive.end() || it->second.cmd != cmd || it->second.kind != TimerKind::User)
			return false;
		unregister(timerId, cmd);
		compactIfNeeded();
		return true;
	}

	void TimerHeap::cancelAll(CCCommand::CmdId cmd) {
		auto it = mByCmd.find(cmd);
		if (it == mByCmd.end()) return;
		for (uint64_t id : it->second) mActive.erase(id);
		mByCmd.erase(it);
		compactIfNeeded();
	}

	bool TimerHeap::nextDeadline(Clock::time_point& out) {
		while (!mHeap.empty() && mActive.find(mHeap.top().timerId) == mActive.end())
			mHeap.pop();
		if (mHeap.empty()) return false;
		out = mHeap.top().deadline;
		return true;
	}

	void TimerHeap::collectExpired(Clock::time_point now, std::vector<Fired>& out) {
		while (!mHeap.empty() && mHeap.top().deadline <= now) {
			const Entry& e = mHeap.top();
			if (mActive.find(e.timerId) != mActive.end())
				out.push_back(Fired{e.cmd, e.timerId, e.kind, e.arg, e.deadline});   // may throw: entry still in heap
			mHeap.pop();                                                              // only after it is safely in out
		}
	}

	bool TimerHeap::take(uint64_t timerId) {
		auto it = mActive.find(timerId);
		if (it == mActive.end()) return false;
		unregister(timerId, it->second.cmd);
		return true;
	}

	void TimerHeap::unregister(uint64_t timerId, CCCommand::CmdId cmd) {
		mActive.erase(timerId);
		auto it = mByCmd.find(cmd);
		if (it == mByCmd.end()) return;
		it->second.erase(timerId);
		if (it->second.empty()) mByCmd.erase(it);
	}

	void TimerHeap::compactIfNeeded() {
		// Filter heap entries that are still registered. Deadlines live only on the heap, so this
		// cannot rebuild from mActive alone. Ids already popped by collectExpired and not yet
		// take() are absent here and are not pushed back.
		if (mHeap.size() <= 2 * mActive.size() + kCompactSlack) return;
		// Compaction is only an optimisation, so on bad_alloc we skip it. The single allocation is
		// done up front, before the heap is touched; everything after it cannot throw:
		// - keep holds at most one entry per active id (ids are unique), so push_back stays
		//   within the reserved capacity;
		// - pop() only shrinks the underlying vector and keeps its capacity, and we push back at
		//   most as many entries as were popped, so push() never reallocates.
		// Hence the heap never loses a live timer and no exception escapes (cancel/cancelAll run
		// on the stop path after the bookkeeping is already changed).
		std::vector<Entry> keep;
		try {
			keep.reserve(mActive.size());
		} catch (const std::bad_alloc&) {
			return;
		}
		while (!mHeap.empty()) {
			Entry e = mHeap.top();
			mHeap.pop();
			auto it = mActive.find(e.timerId);
			if (it != mActive.end() && it->second.cmd == e.cmd) keep.push_back(e);
		}
		for (const Entry& e : keep) mHeap.push(e);
	}
}
