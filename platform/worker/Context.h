#ifndef CONTEXT_H_CCPLATFORM
#define CONTEXT_H_CCPLATFORM
#include <stdint.h>
#include <memory>
#include "../command/CommandTypes.h"
#include "../message/IMessage.h"
#include "../peermgmt/IPeer.h"
#include "JobResult.h"

namespace CCWorker {
	class Worker;

	// Passed by the worker to a command callback. Only valid while that callback runs: do not store it.
	class Context {
		public:
			Context(Worker& worker, CCCommand::CmdId id);
			Context(const Context&) = delete;
			Context& operator=(const Context&) = delete;

			CCCommand::CommandRef self() const;
			// In onShutdown: startTimer and runBlocking return 0; sendRequest sends and returns the
			// tid but arms no reply-timeout (no reply will be delivered); reply and sendNotify work as usual.
			//
			// One-shot timer. Returns an id >= 1. ms above ~34 years (2^40 ms) is clamped.
			// A timer started while handling an event is considered in this turn's dispatchTimers.
			// A timer started from onTimeout (including 0 ms) runs on a later turn.
			uint64_t startTimer (uint64_t ms);
			// Exact: after cancelTimer returns, onTimeout for that id never arrives. Cancelling another
			// command's timer, or an unknown, fired or cancelled id, does nothing.
			void     cancelTimer(uint64_t timerId);

			// Allocates a tid, sends req to `to`, and arms one ReplyTimeout.
			// Returns the tid, or 0 if called off the worker thread, req is not a request,
			// `to` is null, there is no sender, the tid table is full, or the send fails.
			// Return from this callback before timeoutMs elapses. A reply posted while the
			// callback is still running is handled on the next turn, but a reply-timeout that
			// is already due fires at the end of this turn, before that queued reply.
			uint64_t sendRequest(std::unique_ptr<CCMessage::IIPBaseMessage> req,
			                     const CCPeer::PeerPtr& to, uint64_t timeoutMs);
			// Sends rsp to where the request that created this command came from, with that
			// request's TID. rsp's MsgID must be (request & 0x0FFF) | 0x2000. false if called off the
			// worker thread, rsp is null or not a reply, this command was not created from a request
			// (WorkerManagement::createFromRequest), the MsgID does not answer that request, it
			// already replied, there is no sender, or the send fails (a failed send may be retried).
			// May be called from any callback, including onJobResult, onTimeout and onShutdown.
			bool     reply(std::unique_ptr<CCMessage::IIPBaseMessage> rsp);
			// Sender of the message that created this command (peerId() is 0); null if the command
			// was not created from a received message, or off the worker thread.
			CCPeer::PeerPtr requestPeer() const;
			// Sends one notify (0x3xxx) once; no answer is expected and no state is kept.
			// false if off the worker thread, msg is null or not a notify, `to` is null, there is
			// no sender, or the send fails. The message is sent with TID 0.
			// msg is consumed by each call: one message per destination.
			bool     sendNotify(std::unique_ptr<CCMessage::IIPBaseMessage> msg, const CCPeer::PeerPtr& to);

			// Runs fn on the blocking pool and arms one JobTimeout of timeoutMs.
			// Returns a jobId >= 1 (per worker), or 0 if called off the worker thread, fn is empty,
			// there is no pool, or the pool queue is full. For a non-zero jobId exactly one of
			// onJobResult / onJobTimeout runs later (none if the command has stopped by then).
			// A job that times out is not cancelled: it runs to the end and its result is dropped.
			// cancelTimer cannot cancel the JobTimeout.
			// fn runs on another thread: capture values only, never `this`, a command reference
			// or the Context. Example:
			//
			//   struct FileResult : CCWorker::JobResult { std::string data; };
			//   int onStart(Context& ctx, const IMessage*) override {
			//       std::string path = mPath;                                   // copy, never capture this
			//       mJob = ctx.runBlocking([path] {
			//           auto r = std::make_unique<FileResult>(); r->data = readFile(path); return r;
			//       }, 5000);
			//       return mJob ? CMD_CONTINUE : CMD_STOP;
			//   }
			//   int onJobResult(Context&, uint64_t, std::unique_ptr<JobResult> r) override {
			//       if (auto* e = dynamic_cast<JobError*>(r.get())) LogPrint(ERROR_LOG, "%s", e->what.c_str());
			//       return CMD_STOP;
			//   }
			uint64_t runBlocking(BlockingFn fn, uint64_t timeoutMs);

		private:
			Worker&          mWorker;
			CCCommand::CmdId mId;
	};
}

#endif
