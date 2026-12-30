#include "TxLedger.h"
#include <vector>
#include "../log/ILog.h"
#include "TidTable.h"

namespace CCWorker {
	TxLedger::TxLedger(uint16_t workerIndex, TimerHeap& timers)
		: mIndex(workerIndex),
		  mTimers(timers) {
	}

	uint64_t TxLedger::sendRequest(CCCommand::CmdId cmd, ISender& sender, CCMessage::IIPBaseMessage& req,
	                               const CCPeer::IPeer& to, uint64_t timeoutMs, bool awaitReply) {
		CCCommand::CommandRef owner;
		owner.worker = mIndex;
		owner.id = cmd;
		// Insert before send, so a reply that arrives during send can be routed.
		// It is processed only after the current callback returns, by which time mTx is set.
		uint64_t tid = TidTable::allocAndInsert(owner);
		if (tid == 0) {
			LogPrint(ERROR_LOG, "worker %u: tid table is full", (unsigned)mIndex);
			return 0;
		}
		req.setTID(tid);
		int rc;
		try {
			rc = sender.send(to, req);
		} catch (...) {
			TidTable::erase(tid);   // do not leak the tid when send throws
			throw;
		}
		if (rc < 0) {
			TidTable::erase(tid);
			return 0;
		}
		if (!awaitReply) {                       // fire and forget
			TidTable::erase(tid);
			return tid;
		}
		uint64_t timerId = 0;
		bool timerAdded = false;
		try {
			timerId = mTimers.add(cmd, TimerHeap::Clock::now(), timeoutMs,
			                      TimerKind::ReplyTimeout, tid);
			timerAdded = true;
			mTx[tid] = Pending{cmd, timerId};
			mTxByCmd[cmd].insert(tid);
		} catch (...) {
			// Undo partial bookkeeping (bad_alloc). None of the calls below allocates:
			// they only erase from containers, and TidTable::erase only takes its mutex.
			if (timerAdded) mTimers.take(timerId);
			mTx.erase(tid);
			auto byCmd = mTxByCmd.find(cmd);
			if (byCmd != mTxByCmd.end()) {
				byCmd->second.erase(tid);
				if (byCmd->second.empty()) mTxByCmd.erase(byCmd);
			}
			TidTable::erase(tid);
			throw;
		}
		return tid;
	}

	bool TxLedger::sendReply(ISender& sender, CCMessage::IIPBaseMessage& rsp,
	                         const CCPeer::IPeer& to, uint64_t tid) {
		rsp.setTID(tid);
		return sender.send(to, rsp) >= 0;
	}

	bool TxLedger::sendNotify(ISender& sender, CCMessage::IIPBaseMessage& msg, const CCPeer::IPeer& to) {
		msg.setTID(0);
		return sender.send(to, msg) >= 0;
	}

	uint64_t TxLedger::newJobId() {
		return mNextJobId++;
	}

	void TxLedger::armJob(CCCommand::CmdId cmd, uint64_t jobId, uint64_t timeoutMs) {
		uint64_t timerId = mTimers.add(cmd, TimerHeap::Clock::now(), timeoutMs,
		                               TimerKind::JobTimeout, jobId);
		try {
			mJobs[jobId] = Pending{cmd, timerId};
			mJobsByCmd[cmd].insert(jobId);
		} catch (...) {
			// Undo partial bookkeeping (bad_alloc). None of the calls below allocates:
			// they only erase from containers or take an existing timer out.
			mTimers.take(timerId);
			mJobs.erase(jobId);
			auto byCmd = mJobsByCmd.find(cmd);
			if (byCmd != mJobsByCmd.end()) {
				byCmd->second.erase(jobId);
				if (byCmd->second.empty()) mJobsByCmd.erase(byCmd);
			}
			throw;
		}
	}

	bool TxLedger::matchReply(uint64_t tid, CCCommand::CmdId cmd) {
		auto it = mTx.find(tid);
		if (it == mTx.end() || it->second.cmd != cmd) return false;   // late, duplicate, or not ours
		uint64_t timerId = it->second.timerId;
		eraseTx(tid);
		mTimers.take(timerId);
		return true;
	}

	bool TxLedger::matchJobResult(uint64_t jobId, CCCommand::CmdId cmd) {
		auto it = mJobs.find(jobId);
		if (it == mJobs.end() || it->second.cmd != cmd) return false;   // late or command gone
		uint64_t timerId = it->second.timerId;
		eraseJob(jobId);
		mTimers.take(timerId);
		return true;
	}

	bool TxLedger::matchReplyTimeout(uint64_t tid, CCCommand::CmdId cmd) {
		auto it = mTx.find(tid);
		if (it == mTx.end() || it->second.cmd != cmd) return false;
		eraseTx(tid);
		return true;
	}

	bool TxLedger::matchJobTimeout(uint64_t jobId, CCCommand::CmdId cmd) {
		auto it = mJobs.find(jobId);
		if (it == mJobs.end() || it->second.cmd != cmd) return false;
		eraseJob(jobId);                         // a late result is now dropped
		return true;
	}

	void TxLedger::commandStopped(CCCommand::CmdId cmd) {
		auto tx = mTxByCmd.find(cmd);
		if (tx != mTxByCmd.end()) {
			// No allocation: this runs on the stop path and must not throw. Walk the per-command
			// set in place; only mTx (a different container) is modified while iterating.
			for (uint64_t tid : tx->second) {
				mTx.erase(tid);
				TidTable::erase(tid);
			}
			mTxByCmd.erase(tx);
		}
		auto jobs = mJobsByCmd.find(cmd);
		if (jobs != mJobsByCmd.end()) {
			for (uint64_t jobId : jobs->second) mJobs.erase(jobId);   // jobs run on; results dropped
			mJobsByCmd.erase(jobs);
		}
	}

	void TxLedger::clearAll() {
		for (const auto& e : mTx) TidTable::erase(e.first);
		mTx.clear();
		mTxByCmd.clear();
		mJobs.clear();                           // their jobs still finish on the pool; results are dropped
		mJobsByCmd.clear();
	}

	size_t TxLedger::txCountOf(CCCommand::CmdId cmd) const {
		auto it = mTxByCmd.find(cmd);
		return it == mTxByCmd.end() ? 0 : it->second.size();
	}

	size_t TxLedger::jobCountOf(CCCommand::CmdId cmd) const {
		auto it = mJobsByCmd.find(cmd);
		return it == mJobsByCmd.end() ? 0 : it->second.size();
	}

	void TxLedger::eraseTx(uint64_t tid) {
		auto it = mTx.find(tid);
		if (it != mTx.end()) {
			CCCommand::CmdId cmd = it->second.cmd;
			mTx.erase(it);
			auto byCmd = mTxByCmd.find(cmd);
			if (byCmd != mTxByCmd.end()) {
				byCmd->second.erase(tid);
				if (byCmd->second.empty()) mTxByCmd.erase(byCmd);
			}
		}
		TidTable::erase(tid);                    // even if unknown here: never leave a tid behind
	}

	void TxLedger::eraseJob(uint64_t jobId) {
		auto it = mJobs.find(jobId);
		if (it == mJobs.end()) return;
		CCCommand::CmdId cmd = it->second.cmd;
		mJobs.erase(it);
		auto byCmd = mJobsByCmd.find(cmd);
		if (byCmd != mJobsByCmd.end()) {
			byCmd->second.erase(jobId);
			if (byCmd->second.empty()) mJobsByCmd.erase(byCmd);
		}
	}
}
