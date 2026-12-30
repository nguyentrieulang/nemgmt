// DeviceRequestCommand and PerfGetCommand (LLD docs/LLD-api-cmdline.md 4.4, cases 1-7). The server
// is played by the test through a fake channel of the router, so that every answer (and every send
// failure) is chosen here. Case 61: the print limit of the server side device responders.
#include <atomic>
#include <chrono>
#include <cstdint>
#include <memory>
#include <mutex>
#include <stdexcept>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#include "command/DeviceRequestCommand.h"
#include "command/DeviceResponderBase.h"
#include "command/PerfGetCommand.h"
#include "message/DeviceReplies.h"
#include "message/DeviceRequests.h"
#include "message/PerfGetReply.h"
#include "messaging/DeviceMessages.h"
#include "messaging/MessageRouter.h"
#include "messaging/PerfMessages.h"
#include "stdout_capture.h"
#include "test_helpers.h"

using CCCommand::DevPrintWindow;
using CCCommand::DeviceRequestCommand;
using CCCommand::DeviceResult;
using CCCommand::PerfGetCommand;
using CCCommand::PerfPollResult;
using CCCommand::PerfPollSample;
using CCMessaging::MessageRouter;
using CCWorker::WorkerManagement;

namespace {
	enum ChannelMode { kDeliver, kRefuse, kThrow };

	struct WireChannel : CCMessaging::IChannel {
		struct Sent {
			uint16_t id;
			uint64_t tid;
		};
		std::mutex m;
		std::vector<Sent> sent;          // every attempt, also the failed ones
		int mode = kDeliver;

		CCPeer::PeerType peerType() const override { return CCPeer::PeerType::Udp; }
		int sendBytes(const uint8_t* buf, int len, uint64_t) override {
			std::lock_guard<std::mutex> g(m);
			uint64_t tid = 0;
			for (int i = 4; i < 12 && len >= 14; ++i) tid = (tid << 8) | buf[i];
			const uint16_t id = len >= 14 ? static_cast<uint16_t>((buf[0] << 8) | buf[1]) : 0;
			sent.push_back(Sent{id, tid});
			if (mode == kThrow) throw std::runtime_error("send failed");
			return mode == kRefuse ? -1 : len;
		}
		void set(int to) {
			std::lock_guard<std::mutex> g(m);
			mode = to;
		}
		size_t count() {
			std::lock_guard<std::mutex> g(m);
			return sent.size();
		}
		Sent at(size_t i) {
			std::lock_guard<std::mutex> g(m);
			return sent.at(i);
		}
	};

	struct CmdRig {
		std::shared_ptr<WireChannel> channel = std::make_shared<WireChannel>();
		uint32_t channelId = 0;
		CmdRig() {
			WorkerManagement::Init(1);
			MessageRouter::Reset();
			MessageRouter::Init();
			CCMessaging::registerDeviceMessages();
			CCMessaging::registerPerfMessages();
			MessageRouter::registerMessage(0x2302, [] { return std::make_unique<TestIpMsg>(); });
			channelId = MessageRouter::addChannel(channel);
		}
		~CmdRig() { stop(); }
		void stop() {
			if (!channelId) return;
			channelId = 0;
			MessageRouter::Stop();
			WorkerManagement::Shutdown();
			MessageRouter::Close();
			MessageRouter::Reset();
		}
		CCPeer::PeerPtr peer() { return testPeer(channelId, 1); }
		bool waitSent(size_t n) { return waitUntil([&] { return channel->count() >= n; }, 3000); }
		// Delivers msg as if it came from the server, with the TID of request number i.
		void answer(size_t i, CCMessage::IIPBaseMessage& msg) {
			msg.setTID(channel->at(i).tid);
			uint8_t buf[2048];
			const int n = msg.encode(buf, sizeof(buf));
			CCMessage::stampWireLengthAndSeq(buf, n);
			MessageRouter::onReceive(channelId, buf, n, 1);
		}
	};

	// What a DeviceRequestCommand reported. `alive` is also held by the callback: use_count 1 means
	// the command (and with it the callback) has been destroyed.
	struct DevLog {
		struct Entry {
			DeviceResult result;
			bool hasReply;
			uint16_t replyId;
			uint32_t value;              // rdac / flash manufacturer id / number of GPIO entries
		};
		std::mutex m;
		std::vector<Entry> list;
		std::shared_ptr<int> alive = std::make_shared<int>(0);

		size_t count() {
			std::lock_guard<std::mutex> g(m);
			return list.size();
		}
		Entry at(size_t i) {
			std::lock_guard<std::mutex> g(m);
			return list.at(i);
		}
		bool wait(size_t n) { return waitUntil([&] { return count() >= n; }, 3000); }
		bool released() { return waitUntil([&] { return alive.use_count() == 1; }, 3000); }
		DeviceRequestCommand::ResultCallback callback(bool throwAfter = false) {
			return [this, keep = alive, throwAfter](DeviceResult r, const CCMessage::DeviceReply* reply) {
				Entry e{r, reply != nullptr, reply ? reply->getMsgID() : static_cast<uint16_t>(0), 0};
				if (auto* rdac = dynamic_cast<const CCMessage::ReadRdacReply*>(reply)) e.value = rdac->rdac();
				if (auto* id = dynamic_cast<const CCMessage::ReadFlashIdReply*>(reply)) e.value = id->mfgId();
				if (auto* gpio = dynamic_cast<const CCMessage::ReadGpioReply*>(reply))
					e.value = static_cast<uint32_t>(gpio->entries().size());
				{
					std::lock_guard<std::mutex> g(m);
					list.push_back(e);
				}
				if (throwAfter) throw std::runtime_error("callback failed");
			};
		}
	};

	struct PerfLog {
		std::mutex m;
		std::vector<std::pair<PerfPollResult, PerfPollSample>> list;
		std::shared_ptr<int> alive = std::make_shared<int>(0);

		size_t count() {
			std::lock_guard<std::mutex> g(m);
			return list.size();
		}
		std::pair<PerfPollResult, PerfPollSample> at(size_t i) {
			std::lock_guard<std::mutex> g(m);
			return list.at(i);
		}
		bool wait(size_t n) { return waitUntil([&] { return count() >= n; }, 3000); }
		bool released() { return waitUntil([&] { return alive.use_count() == 1; }, 3000); }
		PerfGetCommand::ResultCallback callback(bool throwAfter = false) {
			return [this, keep = alive, throwAfter](PerfPollResult r, const PerfPollSample& s) {
				{
					std::lock_guard<std::mutex> g(m);
					list.emplace_back(r, s);
				}
				if (throwAfter) throw std::runtime_error("callback failed");
			};
		}
	};

	DeviceRequestCommand::RequestFactory emptyRequest(uint16_t id) {
		return [id] { return std::make_unique<CCMessage::DeviceEmptyRequest>(id); };
	}

	std::unique_ptr<CCMessage::DeviceReply> statusReply(uint16_t id, uint8_t status = 0) {
		auto rsp = std::make_unique<CCMessage::DeviceStatusReply>(id);
		rsp->setStatus(status);
		return rsp;
	}

	size_t occurrences(const std::string& text, const std::string& part) {
		size_t n = 0;
		for (size_t at = text.find(part); at != std::string::npos; at = text.find(part, at + part.size())) ++n;
		return n;
	}
}

TEST(devreq_sends_each_msgid) {
	DevLog log;
	CmdRig rig;
	struct Case {
		uint16_t requestId;
		DeviceRequestCommand::RequestFactory make;
		std::function<std::unique_ptr<CCMessage::DeviceReply>()> reply;
		uint32_t value;
	};
	auto status = [](uint16_t id) { return [id] { return statusReply(id); }; };
	const std::vector<Case> cases = {
		{0x1101, [] { auto r = std::make_unique<CCMessage::SetGpioRequest>(); r->set(5, CCMessage::GpioTiming()); return r; },
		 status(0x2101), 0},
		{0x1102, emptyRequest(0x1102), status(0x2102), 0},
		{0x1103, emptyRequest(0x1103), [] {
			 auto r = std::make_unique<CCMessage::ReadGpioReply>();
			 r->addEntry(3, CCMessage::GpioTiming());
			 r->addEntry(4, CCMessage::GpioTiming());
			 return r;
		 }, 2},
		{0x1104, emptyRequest(0x1104), status(0x2104), 0},
		{0x1105, emptyRequest(0x1105), status(0x2105), 0},
		{0x1106, [] { auto r = std::make_unique<CCMessage::ManualTestGpioRequest>(); r->setFlag(1); return r; },
		 status(0x2106), 0},
		{0x1107, [] { return std::make_unique<CCMessage::ManualGpioMaskRequest>(); }, status(0x2107), 0},
		{0x1109, emptyRequest(0x1109), status(0x2109), 0},
		{0x110A, [] { return std::make_unique<CCMessage::SetGpioCmdRequest>(); }, status(0x210A), 0},
		{0x110B, emptyRequest(0x110B), [] {
			 auto r = std::make_unique<CCMessage::ReadFlashIdReply>();
			 r->set(0x0001, 0x0060, 0x0017);
			 return r;
		 }, 0x0001},
		{0x110C, emptyRequest(0x110C), [] {
			 auto r = std::make_unique<CCMessage::ReadRdacReply>();
			 r->set(0x1234);
			 return r;
		 }, 0x1234},
		{0x110D, emptyRequest(0x110D), [] { return std::make_unique<CCMessage::ReadMax2871Reply>(); }, 0},
		{0x110E, [] { return std::make_unique<CCMessage::DacSetFreqRequest>(); }, status(0x210E), 0},
		{0x110F, [] { return std::make_unique<CCMessage::Dac61416SetRequest>(); }, status(0x210F), 0},
		{0x1111, [] { return std::make_unique<CCMessage::Adl4355SetRequest>(); }, status(0x2111), 0},
	};
	REQUIRE(cases.size() == 15);
	for (size_t i = 0; i < cases.size(); ++i) {
		REQUIRE(DeviceRequestCommand::create(rig.peer(), cases[i].make, log.callback(), 3000));
		REQUIRE(rig.waitSent(i + 1));
		CHECK(rig.channel->at(i).id == cases[i].requestId);
		auto rsp = cases[i].reply();
		rig.answer(i, *rsp);
		REQUIRE(log.wait(i + 1));
		const DevLog::Entry e = log.at(i);
		CHECK(e.result == DeviceResult::Ok);
		CHECK(e.hasReply);
		CHECK(e.replyId == cases[i].requestId + 0x1000);
		CHECK(e.value == cases[i].value);
	}
	CHECK(log.released());                 // every command stopped after its reply
	CHECK(log.count() == cases.size());
	CHECK(rig.channel->count() == cases.size());
}

TEST(devreq_status_and_timeout) {
	DevLog log;
	CmdRig rig;
	const uint8_t statuses[] = {1, 2};
	for (size_t i = 0; i < 2; ++i) {
		REQUIRE(DeviceRequestCommand::create(rig.peer(), emptyRequest(0x1102), log.callback(), 3000));
		REQUIRE(rig.waitSent(i + 1));
		auto rsp = statusReply(0x2102, statuses[i]);
		rig.answer(i, *rsp);
		REQUIRE(log.wait(i + 1));
		CHECK(!log.at(i).hasReply);
	}
	CHECK(log.at(0).result == DeviceResult::DeviceFail);
	CHECK(log.at(1).result == DeviceResult::DeviceBadFormat);

	// Nobody answers.
	REQUIRE(DeviceRequestCommand::create(rig.peer(), emptyRequest(0x1102), log.callback(), 100));
	REQUIRE(log.wait(3));
	CHECK(log.at(2).result == DeviceResult::Timeout);
	CHECK(!log.at(2).hasReply);
	CHECK(log.released());
	CHECK(log.count() == 3);

	// The reply comes late. The next command, on the same worker, shows that it has been handled.
	auto late = statusReply(0x2102);
	rig.answer(2, *late);
	REQUIRE(DeviceRequestCommand::create(rig.peer(), emptyRequest(0x1102), log.callback(), 3000));
	REQUIRE(rig.waitSent(4));
	auto next = statusReply(0x2102);
	rig.answer(3, *next);
	REQUIRE(log.wait(4));
	CHECK(log.at(3).result == DeviceResult::Ok);
	CHECK(log.released());
	CHECK(log.count() == 4);
}

TEST(devreq_wrong_reply_is_bad_reply) {
	DevLog log;
	CmdRig rig;
	// The right class with the MsgID of another command.
	REQUIRE(DeviceRequestCommand::create(rig.peer(), emptyRequest(0x1102), log.callback(), 3000));
	REQUIRE(rig.waitSent(1));
	auto other = statusReply(0x2104);
	rig.answer(0, *other);
	REQUIRE(log.wait(1));
	CHECK(log.at(0).result == DeviceResult::BadReply);
	CHECK(!log.at(0).hasReply);

	// Not a device reply at all.
	REQUIRE(DeviceRequestCommand::create(rig.peer(), emptyRequest(0x1102), log.callback(), 3000));
	REQUIRE(rig.waitSent(2));
	TestIpMsg notDevice(0x2302);
	rig.answer(1, notDevice);
	REQUIRE(log.wait(2));
	CHECK(log.at(1).result == DeviceResult::BadReply);
	CHECK(!log.at(1).hasReply);
	CHECK(log.released());
	CHECK(log.count() == 2);
}

TEST(devreq_cancelled_on_shutdown) {
	DevLog log;
	CmdRig rig;
	REQUIRE(DeviceRequestCommand::create(rig.peer(), emptyRequest(0x1109), log.callback(), 30000));
	REQUIRE(rig.waitSent(1));
	CHECK(log.count() == 0);
	rig.stop();
	// Shutdown() joins the workers: the callback has run by now.
	REQUIRE(log.count() == 1);
	CHECK(log.at(0).result == DeviceResult::Cancelled);
	CHECK(!log.at(0).hasReply);
	CHECK(log.alive.use_count() == 1);
}

TEST(devreq_factory_throw_and_invalid) {
	DevLog log;
	CmdRig rig;
	REQUIRE(DeviceRequestCommand::create(rig.peer(),
		[]() -> std::unique_ptr<CCMessage::DeviceRequest> { throw std::runtime_error("factory failed"); },
		log.callback(), 3000));
	REQUIRE(log.wait(1));
	CHECK(log.at(0).result == DeviceResult::SendFailed);

	REQUIRE(DeviceRequestCommand::create(rig.peer(), [] {
		auto r = std::make_unique<CCMessage::SetGpioRequest>();
		r->set(100, CCMessage::GpioTiming());
		return r;
	}, log.callback(), 3000));
	REQUIRE(log.wait(2));
	CHECK(log.at(1).result == DeviceResult::InvalidArgument);

	REQUIRE(DeviceRequestCommand::create(rig.peer(),
		[] { return std::unique_ptr<CCMessage::DeviceRequest>(); }, log.callback(), 3000));
	REQUIRE(log.wait(3));
	CHECK(log.at(2).result == DeviceResult::InvalidArgument);
	CHECK(rig.channel->count() == 0);      // nothing was sent so far

	// The channel refuses, then throws. The callback also throws: the worker must survive it.
	rig.channel->set(kRefuse);
	REQUIRE(DeviceRequestCommand::create(rig.peer(), emptyRequest(0x1102), log.callback(true), 3000));
	REQUIRE(log.wait(4));
	CHECK(log.at(3).result == DeviceResult::SendFailed);
	rig.channel->set(kThrow);
	REQUIRE(DeviceRequestCommand::create(rig.peer(), emptyRequest(0x1102), log.callback(), 3000));
	REQUIRE(log.wait(5));
	CHECK(log.at(4).result == DeviceResult::SendFailed);
	CHECK(log.released());
	CHECK(log.count() == 5);
}

TEST(perfget_once) {
	PerfLog log;
	CmdRig rig;
	REQUIRE(PerfGetCommand::create(rig.peer(), log.callback(), 3000));
	REQUIRE(rig.waitSent(1));
	CHECK(rig.channel->at(0).id == MSG_PERF_GET_ID);
	CCMessage::PerfGetReply rsp;
	rsp.setSample(7, 20, 1000);
	rsp.add(1, 20000);                     // CPU above 100 %
	rsp.add(2, 900);                       // RAM used above the total
	rsp.add(3, 800);
	rsp.add(40, 5);                        // unknown counter: kept
	rig.answer(0, rsp);
	REQUIRE(log.wait(1));
	rig.answer(0, rsp);                    // the same reply again
	CHECK(log.released());                 // the command stopped
	const auto got = log.at(0);
	CHECK(got.first == PerfPollResult::Ok);
	CHECK(got.second.seq == 7);
	CHECK(got.second.ageMs == 20);
	CHECK(got.second.intervalMs == 1000);
	REQUIRE(got.second.values.size() == 1);
	CHECK(got.second.values[0].id == 40);
	CHECK(got.second.values[0].value == 5);
	CHECK(rig.channel->count() == 1);

	// The next command, on the same worker, shows that the duplicate has been handled.
	REQUIRE(PerfGetCommand::create(rig.peer(), log.callback(), 3000));
	REQUIRE(rig.waitSent(2));
	CCMessage::PerfGetReply next;
	next.setSample(8, 20, 1000);
	rig.answer(1, next);
	REQUIRE(log.wait(2));
	CHECK(log.at(1).second.seq == 8);
	CHECK(log.released());
	CHECK(log.count() == 2);
}

TEST(perfget_cancelled_and_timeout) {
	PerfLog log;
	CmdRig rig;
	auto empty = [&log](size_t i) {
		const PerfPollSample s = log.at(i).second;
		return s.seq == 0 && s.ageMs == 0 && s.intervalMs == 0 && s.values.empty();
	};
	REQUIRE(PerfGetCommand::create(rig.peer(), log.callback(), 100));
	REQUIRE(log.wait(1));
	CHECK(log.at(0).first == PerfPollResult::Timeout);
	CHECK(empty(0));

	rig.channel->set(kRefuse);
	REQUIRE(PerfGetCommand::create(rig.peer(), log.callback(true), 3000));
	REQUIRE(log.wait(2));
	CHECK(log.at(1).first == PerfPollResult::SendFailed);
	rig.channel->set(kThrow);
	REQUIRE(PerfGetCommand::create(rig.peer(), log.callback(), 3000));
	REQUIRE(log.wait(3));
	CHECK(log.at(2).first == PerfPollResult::SendFailed);
	rig.channel->set(kDeliver);

	REQUIRE(PerfGetCommand::create(rig.peer(), log.callback(), 3000));
	REQUIRE(rig.waitSent(4));
	TestIpMsg wrong(0x2302);
	rig.answer(3, wrong);
	REQUIRE(log.wait(4));
	CHECK(log.at(3).first == PerfPollResult::BadReply);
	CHECK(empty(3));
	CHECK(log.released());

	REQUIRE(PerfGetCommand::create(rig.peer(), log.callback(), 30000));
	REQUIRE(rig.waitSent(5));
	CHECK(log.count() == 4);
	rig.stop();
	REQUIRE(log.count() == 5);
	CHECK(log.at(4).first == PerfPollResult::Cancelled);
	CHECK(empty(4));
	CHECK(log.alive.use_count() == 1);
}

TEST(devresp_print_limit) {
	// The window alone, with the times chosen here.
	DevPrintWindow window;
	const auto t0 = std::chrono::steady_clock::time_point(std::chrono::seconds(100));
	const auto ms = [t0](int n) { return t0 + std::chrono::milliseconds(n); };
	uint64_t skipped = 99;
	size_t printed = 0;
	for (int i = 0; i < 30; ++i) {
		if (window.allow(ms(i == 29 ? 999 : i), skipped)) ++printed;
		CHECK(skipped == 0);
	}
	CHECK(printed == DevPrintWindow::kMaxPerWindow);
	CHECK(window.allow(ms(1000), skipped));
	CHECK(skipped == 10);
	CHECK(window.allow(ms(1001), skipped));
	CHECK(skipped == 0);                   // reported once only
	// Skipped requests are kept across an idle time until a request is printed.
	for (int i = 0; i < 25; ++i) window.allow(ms(1002), skipped);
	CHECK(window.allow(ms(60000), skipped));
	CHECK(skipped == 7);                   // 2 + 25 requests, 20 of them printed

	// Through a responder: every request is answered, only the printing is limited. The window of
	// the responders is shared by the process: start in a new one.
	std::this_thread::sleep_for(std::chrono::milliseconds(1100));
	CmdRig rig;
	CCMessaging::registerDeviceResponders();
	auto request = [&rig](uint64_t tid) {
		CCMessage::SetGpioRequest req;
		req.set(5, CCMessage::GpioTiming());
		req.setTID(tid);
		uint8_t buf[2048];
		const int n = req.encode(buf, sizeof(buf));
		CCMessage::stampWireLengthAndSeq(buf, n);
		MessageRouter::onReceive(rig.channelId, buf, n, 1);
	};
	StdoutCapture capture;
	const auto begin = std::chrono::steady_clock::now();
	for (uint64_t tid = 1; tid <= 30; ++tid) request(tid);
	const bool burstAnswered = rig.waitSent(30);
	// One worker: the 30th reply is sent after the other 29 requests were handled.
	const bool oneWindow = std::chrono::steady_clock::now() - begin < std::chrono::milliseconds(900);
	std::this_thread::sleep_for(std::chrono::milliseconds(1100));
	request(31);
	const bool lastAnswered = rig.waitSent(31);
	rig.stop();                            // joins the worker: nothing is printed after this
	const std::string out = capture.stop();

	REQUIRE(burstAnswered);
	REQUIRE(lastAnswered);
	CHECK(rig.channel->count() == 31);
	for (size_t i = 0; i < 31; ++i) CHECK(rig.channel->at(i).id == 0x2101);
	const size_t clusters = occurrences(out, "[server] reply ");
	CHECK(occurrences(out, ": fields ") == clusters);      // a request prints all its lines or none
	CHECK(occurrences(out, ": hw ") == clusters);
	if (oneWindow) {
		CHECK(clusters == DevPrintWindow::kMaxPerWindow + 1);
		CHECK(occurrences(out, "[server] dev: 10 request(s) not printed\n") == 1);
		CHECK(occurrences(out, "not printed") == 1);
	} else {
		CHECK(clusters >= DevPrintWindow::kMaxPerWindow + 1);
	}
}
