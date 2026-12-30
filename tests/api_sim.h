// Shared by the tests of the public API (include/nemgmt_api.h): the server is played in the same
// process, on a second channel of the router opened after NEMGMT_API_init().
#ifndef API_SIM_H_NEMGMT
#define API_SIM_H_NEMGMT

#include <arpa/inet.h>
#include <netinet/in.h>
#include <string.h>
#include <sys/socket.h>
#include <unistd.h>

#include <atomic>
#include <chrono>
#include <fstream>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include "../include/nemgmt_api.h"
#include "message/DeviceMsgFactory.h"
#include "message/DeviceReplies.h"
#include "message/FwVersion.h"
#include "message/GetDeviceInfoReply.h"
#include "message/HeartbeatMsg.h"
#include "message/PerfGetReply.h"
#include "messaging/MessageRouter.h"
#include "testlib.h"

namespace apitest {
	constexpr int kClientPort = 39031, kServerPort = 39032, kOtherPort = 39033, kBusyPort = 39034,
		kAltPort = 39035;

	// The 15 request MsgIDs of the device commands.
	constexpr uint16_t kDeviceRequestIds[] = {0x1101, 0x1102, 0x1103, 0x1104, 0x1105, 0x1106, 0x1107,
		0x1109, 0x110A, 0x110B, 0x110C, 0x110D, 0x110E, 0x110F, 0x1111};
	constexpr size_t kDeviceCommands = 15;

	// deinit on every way out of a test case.
	struct ApiSession {
		int rc;
		explicit ApiSession(const nemgmt_config_t& cfg) : rc(NEMGMT_API_init(&cfg)) {}
		~ApiSession() { NEMGMT_API_deinit(); }
	};

	inline nemgmt_config_t config(const char* ini = nullptr) {
		nemgmt_config_t cfg;
		memset(&cfg, 0, sizeof(cfg));
		cfg.struct_size = sizeof(cfg);
		cfg.ini_path = ini;
		cfg.local_ip = "127.0.0.1";
		cfg.local_port = testPort(kClientPort);
		cfg.server_ip = "127.0.0.1";
		cfg.server_port = testPort(kServerPort);
		return cfg;
	}

	inline std::string writeFile(const char* name, const std::string& text) {
		const std::string path = testScratchDir() + name;
		std::ofstream(path, std::ios::binary | std::ios::trunc) << text;
		return path;
	}

	// The server: answers the heartbeat, the device commands, PERF_GET and getdeviceinfo.
	class Sim {
		public:
			enum Mode { kAnswer, kSilent, kWrongType };
			struct State {
				std::atomic<int> mode{kAnswer};
				std::atomic<int> status{0};
				std::mutex m;
				std::map<uint16_t, int> seen;
				std::map<uint16_t, std::vector<uint8_t>> last;   // the last request as bytes
				int count(uint16_t id) {
					std::lock_guard<std::mutex> g(m);
					return seen[id];
				}
				std::vector<uint8_t> bytes(uint16_t id) {
					std::lock_guard<std::mutex> g(m);
					return last[id];
				}
			};

			std::shared_ptr<State> state = std::make_shared<State>();
			uint32_t channel = 0;

			// deviceInfo false: getdeviceinfo stays with the platform (a firmware update verifies with it).
			explicit Sim(int nominalPort = kServerPort, bool deviceInfo = true) {
				using CCMessaging::MessageRouter;
				channel = MessageRouter::openUdp("127.0.0.1", testPort(nominalPort));
				std::shared_ptr<State> st = state;
				// The default handler would answer with the id of this process (D5).
				MessageRouter::registerHandler(MSG_HEARTBEAT_ID,
					[](std::unique_ptr<CCMessage::IMessage> msg, CCPeer::PeerPtr from) {
						auto* in = dynamic_cast<CCMessage::IIPBaseMessage*>(msg.get());
						if (in == nullptr) return;
						CCMessage::HeartbeatMsg out(MSG_HEARTBEAT_REPLY_ID, 4242);
						out.setTID(in->getTID());
						MessageRouter::send(*from, out);
					});
				for (uint16_t id : kDeviceRequestIds)
					on(id, [st, id](uint64_t tid, const CCPeer::IPeer& from) { answerDevice(*st, id, tid, from); });
				on(MSG_PERF_GET_ID, [st](uint64_t tid, const CCPeer::IPeer& from) {
					if (st->mode != kAnswer) return;
					CCMessage::PerfGetReply out;
					out.setSample(7, 10, 1000);
					out.add(1, 2500);
					out.add(2, 1111);
					out.add(3, 2222);
					out.setTID(tid);
					MessageRouter::send(from, out);
				});
				if (deviceInfo) on(MSG_GET_DEVICE_INFO_ID, [st](uint64_t tid, const CCPeer::IPeer& from) {
					if (st->mode != kAnswer) return;
					CCMessage::GetDeviceInfoReply out;
					out.setFwVersion(CCMessage::fwVersion(1, 2, 3));
					out.setTID(tid);
					MessageRouter::send(from, out);
				});
			}

		private:
			template <class F>
			void on(uint16_t id, F answer) {
				std::shared_ptr<State> st = state;
				CCMessaging::MessageRouter::registerHandler(id,
					[st, id, answer](std::unique_ptr<CCMessage::IMessage> msg, CCPeer::PeerPtr from) {
						auto* in = dynamic_cast<CCMessage::IIPBaseMessage*>(msg.get());
						if (in == nullptr) return;
						uint8_t buf[2048];
						const int n = in->encode(buf, sizeof(buf));
						{
							std::lock_guard<std::mutex> g(st->m);
							++st->seen[id];
							st->last[id].assign(buf, buf + (n > 0 ? n : 0));
						}
						answer(in->getTID(), *from);
					});
			}

			static void answerDevice(State& st, uint16_t id, uint64_t tid, const CCPeer::IPeer& from) {
				if (st.mode == kSilent) return;
				uint16_t replyId = static_cast<uint16_t>(0x2000 | (id & 0x0FFF));
				if (st.mode == kWrongType) replyId = replyId == 0x2101 ? 0x2102 : 0x2101;
				std::unique_ptr<CCMessage::IMessage> made = CCMessage::makeDeviceMessage(replyId);
				auto* out = dynamic_cast<CCMessage::DeviceReply*>(made.get());
				if (out == nullptr) return;
				out->setStatus(static_cast<uint8_t>(st.status.load()));
				if (auto* gpio = dynamic_cast<CCMessage::ReadGpioReply*>(out)) {
					CCMessage::GpioTiming t;
					t.pOn = 1; t.tOn = 2; t.pOff = 0; t.tOff = 4;
					gpio->addEntry(5, t);
					t.pOn = 0; t.tOn = 12; t.pOff = 1; t.tOff = 14;
					gpio->addEntry(6, t);
				}
				if (auto* flash = dynamic_cast<CCMessage::ReadFlashIdReply*>(out)) flash->set(0x20, 0xBA, 0x19);
				if (auto* rdac = dynamic_cast<CCMessage::ReadRdacReply*>(out)) rdac->set(513);
				if (auto* max = dynamic_cast<CCMessage::ReadMax2871Reply*>(out)) max->set(0x12345678, 1, 2, 3, 4, 5);
				out->setTID(tid);
				CCMessaging::MessageRouter::send(from, *out);
			}
	};

	// What the callbacks of the application got. Declare it before the ApiSession.
	struct Results {
		std::mutex m;
		std::vector<int> codes;
		std::vector<std::thread::id> threads;
		int withData = 0;
		nemgmt_gpio_list_t gpio{};
		std::vector<nemgmt_gpio_entry_t> entries;
		nemgmt_flash_id_t flash{};
		nemgmt_rdac_t rdac{};
		nemgmt_max2871_t max{};
		nemgmt_device_info_t info{};
		nemgmt_perf_t perf{};
		nemgmt_fw_report_t fw{};
		int fwReports = 0;

		void add(int code, bool data) {
			std::lock_guard<std::mutex> g(m);
			codes.push_back(code);
			threads.push_back(std::this_thread::get_id());
			if (data) ++withData;
		}
		size_t count() {
			std::lock_guard<std::mutex> g(m);
			return codes.size();
		}
		int at(size_t i) {
			std::lock_guard<std::mutex> g(m);
			return i < codes.size() ? codes[i] : -1;
		}
		size_t countOf(int code) {
			std::lock_guard<std::mutex> g(m);
			size_t n = 0;
			for (int c : codes) n += c == code ? 1 : 0;
			return n;
		}
		bool wait(size_t n, int ms = 8000) { return waitUntil([&] { return count() >= n; }, ms); }
	};

	inline void onStatus(int r, void* u) { static_cast<Results*>(u)->add(r, false); }
	template <class T, T Results::*Member>
	void onData(int r, const T* data, void* u) {
		Results* out = static_cast<Results*>(u);
		if (data != nullptr) {
			std::lock_guard<std::mutex> g(out->m);
			out->*Member = *data;
		}
		out->add(r, data != nullptr);
	}
	inline void onGpio(int r, const nemgmt_gpio_list_t* list, void* u) {
		Results* out = static_cast<Results*>(u);
		if (list != nullptr) {
			std::lock_guard<std::mutex> g(out->m);
			out->gpio = *list;
			out->entries.assign(list->entries, list->entries + list->count);
		}
		out->add(r, list != nullptr);
	}
	inline void onFw(int r, const nemgmt_fw_report_t* report, void* u) {
		Results* out = static_cast<Results*>(u);
		if (report != nullptr) {
			std::lock_guard<std::mutex> g(out->m);
			out->fw = *report;
			++out->fwReports;
		}
		out->add(r, false);
	}

	inline nemgmt_gpio_timing_t timing() {
		nemgmt_gpio_timing_t t;
		memset(&t, 0, sizeof(t));
		t.struct_size = sizeof(t);
		t.p_on = 1; t.t_on = 2; t.p_off = 0; t.t_off = 4;
		return t;
	}

	// The 15 device commands, then getDeviceInfo and getPerformance: 17 return values.
	inline std::vector<int> callAll(nemgmt_peer_t p, Results& r) {
		const nemgmt_gpio_timing_t t = timing();
		void* u = &r;
		return {
			NEMGMT_API_setGpio(p, 3, &t, onStatus, u),
			NEMGMT_API_saveGpio(p, onStatus, u),
			NEMGMT_API_readGpio(p, onGpio, u),
			NEMGMT_API_clearGpio(p, onStatus, u),
			NEMGMT_API_reloadGpio(p, onStatus, u),
			NEMGMT_API_manualTestGpio(p, 1, onStatus, u),
			NEMGMT_API_manualGpioMask(p, 1, 2, 3, onStatus, u),
			NEMGMT_API_resetSystem(p, onStatus, u),
			NEMGMT_API_setGpioCmd(p, 1, 2, onStatus, u),
			NEMGMT_API_readFlashId(p, onData<nemgmt_flash_id_t, &Results::flash>, u),
			NEMGMT_API_readRdac(p, onData<nemgmt_rdac_t, &Results::rdac>, u),
			NEMGMT_API_readMax2871(p, onData<nemgmt_max2871_t, &Results::max>, u),
			NEMGMT_API_setDacFreq(p, 100, onStatus, u),
			NEMGMT_API_setDac61416(p, 0, 0, 0, 100, onStatus, u),
			NEMGMT_API_setAdl4355(p, 0, 0, 0, onStatus, u),
			NEMGMT_API_getDeviceInfo(p, onData<nemgmt_device_info_t, &Results::info>, u),
			NEMGMT_API_getPerformance(p, onData<nemgmt_perf_t, &Results::perf>, u),
		};
	}
	constexpr size_t kAllCommands = kDeviceCommands + 2;

	inline int readRdac(nemgmt_peer_t p, Results& r) {
		return NEMGMT_API_readRdac(p, onData<nemgmt_rdac_t, &Results::rdac>, &r);
	}
}
#endif
