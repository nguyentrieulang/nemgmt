#ifndef FIFO_ENDPOINT_H_CCPLATFORM
#define FIFO_ENDPOINT_H_CCPLATFORM
#include <memory>
#include <string>
#include <vector>
#include "../lock/ILock.h"
#include "../log/LogRateLimit.h"
#include "IEndpoint.h"
#include "RxThread.h"

namespace CCTransport {
	// A named pipe (Linux FIFO) that this endpoint reads. Peers are other FIFO paths, named by
	// fifoAddress(). Each frame is written with a single write() of at most PIPE_BUF bytes:
	//   u16 frameLen (big-endian, = 2 + pathLen + payloadLen)
	//   u16 pathLen  (big-endian)
	//   path bytes   (the sender's own FIFO path, so the receiver can answer)
	//   payload      (<= kMaxPayload)
	// open(): creates the FIFO with mode 0600, or reuses an existing one only if it is a FIFO
	// (not a symlink) owned by this user with mode 0600 and no other endpoint reads it (open
	// fails: one reader per path, like a busy UDP port). Two endpoints opening the same new (or stale)
	// path at the same instant are not detected.
	// The sender path in a frame is not authenticated: any local process that can write to our
	// FIFO can claim any path. At most 4096 new sender paths are learnt per process; frames from
	// further new paths arrive with address 0 (no reply possible).
	class FifoEndpoint : public IEndpoint {
		public:
			static constexpr size_t kMaxPathLen = 255;

			explicit FifoEndpoint(const std::string& path);
			~FifoEndpoint() override;
			bool open(RxCallback onReceive) override;
			int  sendTo(const uint8_t* buf, int len, uint64_t addr) override;
			void close() override;
			const char* kind() const override { return "fifo"; }

		private:
			void onReadable();       // receive thread
			void dispatchFrames();   // receive thread

			const std::string mPath;
			std::unique_ptr<CCLock::ILock> mLock;   // guards the fds and mState, never held around the callback
			int mRdFd = -1;
			int mDummyWrFd = -1;     // keeps a writer open so the reader never sees EOF
			bool mCreated = false;   // this endpoint made the FIFO and unlinks it on close
			enum class State { Fresh, Open, Closed } mState = State::Fresh;
			RxCallback mCallback;    // set before the thread starts, read only by it
			std::vector<uint8_t> mPending;   // receive thread only: bytes of incomplete frames
			CCLog::LogRateLimit mBadFrameLimit;    // receive thread only
			CCLog::LogRateLimit mBadPathLimit;     // receive thread only
			CCLog::LogRateLimit mNotFifoLimit;     // this and the next three: guarded by mLock
			CCLog::LogRateLimit mOpenFailLimit;
			CCLog::LogRateLimit mFstatLimit;
			CCLog::LogRateLimit mWriteFailLimit;
			RxThread mRx;
	};
}
#endif
