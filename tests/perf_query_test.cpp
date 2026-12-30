// The server side of PERF_GET over real UDP, and a client of a server that has the feature off.
#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>

#include <atomic>
#include <chrono>
#include <cstdint>
#include <memory>
#include <mutex>
#include <thread>
#include <vector>

#include "command/PerfPollCommand.h"
#include "message/PerfGetReply.h"
#include "message/PerfGetRequest.h"
#include "messaging/MessageRouter.h"
#include "messaging/PerfMessages.h"
#include "performancemgmt/PerfMgmtConfig.h"
#include "performancemgmt/PerformanceMgmt.h"
#include "test_helpers.h"

using CCMessaging::MessageRouter;
using CCPerformance::PerformanceMgmt;
using CCWorker::WorkerManagement;

namespace {
	// ids of the source are all valid with value base + i, unless switched off.
	struct Switch {
		std::atomic<bool> fail{false};
		std::atomic<bool> hold{false};
		std::atomic<int> calls{0};
		std::atomic<uint64_t> base{0};
		int invalidRounds = 0;                        // the first rounds read nothing
	};

	class SwitchSource : public CCPerformance::ICounterSource {
		public:
			SwitchSource(std::vector<uint16_t> ids, std::shared_ptr<Switch> s) : ids_(std::move(ids)), s_(std::move(s)) {}
			const char* name() const override { return "switch"; }
			std::vector<uint16_t> ids() const override { return ids_; }
			void collect(std::vector<CCPerformance::PerfValue>& out) override {
				const int n = ++s_->calls;
				for (int i = 0; s_->hold && i < 5000; ++i)
					std::this_thread::sleep_for(std::chrono::milliseconds(1));
				if (s_->fail || n <= s_->invalidRounds) return;
				for (size_t i = 0; i < out.size(); ++i) {
					out[i].valid = true;
					out[i].value = s_->base + i;
				}
			}
		private:
			std::vector<uint16_t> ids_;
			std::shared_ptr<Switch> s_;
	};

	std::shared_ptr<Switch> addSwitch(CCPerformance::PerfMgmtConfig& cfg, std::vector<uint16_t> ids, uint64_t base) {
		auto s = std::make_shared<Switch>();
		s->base = base;
		cfg.sources.push_back(std::make_unique<SwitchSource>(std::move(ids), s));
		return s;
	}

	// Stops in the order of the server app, also when a REQUIRE returns early.
	struct PerfServer {
		std::vector<std::shared_ptr<Switch>> held;
		PerfServer() {
			PerformanceMgmt::Reset();
			WorkerManagement::Init(1);
			MessageRouter::Reset();
			MessageRouter::Init();
		}
		~PerfServer() {
			for (auto& s : held) s->hold = false;
			MessageRouter::Stop();
			PerformanceMgmt::Stop();
			WorkerManagement::Shutdown();
			MessageRouter::Close();
			PerformanceMgmt::Reset();
			MessageRouter::Reset();
		}
	};

	// A client that is only a socket: what it sees is what is on the wire.
	struct RawClient {
		int fd = -1;
		sockaddr_in server{};
		uint64_t tid = 100;
		explicit RawClient(uint16_t serverPort) {
			fd = ::socket(AF_INET, SOCK_DGRAM, 0);
			timeval tv{2, 0};
			::setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));
			server.sin_family = AF_INET;
			server.sin_port = htons(serverPort);
			::inet_pton(AF_INET, "127.0.0.1", &server.sin_addr);
		}
		~RawClient() { if (fd >= 0) ::close(fd); }
		bool ask(CCMessage::PerfGetReply& rsp) {
			CCMessage::PerfGetRequest req;
			req.setTID(++tid);
			uint8_t out[64];
			const int n = req.encode(out, sizeof(out));
			CCMessage::stampWireLengthAndSeq(out, n);
			if (::sendto(fd, out, n, 0, reinterpret_cast<sockaddr*>(&server), sizeof(server)) != n) return false;
			uint8_t in[2048];
			const ssize_t got = ::recv(fd, in, sizeof(in), 0);
			if (got <= 0) return false;
			return rsp.decode(in, static_cast<uint16_t>(got)) == got && rsp.getTID() == tid;
		}
	};

	std::vector<uint16_t> idsOf(const CCMessage::PerfGetReply& r) {
		std::vector<uint16_t> ids;
		for (const auto& e : r.entries()) ids.push_back(e.id);
		return ids;
	}

	uint32_t seqNow() {
		const auto s = PerformanceMgmt::latest();
		return s ? s->seq : 0;
	}
	bool waitSeq(uint32_t n) { return waitUntil([n] { return seqNow() >= n; }, 5000); }

	size_t liveCommands() {
		size_t n = 0;
		for (const auto& w : WorkerManagement::getStats()) n += w.liveCommands;
		return n;
	}
}

TEST(perf_query_replies_latest) {
	PerfServer srv;
	CCPerformance::PerfMgmtConfig cfg;
	cfg.intervalMs = 30000;                                   // rounds: at once, then about 1 s later
	auto cpu = addSwitch(cfg, {1}, 1325);
	cpu->invalidRounds = 1;                                   // a rate has no value from one read
	auto ram = addSwitch(cfg, {2, 3}, 812000);
	cpu->hold = true;
	srv.held.push_back(cpu);
	REQUIRE(PerformanceMgmt::Init(std::move(cfg)));
	REQUIRE(CCMessaging::registerPerfResponder());
	REQUIRE(MessageRouter::openUdp("127.0.0.1", testPort(39080)) != 0);
	RawClient client(testPort(39080));
	CCMessage::PerfGetReply rsp;

	// Nothing collected yet: still answered.
	REQUIRE(waitUntil([&] { return cpu->calls.load() == 1; }));
	REQUIRE(client.ask(rsp));
	CHECK(rsp.sampleSeq() == 0);
	CHECK(rsp.ageMs() == 0);
	CHECK(rsp.intervalMs() == 30000);
	CHECK(rsp.entries().empty());

	cpu->hold = false;
	REQUIRE(waitSeq(1));
	REQUIRE(client.ask(rsp));
	CHECK(rsp.sampleSeq() == 1);                              // the second round is 1 s away
	CHECK((idsOf(rsp) == std::vector<uint16_t>{2, 3}));

	REQUIRE(waitSeq(2));
	REQUIRE(client.ask(rsp));
	CHECK(rsp.sampleSeq() == 2);
	REQUIRE((idsOf(rsp) == std::vector<uint16_t>{1, 2, 3}));
	CHECK(rsp.entries()[0].value == 1325);
	CHECK(rsp.entries()[1].value == 812000);
	CHECK(rsp.entries()[2].value == 812001);
	const uint32_t age = rsp.ageMs();
	CHECK(age < 10000);

	std::this_thread::sleep_for(std::chrono::milliseconds(60));
	REQUIRE(client.ask(rsp));
	CHECK(rsp.sampleSeq() == 2);                              // the same sample, older
	CHECK(rsp.ageMs() >= age + 50);

	CHECK(waitUntil([] { return liveCommands() == 0; }));
}

TEST(perf_query_omits_failed_counter) {
	PerfServer srv;
	CCPerformance::PerfMgmtConfig cfg;
	cfg.intervalMs = 10;
	auto cpu = addSwitch(cfg, {1}, 500);
	auto ram = addSwitch(cfg, {2, 3}, 900);
	REQUIRE(PerformanceMgmt::Init(std::move(cfg)));
	REQUIRE(CCMessaging::registerPerfResponder());
	REQUIRE(MessageRouter::openUdp("127.0.0.1", testPort(39081)) != 0);
	RawClient client(testPort(39081));
	CCMessage::PerfGetReply rsp;
	auto newRound = [] { return waitSeq(seqNow() + 2); };

	REQUIRE(waitSeq(2));
	REQUIRE(client.ask(rsp));
	CHECK((idsOf(rsp) == std::vector<uint16_t>{1, 2, 3}));

	cpu->fail = true;
	REQUIRE(newRound());
	REQUIRE(client.ask(rsp));
	CHECK((idsOf(rsp) == std::vector<uint16_t>{2, 3}));       // absent, not the old value

	ram->fail = true;
	REQUIRE(newRound());
	REQUIRE(client.ask(rsp));
	CHECK(rsp.sampleSeq() > 0);
	CHECK(rsp.entries().empty());

	cpu->base = 600;
	cpu->fail = false;
	ram->fail = false;
	REQUIRE(newRound());
	REQUIRE(client.ask(rsp));
	REQUIRE((idsOf(rsp) == std::vector<uint16_t>{1, 2, 3}));
	CHECK(rsp.entries()[0].value == 600);

	// The module gone (latest() is null): no reply.
	PerformanceMgmt::Reset();
	timeval tv{0, 300000};
	::setsockopt(client.fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));
	CHECK(!client.ask(rsp));
	CHECK(waitUntil([] { return liveCommands() == 0; }));
}

// The reply does not fit the message limit of the router (the request still does).
TEST(perf_query_reply_too_big) {
	// The limit is a static of the router: put back, also when a REQUIRE returns early.
	struct MsgSizeGuard {
		const int old = MessageRouter::maxMsgSize();
		~MsgSizeGuard() { MessageRouter::setMaxMsgSize(old); }
	} guard;
	PerfServer srv;
	CCPerformance::PerfMgmtConfig cfg;
	cfg.intervalMs = 10;
	addSwitch(cfg, {1}, 500);
	REQUIRE(PerformanceMgmt::Init(std::move(cfg)));
	REQUIRE(CCMessaging::registerPerfResponder());
	REQUIRE(MessageRouter::openUdp("127.0.0.1", testPort(39084)) != 0);
	RawClient client(testPort(39084));
	CCMessage::PerfGetReply rsp;
	REQUIRE(waitSeq(2));
	REQUIRE(client.ask(rsp));
	REQUIRE(rsp.entries().size() == 1);

	// 26: the 14 byte request passes, even an empty reply (27 bytes) does not.
	REQUIRE(MessageRouter::setMaxMsgSize(26) == 26);
	timeval tv{0, 200000};
	::setsockopt(client.fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));
	for (int i = 0; i < 3; ++i) CHECK(!client.ask(rsp));
	CHECK(waitUntil([] { return liveCommands() == 0; }));

	// Exactly the size of the reply with one counter: answered again.
	REQUIRE(MessageRouter::setMaxMsgSize(37) == 37);
	tv = timeval{2, 0};
	::setsockopt(client.fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));
	REQUIRE(client.ask(rsp));
	REQUIRE(rsp.entries().size() == 1);
	CHECK(rsp.entries()[0].value == 500);
}

TEST(perf_query_off_no_reply) {
	std::mutex m;
	std::vector<CCCommand::PerfPollResult> results;
	size_t values = 0;
	{
		PerfServer srv;                                       // the feature is off: no module, no responder
		CCMessaging::registerPerfMessages();
		const uint32_t server = MessageRouter::openUdp("127.0.0.1", testPort(39082));
		const uint32_t client = MessageRouter::openUdp("127.0.0.1", testPort(39083));
		REQUIRE(server != 0 && client != 0);
		CCCommand::PerfPollConfig pc;
		pc.periodMs = 30000;
		pc.replyTimeoutMs = 100;
		REQUIRE(CCCommand::PerfPollCommand::create(MessageRouter::udpPeer(client, "127.0.0.1", testPort(39082)), pc,
			CCCommand::PerfPollCommand::SampleCallback([&](CCCommand::PerfPollResult r, const CCCommand::PerfPollSample& s) {
				std::lock_guard<std::mutex> g(m);
				results.push_back(r);
				values += s.values.size();
			})));
		CHECK(waitUntil([&] {
			std::lock_guard<std::mutex> g(m);
			return !results.empty();
		}));
		CHECK(MessageRouter::stats().droppedNoHandler >= 1);  // the request did arrive
	}
	REQUIRE(results.size() == 1);
	CHECK(results[0] == CCCommand::PerfPollResult::Timeout);
	CHECK(values == 0);
}
