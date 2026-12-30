#include "testlib.h"
#include "test_helpers.h"

#include <atomic>
#include <chrono>
#include <memory>
#include <mutex>
#include <set>
#include <thread>
#include <vector>

using CCCommand::CommandRef;
using CCWorker::WorkerManagement;

namespace {

struct StressState {
    std::atomic<int> destroyed{0};
    std::atomic<int> violations{0};   // callbacks seen after the command returned CMD_STOP
    std::atomic<int> messages{0};
    std::atomic<int> timeouts{0};
};

// Callback state is only touched on the owning worker thread, so `stopped` needs no lock.
class StressCmd : public CCCommand::ICommand {
public:
    explicit StressCmd(std::shared_ptr<StressState> st) : mSt(std::move(st)) {}
    ~StressCmd() override { mSt->destroyed++; }

    int onStart(CCWorker::Context& ctx, const CCMessage::IMessage*) override {
        if (mStopped) mSt->violations++;
        ctx.startTimer(10 + (unsigned)(ctx.self().id % 40));
        return CMD_CONTINUE;
    }
    int onMessage(CCWorker::Context&, const CCMessage::IMessage&) override {
        if (mStopped) { mSt->violations++; return CMD_STOP; }
        mSt->messages++;
        mStopped = true;
        return CMD_STOP;
    }
    int onTimeout(CCWorker::Context&, uint64_t) override {
        if (mStopped) { mSt->violations++; return CMD_STOP; }
        mSt->timeouts++;
        mStopped = true;
        return CMD_STOP;
    }
private:
    std::shared_ptr<StressState> mSt;
    bool mStopped = false;
};

}

TEST(stress_create_timer_message_stop) {
    const int kThreads = 4, kPer = 2500, kTotal = kThreads * kPer;
    auto st = std::make_shared<StressState>();
    std::mutex idMtx;
    std::set<CCCommand::CmdId> ids;
    std::atomic<int> invalid{0};
    auto t0 = std::chrono::steady_clock::now();
    {
        WorkerSession s(4);
        std::vector<std::thread> ts;
        for (int t = 0; t < kThreads; t++) {
            ts.emplace_back([&] {
                std::vector<CCCommand::CmdId> mine;
                for (int i = 0; i < kPer; i++) {
                    CommandRef ref = WorkerManagement::create<StressCmd>(nullptr, st);
                    if (!ref.valid()) { invalid++; continue; }
                    mine.push_back(ref.id);
                    if (ref.id % 2 == 0)
                        WorkerManagement::sendMessage(ref, std::unique_ptr<CCMessage::IMessage>(new TestMsg(1)));
                }
                std::lock_guard<std::mutex> g(idMtx);
                ids.insert(mine.begin(), mine.end());
            });
        }
        for (auto& th : ts) th.join();
        CHECK(invalid == 0);
        CHECK(ids.size() == (size_t)kTotal);
        CHECK(waitUntil([&] { return st->destroyed == kTotal; }, 10000));
        CHECK(st->destroyed == kTotal);
        CHECK(st->violations == 0);
    }
    long ms = (long)std::chrono::duration_cast<std::chrono::milliseconds>(
        std::chrono::steady_clock::now() - t0).count();
    printf("  stress: %d commands, %d via message, %d via timeout, %ld ms\n",
           kTotal, st->messages.load(), st->timeouts.load(), ms);
    CHECK(st->destroyed == kTotal);
    CHECK(st->violations == 0);
}
