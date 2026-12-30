// PerfPollCommand: the client side of PERF_GET. The server is played by the test through a fake
// channel of the router, so that every answer (and every send failure) is chosen here.
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <memory>
#include <mutex>
#include <stdexcept>
#include <thread>
#include <vector>

#include "command/PerfPollCommand.h"
#include "message/PerfGetReply.h"
#include "messaging/MessageRouter.h"
#include "messaging/PerfMessages.h"
#include "test_helpers.h"

using CCCommand::PerfPollResult;
using CCCommand::PerfPollSample;
using CCMessaging::MessageRouter;
using CCWorker::WorkerManagement;

namespace {
	enum ChannelMode { kDeliver, kRefuse, kThrow };

	struct PollChannel : CCMessaging::IChannel {
		struct Request {
			uint64_t tid;
			int len;
			uint16_t id;
			std::chrono::steady_clock::time_point at;
		};
		std::mutex m;
		std::vector<Request> requests;                // every attempt, also the failed ones
		int mode = kDeliver;

		CCPeer::PeerType peerType() const override { return CCPeer::PeerType::Udp; }
		int sendBytes(const uint8_t* buf, int len, uint64_t) override {
			std::lock_guard<std::mutex> g(m);
			uint64_t tid = 0;
			for (int i = 4; i < 12 && len >= 14; ++i) tid = (tid << 8) | buf[i];
			const uint16_t id = len >= 14 ? static_cast<uint16_t>((buf[0] << 8) | buf[1]) : 0;
			requests.push_back(Request{tid, len, id, std::chrono::steady_clock::now()});
			if (mode == kThrow) throw std::runtime_error("send failed");
			return mode == kRefuse ? -1 : len;
		}
		void set(int to) {
			std::lock_guard<std::mutex> g(m);
			mode = to;
		}
		size_t count() {
			std::lock_guard<std::mutex> g(m);
			return requests.size();
		}
		Request at(size_t i) {
			std::lock_guard<std::mutex> g(m);
			return requests.at(i);
		}
	};

	struct Events {
		std::mutex m;
		std::vector<std::pair<PerfPollResult, PerfPollSample>> list;
		bool throwNext = false;

		void on(PerfPollResult r, const PerfPollSample& s) {
			std::lock_guard<std::mutex> g(m);
			list.emplace_back(r, s);
			if (throwNext) {
				throwNext = false;
				throw std::runtime_error("callback failed");
			}
		}
		void throwOnce() {
			std::lock_guard<std::mutex> g(m);
			throwNext = true;
		}
		size_t count() {
			std::lock_guard<std::mutex> g(m);
			return list.size();
		}
		std::pair<PerfPollResult, PerfPollSample> at(size_t i) {
			std::lock_guard<std::mutex> g(m);
			return list.at(i);
		}
	};

	struct PollRig {
		std::shared_ptr<PollChannel> channel = std::make_shared<PollChannel>();
		std::shared_ptr<Events> events = std::make_shared<Events>();
		uint32_t channelId = 0;
		PollRig() {
			WorkerManagement::Init(1);
			MessageRouter::Reset();
			MessageRouter::Init();
			CCMessaging::registerPerfMessages();
			MessageRouter::registerMessage(0x2302, [] { return std::make_unique<TestIpMsg>(); });
			channelId = MessageRouter::addChannel(channel);
		}
		~PollRig() { stop(); }
		void stop() {
			if (!channelId) return;
			channelId = 0;
			MessageRouter::Stop();
			WorkerManagement::Shutdown();
			MessageRouter::Close();
			MessageRouter::Reset();
		}
		bool start(uint64_t periodMs, uint64_t replyTimeoutMs) {
			CCCommand::PerfPollConfig pc;
			pc.periodMs = periodMs;
			pc.replyTimeoutMs = replyTimeoutMs;
			auto ev = events;
			return CCCommand::PerfPollCommand::create(testPeer(channelId, 1), pc,
				CCCommand::PerfPollCommand::SampleCallback(
					[ev](PerfPollResult r, const PerfPollSample& s) { ev->on(r, s); }));
		}
		bool waitRequest(size_t n) { return waitUntil([&] { return channel->count() >= n; }, 3000); }
		bool waitEvent(size_t n) { return waitUntil([&] { return events->count() >= n; }, 3000); }

		void deliver(const CCMessage::IIPBaseMessage& msg) {
			uint8_t buf[2048];
			const int n = msg.encode(buf, sizeof(buf));
			CCMessage::stampWireLengthAndSeq(buf, n);
			MessageRouter::onReceive(channelId, buf, n, 1);
		}
		// Waits for request number i (0 based) and answers it with these counters.
		bool answer(size_t i, const std::vector<std::pair<uint16_t, uint64_t>>& values, uint32_t seq = 5) {
			if (!waitRequest(i + 1)) return false;
			CCMessage::PerfGetReply rsp;
			rsp.setTID(channel->at(i).tid);
			rsp.setSample(seq, 40, 30000);
			for (const auto& v : values) rsp.add(v.first, v.second);
			deliver(rsp);
			return true;
		}
	};

	using Values = std::vector<std::pair<uint16_t, uint64_t>>;
	Values flat(const PerfPollSample& s) {
		Values out;
		for (const auto& e : s.values) out.emplace_back(e.id, e.value);
		return out;
	}
}

TEST(perf_poll_periodic) {
	// The period, and a server that stays silent: at most one request waits (the reply timeout is
	// cut to half the period), polling goes on.
	{
		PollRig rig;
		REQUIRE(rig.start(200, 60000));
		REQUIRE(rig.waitEvent(1));                            // long before the 60 s asked for
		CHECK(rig.channel->count() == 1);
		CHECK(rig.events->at(0).first == PerfPollResult::Timeout);
		CHECK(rig.events->at(0).second.values.empty());
		REQUIRE(rig.waitRequest(4));
		CHECK(rig.channel->at(0).id == 0x1301);
		CHECK(rig.channel->at(0).len == 14);
		CHECK(rig.channel->at(0).tid != rig.channel->at(1).tid);
		const auto three = std::chrono::duration_cast<std::chrono::milliseconds>(
			rig.channel->at(3).at - rig.channel->at(0).at).count();
		CHECK(three >= 500);                                  // 3 periods of 200 ms
		// Shut down while a request may wait for its reply: no more callbacks.
		rig.stop();
		const size_t events = rig.events->count();
		const size_t requests = rig.channel->count();
		std::this_thread::sleep_for(std::chrono::milliseconds(300));
		CHECK(rig.events->count() == events);
		CHECK(rig.channel->count() == requests);
	}
	// Answers, values that cannot be true, a wrong reply, a callback that throws.
	{
		PollRig rig;
		REQUIRE(rig.start(300, 2000));

		REQUIRE(rig.answer(0, {{1, 10000}, {2, 3920}, {3, 3920}, {999, UINT64_MAX}}, 12));
		REQUIRE(rig.waitEvent(1));
		auto e = rig.events->at(0);
		CHECK(e.first == PerfPollResult::Ok);
		CHECK(e.second.seq == 12 && e.second.ageMs == 40 && e.second.intervalMs == 30000);
		CHECK((flat(e.second) == Values{{1, 10000}, {2, 3920}, {3, 3920}, {999, UINT64_MAX}}));

		const struct { Values in, out; } cases[] = {
			{{{1, 10001}, {2, 5}, {3, 10}}, {{2, 5}, {3, 10}}},          // cpu above 100 %
			{{{1, 7}, {2, 0}, {3, 0}}, {{1, 7}}},                        // ram_total 0: no RAM at all
			{{{1, 7}, {2, 5}, {3, 0}}, {{1, 7}}},
			{{{3, 0}}, {}},
			{{{1, 7}, {2, 11}, {3, 10}}, {{1, 7}}},                      // more used than there is
			{{}, {}},                                                    // nothing collected: fine
		};
		size_t n = 1;
		for (const auto& c : cases) {
			REQUIRE(rig.answer(n, c.in));
			REQUIRE(rig.waitEvent(n + 1));
			e = rig.events->at(n);
			CHECK(e.first == PerfPollResult::Ok);
			if (flat(e.second) != c.out) std::fprintf(stderr, "case %zu\n", n);
			CHECK(flat(e.second) == c.out);
			++n;
		}

		// A message of another kind with the TID of the request.
		REQUIRE(rig.waitRequest(n + 1));
		rig.deliver(TestIpMsg(0x2302, rig.channel->at(n).tid));
		REQUIRE(rig.waitEvent(n + 1));
		CHECK(rig.events->at(n).first == PerfPollResult::BadReply);
		CHECK(rig.events->at(n).second.values.empty());
		++n;

		rig.events->throwOnce();
		REQUIRE(rig.answer(n, {{1, 1}}));
		REQUIRE(rig.waitEvent(n + 1));
		++n;
		REQUIRE(rig.answer(n, {{1, 2}}));                     // still asking
		REQUIRE(rig.waitEvent(n + 1));
		CHECK(rig.events->at(n).first == PerfPollResult::Ok);
		CHECK((flat(rig.events->at(n).second) == Values{{1, 2}}));
	}
	// The send fails (refused, then an exception) and works again later.
	{
		PollRig rig;
		rig.channel->set(kRefuse);
		REQUIRE(rig.start(100, 2000));
		REQUIRE(rig.waitEvent(2));
		CHECK(rig.events->at(0).first == PerfPollResult::SendFailed);
		CHECK(rig.events->at(1).first == PerfPollResult::SendFailed);
		rig.channel->set(kThrow);
		const size_t n = rig.events->count();
		REQUIRE(rig.waitEvent(n + 2));
		CHECK(rig.events->at(n + 1).first == PerfPollResult::SendFailed);
		rig.channel->set(kDeliver);
		size_t seen = rig.channel->count();
		bool ok = false;
		// The request sent just before the switch may still fail: take one of the next ones.
		for (int tries = 0; tries < 10 && !ok; ++tries) {
			REQUIRE(rig.answer(seen, {{1, 3}}));
			ok = waitUntil([&] {
				std::lock_guard<std::mutex> g(rig.events->m);
				return !rig.events->list.empty() && rig.events->list.back().first == PerfPollResult::Ok;
			}, 100);
			++seen;
		}
		CHECK(ok);
	}
}
