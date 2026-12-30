#include <memory>
#include <new>
#include <utility>

#include "ApiCall.h"
#include "ApiResult.h"
#include "ApiState.h"
#include "../command/DeviceRequestCommand.h"
#include "../message/Adl4355SetRequest.h"
#include "../message/Dac61416SetRequest.h"
#include "../message/DacSetFreqRequest.h"
#include "../message/DeviceEmptyRequest.h"
#include "../message/IMessage.h"
#include "../message/ManualGpioMaskRequest.h"
#include "../message/ManualTestGpioRequest.h"
#include "../message/ReadFlashIdReply.h"
#include "../message/ReadGpioReply.h"
#include "../message/ReadMax2871Reply.h"
#include "../message/ReadRdacReply.h"
#include "../message/SetGpioCmdRequest.h"
#include "../message/SetGpioRequest.h"

namespace CCApi {
	namespace {
		using CCCommand::DeviceRequestCommand;
		using CCCommand::DeviceResult;
		using CCMessage::DeviceReply;
		using RequestFactory = DeviceRequestCommand::RequestFactory;
		using DropCallback = std::function<void(int result)>;

		static_assert(NEMGMT_GPIO_MAX_ENTRIES == CCMessage::ReadGpioReply::kMaxEntries, "GPIO list size");

		// Everything a device command shares. The gate, the callback and the handle are checked
		// first; build(factory) then checks the parameters and sets the factory, which must only
		// hold copies. drop(code) calls the callback without data. deliver(code, reply, ticket)
		// converts the reply and reports. Throws on out of memory.
		template <class Build, class Deliver>
		int submitDevice(nemgmt_peer_t peer, bool hasCallback, uint64_t timeoutMs, Build build,
				DropCallback drop, Deliver deliver) {
			CallGate gate;                       // first: destroyed last, after every PeerPtr
			if (gate.error() != NEMGMT_OK) return gate.error();
			if (!hasCallback) return NEMGMT_ERR_ARG;
			CCPeer::PeerPtr to = findPeer(peer);
			if (!to) return NEMGMT_ERR_BAD_PEER;
			RequestFactory make;
			if (!build(make)) return NEMGMT_ERR_ARG;
			{
				const auto probe = make();       // the request classes own the range rules
				if (!probe || !probe->isValid()) return NEMGMT_ERR_ARG;
			}
			auto state = std::make_shared<CallState>();
			auto ticket = std::make_shared<Ticket>(state, std::move(drop));
			const bool created = DeviceRequestCommand::create(std::move(to), std::move(make),
				[ticket = std::move(ticket), deliver = std::move(deliver)](DeviceResult r, const DeviceReply* reply) {
					deliver(toResult(r), reply, *ticket);
				},
				timeoutMs);
			if (!created) return NEMGMT_ERR_BUSY;
			// Keep accept() a statement of its own, after create(): the by-value arguments of
			// create() (they hold the Ticket) are destroyed at the end of that full expression.
			return state->accept() ? NEMGMT_OK : NEMGMT_ERR_INTERNAL;
		}

		// A command whose reply is only the status.
		template <class Build>
		int submitStatus(nemgmt_peer_t peer, nemgmt_result_cb cb, void* user, uint64_t timeoutMs, Build build) {
			return submitDevice(peer, cb != nullptr, timeoutMs, std::move(build),
				[cb, user](int r) { cb(r, user); },
				[cb, user](int code, const DeviceReply*, Ticket& ticket) {
					ticket.report([&] { cb(code, user); });
				});
		}

		// A request without a VALUE.
		auto empty(uint16_t msgId) {
			return [msgId](RequestFactory& make) {
				make = [msgId] { return std::make_unique<CCMessage::DeviceEmptyRequest>(msgId); };
				return true;
			};
		}

		// A request whose fields fill() sets; fill is copied into the factory.
		template <class Request, class Fill>
		auto with(Fill fill) {
			return [fill](RequestFactory& make) {
				make = [fill] {
					auto request = std::make_unique<Request>();
					fill(*request);
					return request;
				};
				return true;
			};
		}

		// A query with one reply class: convert(reply, out) fills the public struct.
		template <class Reply, class Out, class Convert>
		int submitRead(nemgmt_peer_t peer, void (*cb)(int, const Out*, void*), void* user, uint16_t msgId,
				Convert convert) {
			return submitDevice(peer, cb != nullptr, CCCommand::kDevTimeoutDefaultMs, empty(msgId),
				[cb, user](int r) { cb(r, nullptr, user); },
				[cb, user, convert](int code, const DeviceReply* reply, Ticket& ticket) {
					Out out{};
					out.struct_size = sizeof(out);
					const Reply* typed = dynamic_cast<const Reply*>(reply);
					if (code == NEMGMT_OK && typed == nullptr) code = NEMGMT_ERR_BAD_REPLY;
					if (code == NEMGMT_OK) convert(*typed, out);
					ticket.report([&] { cb(code, code == NEMGMT_OK ? &out : nullptr, user); });
				});
		}
	}
}

// No exception crosses the C boundary.
#define API_CATCH \
	catch (const std::bad_alloc&) { return NEMGMT_ERR_NO_MEMORY; } \
	catch (...) { return NEMGMT_ERR_INTERNAL; }

using namespace CCApi;

extern "C" int NEMGMT_API_setGpio(nemgmt_peer_t peer, uint8_t index, const nemgmt_gpio_timing_t* t,
		nemgmt_result_cb cb, void* user) try {
	return submitStatus(peer, cb, user, CCCommand::kDevTimeoutDefaultMs, [index, t](RequestFactory& make) {
		if (t == nullptr || t->struct_size != sizeof(*t)) return false;
		CCMessage::GpioTiming timing;
		timing.pOn = t->p_on;
		timing.tOn = t->t_on;
		timing.pOff = t->p_off;
		timing.tOff = t->t_off;
		make = [index, timing] {
			auto request = std::make_unique<CCMessage::SetGpioRequest>();
			request->set(index, timing);
			return request;
		};
		return true;
	});
} API_CATCH

extern "C" int NEMGMT_API_saveGpio(nemgmt_peer_t peer, nemgmt_result_cb cb, void* user) try {
	return submitStatus(peer, cb, user, CCCommand::kDevTimeoutFlashMs, empty(MSG_SAVE_GPIO_ID));
} API_CATCH

extern "C" int NEMGMT_API_readGpio(nemgmt_peer_t peer, nemgmt_gpio_list_cb cb, void* user) try {
	return submitDevice(peer, cb != nullptr, CCCommand::kDevTimeoutReadGpioMs, empty(MSG_READ_GPIO_ID),
		[cb, user](int r) { cb(r, nullptr, user); },
		[cb, user](int code, const DeviceReply* reply, Ticket& ticket) {
			nemgmt_gpio_entry_t entries[NEMGMT_GPIO_MAX_ENTRIES];
			nemgmt_gpio_list_t list{};
			list.struct_size = sizeof(list);
			const auto* typed = dynamic_cast<const CCMessage::ReadGpioReply*>(reply);
			if (code == NEMGMT_OK && (typed == nullptr || typed->entries().size() > NEMGMT_GPIO_MAX_ENTRIES))
				code = NEMGMT_ERR_BAD_REPLY;
			if (code == NEMGMT_OK) {
				for (const CCMessage::GpioEntry& e : typed->entries()) {
					nemgmt_gpio_entry_t& to = entries[list.count++];
					to.index = e.index;
					to.p_on = e.timing.pOn;
					to.t_on = e.timing.tOn;
					to.p_off = e.timing.pOff;
					to.t_off = e.timing.tOff;
				}
				if (list.count != 0) list.entries = entries;
			}
			ticket.report([&] { cb(code, code == NEMGMT_OK ? &list : nullptr, user); });
		});
} API_CATCH

extern "C" int NEMGMT_API_clearGpio(nemgmt_peer_t peer, nemgmt_result_cb cb, void* user) try {
	return submitStatus(peer, cb, user, CCCommand::kDevTimeoutFlashMs, empty(MSG_CLEAR_GPIO_ID));
} API_CATCH

extern "C" int NEMGMT_API_reloadGpio(nemgmt_peer_t peer, nemgmt_result_cb cb, void* user) try {
	return submitStatus(peer, cb, user, CCCommand::kDevTimeoutDefaultMs, empty(MSG_GPIO_RELOAD_ID));
} API_CATCH

extern "C" int NEMGMT_API_manualTestGpio(nemgmt_peer_t peer, uint8_t flag, nemgmt_result_cb cb, void* user) try {
	return submitStatus(peer, cb, user, CCCommand::kDevTimeoutDefaultMs,
		with<CCMessage::ManualTestGpioRequest>([flag](CCMessage::ManualTestGpioRequest& r) { r.setFlag(flag); }));
} API_CATCH

extern "C" int NEMGMT_API_manualGpioMask(nemgmt_peer_t peer, uint32_t mask18, uint32_t mask1c,
		uint32_t mask20, nemgmt_result_cb cb, void* user) try {
	return submitStatus(peer, cb, user, CCCommand::kDevTimeoutDefaultMs,
		with<CCMessage::ManualGpioMaskRequest>([mask18, mask1c, mask20](CCMessage::ManualGpioMaskRequest& r) {
			r.set(mask18, mask1c, mask20);
		}));
} API_CATCH

extern "C" int NEMGMT_API_setGpioCmd(nemgmt_peer_t peer, uint8_t reg_index, uint32_t value,
		nemgmt_result_cb cb, void* user) try {
	return submitStatus(peer, cb, user, CCCommand::kDevTimeoutDefaultMs,
		with<CCMessage::SetGpioCmdRequest>([reg_index, value](CCMessage::SetGpioCmdRequest& r) {
			r.set(reg_index, value);
		}));
} API_CATCH

extern "C" int NEMGMT_API_resetSystem(nemgmt_peer_t peer, nemgmt_result_cb cb, void* user) try {
	return submitStatus(peer, cb, user, CCCommand::kDevTimeoutResetMs, empty(MSG_RESET_SYSTEM_ID));
} API_CATCH

extern "C" int NEMGMT_API_readFlashId(nemgmt_peer_t peer, nemgmt_flash_id_cb cb, void* user) try {
	return submitRead<CCMessage::ReadFlashIdReply, nemgmt_flash_id_t>(peer, cb, user, MSG_READ_FLASH_ID,
		[](const CCMessage::ReadFlashIdReply& r, nemgmt_flash_id_t& out) {
			out.mfg_id = r.mfgId();
			out.mem_type = r.memType();
			out.mem_capacity = r.memCapacity();
		});
} API_CATCH

extern "C" int NEMGMT_API_readRdac(nemgmt_peer_t peer, nemgmt_rdac_cb cb, void* user) try {
	return submitRead<CCMessage::ReadRdacReply, nemgmt_rdac_t>(peer, cb, user, MSG_READ_RDAC_ID,
		[](const CCMessage::ReadRdacReply& r, nemgmt_rdac_t& out) { out.value = r.rdac(); });
} API_CATCH

extern "C" int NEMGMT_API_readMax2871(nemgmt_peer_t peer, nemgmt_max2871_cb cb, void* user) try {
	return submitRead<CCMessage::ReadMax2871Reply, nemgmt_max2871_t>(peer, cb, user, MSG_READ_MAX2871_ID,
		[](const CCMessage::ReadMax2871Reply& r, nemgmt_max2871_t& out) {
			out.reg6 = r.reg6();
			out.read_status = r.readStatus();
			out.die = r.die();
			out.adc = r.adc();
			out.adcv = r.adcv();
			out.vco = r.vco();
		});
} API_CATCH

extern "C" int NEMGMT_API_setDacFreq(nemgmt_peer_t peer, uint32_t freq_mhz, nemgmt_result_cb cb, void* user) try {
	return submitStatus(peer, cb, user, CCCommand::kDevTimeoutDefaultMs,
		with<CCMessage::DacSetFreqRequest>([freq_mhz](CCMessage::DacSetFreqRequest& r) { r.setFreqMHz(freq_mhz); }));
} API_CATCH

extern "C" int NEMGMT_API_setDac61416(nemgmt_peer_t peer, uint8_t device, uint8_t channel, uint8_t range,
		uint16_t code, nemgmt_result_cb cb, void* user) try {
	return submitStatus(peer, cb, user, CCCommand::kDevTimeoutDefaultMs,
		with<CCMessage::Dac61416SetRequest>([device, channel, range, code](CCMessage::Dac61416SetRequest& r) {
			r.set(device, channel, range, code);
		}));
} API_CATCH

extern "C" int NEMGMT_API_setAdl4355(nemgmt_peer_t peer, uint8_t channel, int8_t gain_db,
		uint8_t fast_attack, nemgmt_result_cb cb, void* user) try {
	return submitStatus(peer, cb, user, CCCommand::kDevTimeoutDefaultMs,
		with<CCMessage::Adl4355SetRequest>([channel, gain_db, fast_attack](CCMessage::Adl4355SetRequest& r) {
			r.set(channel, gain_db, fast_attack);
		}));
} API_CATCH
