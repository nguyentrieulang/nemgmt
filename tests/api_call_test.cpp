// CallState and Ticket (LLD docs/LLD-api-cmdline.md 4.5, cases 19 and 20), and the firmware
// outcomes as the public codes (4.3).
#include <atomic>
#include <memory>
#include <thread>

#include "api/ApiCall.h"
#include "api/ApiResult.h"
#include "../include/nemgmt_define.h"
#include "testlib.h"

using CCApi::CallState;
using CCApi::Ticket;

namespace {
	struct Calls {
		std::atomic<int> reported{0}, dropped{0}, code{0};
		std::shared_ptr<Ticket> ticket(const std::shared_ptr<CallState>& state) {
			return std::make_shared<Ticket>(state, [this](int r) {
				code = r;
				++dropped;
			});
		}
		int total() const { return reported + dropped; }
	};
}

TEST(callstate_both_orders) {
	{   // the command dies before create() returns: no callback, accept() says so
		Calls c;
		auto state = std::make_shared<CallState>();
		c.ticket(state).reset();
		CHECK(!state->accept());
		CHECK(c.total() == 0);
	}
	{   // reported before accept(), then the ticket goes away
		Calls c;
		auto state = std::make_shared<CallState>();
		auto t = c.ticket(state);
		t->report([&] { ++c.reported; });
		CHECK(state->accept());
		t->report([&] { ++c.reported; });
		t.reset();
		CHECK(c.reported == 1 && c.dropped == 0);
	}
	{   // accepted, then dropped: the one callback comes from the destructor
		Calls c;
		auto state = std::make_shared<CallState>();
		auto t = c.ticket(state);
		CHECK(state->accept());
		t.reset();
		CHECK(c.reported == 0 && c.dropped == 1);
		CHECK(c.code == NEMGMT_ERR_INTERNAL);
	}
	{   // reported after accept()
		Calls c;
		auto state = std::make_shared<CallState>();
		auto t = c.ticket(state);
		CHECK(state->accept());
		bool inside = false;
		t->report([&] { ++c.reported; inside = CCApi::inCallback(); });
		t.reset();
		CHECK(inside && !CCApi::inCallback());
		CHECK(c.reported == 1 && c.dropped == 0);
	}
}

TEST(callstate_race_exactly_once) {
	int lost = 0, reports = 0, drops = 0;
	for (int i = 0; i < 3000; ++i) {
		Calls c;
		auto state = std::make_shared<CallState>();
		auto ticket = c.ticket(state);
		std::atomic<bool> go{false};
		const bool report = i % 2 == 0;
		std::thread command([&go, &c, report, t = std::move(ticket)]() mutable {
			while (!go) std::this_thread::yield();
			if (report) t->report([&] { ++c.reported; });
			t.reset();
		});
		go = true;
		if (i % 3 == 0) std::this_thread::yield();
		const bool accepted = state->accept();
		command.join();
		REQUIRE(c.total() <= 1);
		// accepted: exactly one callback; not accepted: none.
		REQUIRE(c.total() == (accepted ? 1 : 0));
		lost += accepted ? 0 : 1;
		reports += c.reported;
		drops += c.dropped;
	}
	CHECK(reports > 0 && lost + drops > 0);
}

TEST(api_fw_outcome_codes) {
	using O = CCCommand::FwOutcome;
	struct Row { O outcome; int running; int stopping; };
	const Row rows[] = {
		{O::Success,         NEMGMT_OK,                       NEMGMT_OK},
		{O::ImageError,      NEMGMT_ERR_FW_IMAGE,             NEMGMT_ERR_FW_IMAGE},
		{O::VersionRefused,  NEMGMT_ERR_FW_VERSION_REFUSED,   NEMGMT_ERR_FW_VERSION_REFUSED},
		{O::Rejected,        NEMGMT_ERR_FW_REJECTED,          NEMGMT_ERR_FW_REJECTED},
		{O::ServerBusy,      NEMGMT_ERR_FW_SERVER_BUSY,       NEMGMT_ERR_FW_SERVER_BUSY},
		{O::Unverified,      NEMGMT_ERR_FW_UNVERIFIED,        NEMGMT_ERR_FW_UNVERIFIED},
		{O::TransferFailed,  NEMGMT_ERR_FW_TRANSFER,          NEMGMT_ERR_FW_TRANSFER},
		{O::ApplyFailed,     NEMGMT_ERR_FW_APPLY,             NEMGMT_ERR_FW_APPLY},
		{O::VersionMismatch, NEMGMT_ERR_FW_VERSION_MISMATCH,  NEMGMT_ERR_FW_VERSION_MISMATCH},
		{O::NoReply,         NEMGMT_ERR_FW_NO_REPLY,          NEMGMT_ERR_FW_NO_REPLY},
		{O::ResultTimeout,   NEMGMT_ERR_FW_RESULT_TIMEOUT,    NEMGMT_ERR_FW_RESULT_TIMEOUT},
		{O::SendFailed,      NEMGMT_ERR_SEND,                 NEMGMT_ERR_SEND},
		{O::Cancelled,       NEMGMT_ERR_CANCELLED,            NEMGMT_ERR_CANCELLED},
		{O::Internal,        NEMGMT_ERR_INTERNAL,             NEMGMT_ERR_CANCELLED},
	};
	// Every outcome, in the order of the enum: a new one needs a row.
	static_assert(sizeof(rows) / sizeof(rows[0]) == static_cast<size_t>(O::Internal) + 1, "outcome without a row");
	for (size_t i = 0; i < sizeof(rows) / sizeof(rows[0]); ++i) {
		CHECK(static_cast<size_t>(rows[i].outcome) == i);
		CHECK(CCApi::toResult(rows[i].outcome, false) == rows[i].running);
		CHECK(CCApi::toResult(rows[i].outcome, true) == rows[i].stopping);
	}
}
