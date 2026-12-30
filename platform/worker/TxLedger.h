#ifndef TX_LEDGER_H_CCPLATFORM
#define TX_LEDGER_H_CCPLATFORM
#include <stddef.h>
#include <stdint.h>
#include <unordered_map>
#include <unordered_set>
#include "../command/CommandTypes.h"
#include "ISender.h"
#include "TimerHeap.h"

namespace CCWorker {
	// One worker's ledger of what it is waiting for: requests awaiting a reply (tx) and
	// blocking jobs awaiting a result. Worker thread only: no lock, no thread. It never calls a
	// command callback, and it returns values only (bool / ids / counts), never a reference into
	// its maps, because the caller runs callbacks right after a match and a callback may call
	// sendRequest()/armJob() again.
	//
	// It owns every TidTable::allocAndInsert/erase and every ISender::send of the worker. It
	// borrows the worker's TimerHeap to add and take the ReplyTimeout / JobTimeout timers of the
	// entries it holds. It does NOT cancelAll() timers (Worker does, before commandStopped()),
	// does NOT own the heap, and does not know the shutdown flag or the worker thread.
	class TxLedger {
		public:
			// timers must outlive the ledger and be the object Worker assigns TimerHeap() to.
			TxLedger(uint16_t workerIndex, TimerHeap& timers);
			TxLedger(const TxLedger&) = delete;
			TxLedger& operator=(const TxLedger&) = delete;

			// ---- sending (Worker checked thread, message kind and sender first)
			// Returns the tid, or 0 on failure (nothing left behind: no tid in TidTable, no entry,
			// no timer). Order: TidTable::allocAndInsert (0 = table full: return 0, no send) ->
			// sender.send (< 0: TidTable::erase, return 0) -> awaitReply == false: TidTable::erase,
			// return tid (fire and forget) -> timers.add(ReplyTimeout, arg = tid), record tx, return tid.
			// Sets req's TID. A reply that arrives during send() is only queued by the router and is
			// handled in a later turn, after the record exists.
			uint64_t sendRequest(CCCommand::CmdId cmd, ISender& sender, CCMessage::IIPBaseMessage& req,
			                     const CCPeer::IPeer& to, uint64_t timeoutMs, bool awaitReply);
			// Sets rsp's TID and sends. No state. true if send() >= 0.
			bool     sendReply(ISender& sender, CCMessage::IIPBaseMessage& rsp,
			                   const CCPeer::IPeer& to, uint64_t tid);
			// Sets msg's TID to 0 and sends. No state (the ledger owns every send of the worker).
			bool     sendNotify(ISender& sender, CCMessage::IIPBaseMessage& msg, const CCPeer::IPeer& to);

			// ---- jobs (the pool submit stays in Worker)
			// Next jobId: never 0, per ledger, never reused. Consumed even if the submit then fails.
			uint64_t newJobId();
			// Call only AFTER the submit succeeded: timers.add(JobTimeout, arg = jobId) and record the job.
			void     armJob(CCCommand::CmdId cmd, uint64_t jobId, uint64_t timeoutMs);

			// ---- matching: true = it was pending and owned by cmd; it is now erased (and, for
			// matchReply/matchJobResult, its timer taken). false = nothing changed.
			bool matchReply(uint64_t tid, CCCommand::CmdId cmd);          // erase tx + TidTable::erase + timers.take
			bool matchJobResult(uint64_t jobId, CCCommand::CmdId cmd);    // erase job + timers.take
			bool matchReplyTimeout(uint64_t tid, CCCommand::CmdId cmd);   // timer already taken by Worker
			bool matchJobTimeout(uint64_t jobId, CCCommand::CmdId cmd);   // timer already taken by Worker

			// ---- cleanup
			// cmd is stopping. Call after timers.cancelAll(cmd). Erases every tx of cmd
			// (TidTable::erase each tid) and every job of cmd (the job still runs on the pool; its
			// result is dropped later by matchJobResult() returning false). No callback.
			void commandStopped(CCCommand::CmdId cmd);
			// Worker is shutting down. TidTable::erase every pending tid, clear every entry. Call
			// BEFORE the worker replaces its TimerHeap. Does not reset the jobId counter.
			void clearAll();

			// ---- for tests and checks
			size_t txCount() const    { return mTx.size(); }
			size_t jobCount() const   { return mJobs.size(); }
			size_t txCountOf(CCCommand::CmdId cmd) const;
			size_t jobCountOf(CCCommand::CmdId cmd) const;

		private:
			struct Pending { CCCommand::CmdId cmd; uint64_t timerId; };
			void eraseTx(uint64_t tid);      // maps + TidTable::erase; not the timer
			void eraseJob(uint64_t jobId);   // maps; not the timer

			const uint16_t mIndex;
			TimerHeap&     mTimers;
			// J1: mJobs and mJobsByCmd agree, no empty set; every pending jobId has exactly one
			// active JobTimeout timer with arg == jobId. Same shape for mTx / mTxByCmd with ReplyTimeout.
			std::unordered_map<uint64_t, Pending>                                      mTx;         // tid -> tx
			std::unordered_map<CCCommand::CmdId, std::unordered_set<uint64_t>>         mTxByCmd;
			uint64_t                                                                   mNextJobId = 1;   // never 0
			std::unordered_map<uint64_t, Pending>                                      mJobs;       // jobId -> job
			std::unordered_map<CCCommand::CmdId, std::unordered_set<uint64_t>>         mJobsByCmd;
	};
}
#endif
