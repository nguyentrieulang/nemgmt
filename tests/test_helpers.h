#pragma once
// Shared helpers for worker/command tests (Task 3 and later).
#include <atomic>
#include <cstdint>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>
#include <unistd.h>

#include "command/CommandTypes.h"
#include "command/ICommand.h"
#include "message/IMessage.h"
#include "messaging/MessageRouter.h"
#include "worker/Context.h"
#include "worker/JobResult.h"
#include "worker/WorkerConfig.h"
#include "worker/worker.h"
#include "testlib.h"

// Message with an int payload; counts destructions so tests can prove ownership/freeing.
struct TestMsg : public CCMessage::IMessage {
    explicit TestMsg(int v) : payload(v) {}
    ~TestMsg() override { destroyed++; }
    int payload;
    static inline std::atomic<int> destroyed{0};
};

// Records everything that happens to the ProbeCmd instances that share it.
// Hooks must be set before the commands are created and not changed afterwards.
struct Probe {
    std::atomic<int> started{0};
    std::atomic<int> messages{0};
    std::atomic<int> timeouts{0};
    std::atomic<int> replyTimeouts{0};
    std::atomic<int> jobResults{0};
    std::atomic<int> jobTimeouts{0};
    std::atomic<int> shutdowns{0};
    std::atomic<int> destroyed{0};
    std::atomic<int> initialPayload{-1};   // payload of the last TestMsg seen by onStart, -1 = null/other

    // Optional overrides: when set, the hook's return value replaces startRet / msgRet.
    std::function<int(CCWorker::Context&, const CCMessage::IMessage*)> startHook;
    std::function<int(CCWorker::Context&, const CCMessage::IMessage&)> msgHook;
    std::function<int(CCWorker::Context&, uint64_t timerId)> timeoutHook;
    std::function<int(CCWorker::Context&, uint64_t tid)> replyTimeoutHook;
    std::function<int(CCWorker::Context&, uint64_t jobId, std::unique_ptr<CCWorker::JobResult>)> jobHook;
    std::function<int(CCWorker::Context&, uint64_t jobId)> jobTimeoutHook;
    std::function<void(CCWorker::Context&)> shutdownHook;

    std::mutex mtx;
    std::vector<std::thread::id> startTids;
    std::vector<std::thread::id> callbackTids;     // every callback
    std::vector<std::thread::id> destructorTids;
    std::vector<std::thread::id> shutdownTids;     // onShutdown (not in callbackTids)
    std::vector<CCCommand::CommandRef> selfRefs;   // ctx.self() seen in onStart
    std::vector<int> messagePayloads;
    std::vector<uint64_t> timerIds;
    std::vector<uint64_t> replyTimeoutTids;
    std::vector<uint64_t> messageTids;   // getTID() of each IIPBaseMessage delivered to onMessage
    std::vector<uint64_t> jobIds;          // jobId of each onJobResult
    std::vector<uint64_t> jobTimeoutIds;   // jobId of each onJobTimeout
    // 'S' onStart, 'M' onMessage, 'T' onTimeout, 'R' onReplyTimeout, 'J' onJobResult,
    // 'X' onJobTimeout ('T' is taken by onTimeout), 'D' onShutdown
    std::vector<char> order;

    void recordCallback() {
        std::lock_guard<std::mutex> g(mtx);
        callbackTids.push_back(std::this_thread::get_id());
    }
};

class ProbeCmd : public CCCommand::ICommand {
public:
    ProbeCmd(std::shared_ptr<Probe> probe, int startRet, int msgRet)
        : mProbe(std::move(probe)), mStartRet(startRet), mMsgRet(msgRet) {}

    ~ProbeCmd() override {
        {
            std::lock_guard<std::mutex> g(mProbe->mtx);
            mProbe->destructorTids.push_back(std::this_thread::get_id());
        }
        mProbe->destroyed++;
    }

    int onStart(CCWorker::Context& ctx, const CCMessage::IMessage* initial) override {
        mProbe->recordCallback();
        {
            std::lock_guard<std::mutex> g(mProbe->mtx);
            mProbe->startTids.push_back(std::this_thread::get_id());
            mProbe->selfRefs.push_back(ctx.self());
            mProbe->order.push_back('S');
        }
        const TestMsg* t = dynamic_cast<const TestMsg*>(initial);
        mProbe->initialPayload = t ? t->payload : -1;
        mProbe->started++;
        if (mProbe->startHook) return mProbe->startHook(ctx, initial);
        return mStartRet;
    }

    int onMessage(CCWorker::Context& ctx, const CCMessage::IMessage& msg) override {
        mProbe->recordCallback();
        const TestMsg* t = dynamic_cast<const TestMsg*>(&msg);
        {
            std::lock_guard<std::mutex> g(mProbe->mtx);
            mProbe->messagePayloads.push_back(t ? t->payload : -1);
            const auto* ip = dynamic_cast<const CCMessage::IIPBaseMessage*>(&msg);
            if (ip) mProbe->messageTids.push_back(ip->getTID());
            mProbe->order.push_back('M');
        }
        mProbe->messages++;
        if (mProbe->msgHook) return mProbe->msgHook(ctx, msg);
        return mMsgRet;
    }

    int onTimeout(CCWorker::Context& ctx, uint64_t timerId) override {
        mProbe->recordCallback();
        {
            std::lock_guard<std::mutex> g(mProbe->mtx);
            mProbe->timerIds.push_back(timerId);
            mProbe->order.push_back('T');
        }
        mProbe->timeouts++;
        if (mProbe->timeoutHook) return mProbe->timeoutHook(ctx, timerId);
        return mMsgRet;
    }

    int onReplyTimeout(CCWorker::Context& ctx, uint64_t tid) override {
        mProbe->recordCallback();
        {
            std::lock_guard<std::mutex> g(mProbe->mtx);
            mProbe->replyTimeoutTids.push_back(tid);
            mProbe->order.push_back('R');
        }
        mProbe->replyTimeouts++;
        if (mProbe->replyTimeoutHook) return mProbe->replyTimeoutHook(ctx, tid);
        return CMD_STOP;
    }

    // Without a hook both return msgRet.
    int onJobResult(CCWorker::Context& ctx, uint64_t jobId, std::unique_ptr<CCWorker::JobResult> result) override {
        mProbe->recordCallback();
        {
            std::lock_guard<std::mutex> g(mProbe->mtx);
            mProbe->jobIds.push_back(jobId);
            mProbe->order.push_back('J');
        }
        mProbe->jobResults++;
        if (mProbe->jobHook) return mProbe->jobHook(ctx, jobId, std::move(result));
        return mMsgRet;
    }

    int onJobTimeout(CCWorker::Context& ctx, uint64_t jobId) override {
        mProbe->recordCallback();
        {
            std::lock_guard<std::mutex> g(mProbe->mtx);
            mProbe->jobTimeoutIds.push_back(jobId);
            mProbe->order.push_back('X');
        }
        mProbe->jobTimeouts++;
        if (mProbe->jobTimeoutHook) return mProbe->jobTimeoutHook(ctx, jobId);
        return mMsgRet;
    }

    void onShutdown(CCWorker::Context& ctx) override {
        {
            std::lock_guard<std::mutex> g(mProbe->mtx);
            mProbe->shutdownTids.push_back(std::this_thread::get_id());
            mProbe->order.push_back('D');
        }
        mProbe->shutdowns++;
        if (mProbe->shutdownHook) mProbe->shutdownHook(ctx);
    }

private:
    std::shared_ptr<Probe> mProbe;
    int mStartRet;
    int mMsgRet;
};

// Init on construction, Shutdown on destruction: an early REQUIRE return still shuts down.
struct WorkerSession {
    explicit WorkerSession(uint16_t n) { CCWorker::WorkerManagement::Init(n); }
    explicit WorkerSession(const CCWorker::WorkerConfig& cfg) { CCWorker::WorkerManagement::Init(cfg); }
    ~WorkerSession() { CCWorker::WorkerManagement::Shutdown(); }
    WorkerSession(const WorkerSession&) = delete;
    WorkerSession& operator=(const WorkerSession&) = delete;
};

// IP message that counts destructions. No VALUE: Length stays 0 (14-byte wire header only).
struct TestIpMsg : CCMessage::IIPBaseMessage {
    explicit TestIpMsg(uint16_t id = 0, uint64_t tid = 0) {
        setMsgID(id);
        setTID(tid);
    }
    ~TestIpMsg() override { destroyed++; }
    static inline std::atomic<int> destroyed{0};
};

// A peer for fake senders and fake channels; no endpoint is needed.
inline CCPeer::PeerPtr testPeer(uint32_t channel = 1, uint16_t port = 77) {
    return CCMessaging::MessageRouter::udpPeer(channel, "127.0.0.1", port);
}

// Records what the worker asked to send. fail != 0 makes send() return -1.
class FakeSender : public CCWorker::ISender {
public:
    struct Sent {
        CCPeer::PeerPtr to;     // a copy: compare with sameAddress()
        uint16_t id;
        uint64_t tid;
    };
    std::atomic<int> fail{0};

    int send(const CCPeer::IPeer& to, const CCMessage::IIPBaseMessage& msg) override {
        if (fail.load()) return -1;
        std::lock_guard<std::mutex> g(mtx);
        sent.push_back(Sent{to.withPeerId(to.peerId()), msg.getMsgID(), msg.getTID()});
        return 1;
    }
    std::vector<Sent> copy() {
        std::lock_guard<std::mutex> g(mtx);
        return sent;
    }

    std::mutex mtx;
    std::vector<Sent> sent;
};

// Installs a sender for the process and clears it on the way out.
struct SenderScope {
    explicit SenderScope(std::shared_ptr<CCWorker::ISender> sender) {
        CCWorker::WorkerManagement::SetSender(std::move(sender));
    }
    ~SenderScope() { CCWorker::WorkerManagement::SetSender(nullptr); }
    SenderScope(const SenderScope&) = delete;
    SenderScope& operator=(const SenderScope&) = delete;
};

// Job result with an int; counts destructions so tests can prove a dropped result is freed.
struct IntResult : CCWorker::JobResult {
    explicit IntResult(int value) : v(value) {}
    ~IntResult() override { destroyed++; }
    int v;
    static inline std::atomic<int> destroyed{0};
};

// A FIFO path for name, with any leftover removed. In the scratch directory of this process
// (/tmp, because a Windows drive mounted in WSL, /mnt/c, rejects mkfifo with EOPNOTSUPP).
inline std::string testFifoPath(const char* name) {
    std::string p = testScratchDir() + name;
    unlink(p.c_str());
    return p;
}
