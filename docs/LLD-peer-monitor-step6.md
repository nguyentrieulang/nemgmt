# LLD — Bước 6: Giám sát peer (heartbeat)

| | |
|---|---|
| Phiên bản | 1.0 (2026-12-11) |
| Nguồn yêu cầu | Chủ dự án: "làm heartbeat để kiểm tra online của remote"; đã chốt làm sau bước 3, ghi trong `DESIGN-worker-event.md` §10 |
| Code nền | nhánh `feature/worker-event-step5` |
| Nhánh thực hiện | `feature/worker-event-step6`, tạo từ `feature/worker-event-step5` |
| Mẫu | `docs/LLD-tid-reply-step3.md` (dùng `sendRequest`/`onReplyTimeout`, `MessageRouter`, `FakeLink` trong `tests/router_test.cpp`) |

---

## 1. Ý tưởng

Heartbeat là một **request có timeout**, nên dựng hoàn toàn trên bước 3:
- Mỗi peer cần theo dõi có một `HeartbeatCommand` sống suốt. Nó gửi `HeartbeatReq` định kỳ bằng `ctx.sendRequest`.
- Reply về → peer online. Quá `missLimit` lần `onReplyTimeout` liên tiếp → peer offline.
- Phía bên kia trả lời ngay trên thread nhận, không cần tạo command.
- Trạng thái đổi (Unknown → Online, Online → Offline, Offline → Online) thì báo cho các command đã đăng ký bằng một bản tin `PeerStatusMsg`.
- Cơ chế "đúng một kết quả" của bước 3 bảo đảm mỗi nhịp là đúng một trong hai: thành công hoặc miss.

---

## 2. Phạm vi

### 2.1 Trong phạm vi
1. `HeartbeatMsg` (request `0x1001`, reply `0x2001`), `PeerStatusMsg`.
2. `PeerMonitor` (`platform/messaging`): bật trả lời heartbeat, `watch`/`unwatch` peer, `subscribe`/`unsubscribe`, truy vấn trạng thái, `lastSeen`.
3. `HeartbeatCommand`.
4. `MessageRouter::onReceive` cập nhật `lastSeen` cho peer đang được theo dõi.
5. App: `server` bật trả lời; app phía client theo dõi `server` và log khi trạng thái đổi (lúc đó là app `m2m`, đã bỏ khỏi dự án này).
6. Cập nhật `DESIGN-worker-event.md` §10 (bước giám sát peer đã xong).

### 2.2 Ngoài phạm vi
- Sự kiện kết nối/mất kết nối từ transport có kết nối thật (TCP) — chưa có transport như vậy.
- Coi mọi gói nhận được là "còn sống" để bỏ qua một nhịp heartbeat. `lastSeen` chỉ để tham khảo; trạng thái chỉ do heartbeat quyết định.

---

## 3. Ràng buộc

| # | Ràng buộc |
|---|---|
| C1 | Như các bước trước: C++17, thread/lock qua `IThread`/`ILock`, layering (`messaging` được include `worker`, `command`, `message`, `transport`; ngược lại thì không). |
| C2 | Bảng của `PeerMonitor` bảo vệ bằng **một** `ILock`. Không giữ lock khi gọi `create`, `sendMessage`, `MessageRouter::send` hay bất kỳ callback nào (copy danh sách ra trước). |
| C3 | Mỗi `Peer` (so cả `channel` và `addr`) có tối đa **một** `HeartbeatCommand`. `watch` lần hai cho cùng peer trả về ref đã có. |
| C4 | Mỗi lần trạng thái **đổi** thì mỗi subscriber nhận **đúng một** `PeerStatusMsg`. Không đổi thì không gửi. |
| C5 | Bộ đếm miss reset về 0 khi có reply. Offline khi bộ đếm đạt `missLimit` (≥ 1). |
| C6 | Một nhịp heartbeat đang chờ thì không gửi nhịp mới: timer khoảng cách chỉ được đặt sau khi nhịp trước có kết quả. |
| C7 | `PeerMonitor::Reset()` (cho test) xoá mọi bảng (handler không bị gỡ, xem BAO-CAO-buoc6 #2); command đang chạy tự dừng khi nhận `StopHeartbeat` hoặc khi `Shutdown`. |

---

## 4. Thiết kế chi tiết

### 4.1 Bản tin (`platform/message/HeartbeatMsg.{h,cpp}`, mới)

```cpp
#define MSG_HEARTBEAT_ID        0x1001
#define MSG_HEARTBEAT_REPLY_ID  0x2001
#define MSG_PEER_STATUS_TYPE    2          // IMessage::msgType of PeerStatusMsg

namespace CCMessage {
	class HeartbeatMsg : public IIPBaseMessage {   // header only
		public:
			explicit HeartbeatMsg(uint16_t id = MSG_HEARTBEAT_ID);   // sets id and len = kMsgHeaderSize
	};
}
```
(Kiểm tra `MSG_*` trong repo: `0x1001`/`0x2001` chưa được dùng. Nếu đã dùng thì chọn id khác và ghi lại.)

`PeerStatusMsg` nằm ở `platform/messaging/PeerMonitor.h` vì nó mang `Peer`:
```cpp
namespace CCMessaging {
	enum class PeerState { Unknown, Online, Offline };
	class PeerStatusMsg : public CCMessage::IMessage {   // msgType = MSG_PEER_STATUS_TYPE
		public:
			PeerStatusMsg(CCCommand::Peer p, PeerState s);
			CCCommand::Peer peer;
			PeerState       state;
	};
}
```

### 4.2 `PeerMonitor` (`platform/messaging/PeerMonitor.{h,cpp}`, mới)

```cpp
namespace CCMessaging {
	struct HeartbeatOptions {
		uint64_t intervalMs = 5000;   // gap between the end of one beat and the next
		uint64_t timeoutMs  = 2000;   // reply wait per beat
		uint32_t missLimit  = 3;      // consecutive misses before Offline; 0 is treated as 1
	};
	struct PeerInfo {
		PeerState state = PeerState::Unknown;
		uint32_t  misses = 0;
		int64_t   lastSeenUnixMs = 0;   // any packet received from the peer; 0 = never
		int64_t   lastChangeUnixMs = 0;
		CCCommand::CommandRef monitor;  // its HeartbeatCommand
	};
	class PeerMonitor {
		public:
			// Registers the heartbeat reply factory and the request handler that answers
			// heartbeats directly on the receive thread (no command). Idempotent.
			// Call after MessageRouter::Init().
			static void Init();
			static void Reset();   // tests: forget peers and subscribers (commands stop on their own, §4.3)

			static CCCommand::CommandRef watch(const CCCommand::Peer& peer, HeartbeatOptions opt = {});
			static void unwatch(const CCCommand::Peer& peer);   // the command stops; state forgotten
			static bool subscribe(CCCommand::CommandRef subscriber);    // false if invalid / already
			static void unsubscribe(CCCommand::CommandRef subscriber);
			static std::optional<PeerInfo> info(const CCCommand::Peer& peer);

			// Called by MessageRouter::onReceive for every accepted packet. Cheap when the peer
			// is not watched (one map lookup under the lock).
			static void noteReceived(const CCCommand::Peer& from);

			// Called by HeartbeatCommand (worker thread) after each beat. Updates the table and,
			// on a state change, sends one PeerStatusMsg to every subscriber (outside the lock).
			static void report(const CCCommand::Peer& peer, CCCommand::CmdId monitor, bool success, uint32_t missLimit);
	};
}
```
- Bảng: `std::map<Peer, PeerInfo, PeerLess>` với `PeerLess` so `(channel, addr)`; `std::vector<CommandRef> subscribers`.
- `watch`: dưới lock, đã có thì trả `monitor`. Chưa có: nhả lock, `create<HeartbeatCommand>(nullptr, peer, opt)`; lấy lock lại, nếu trong lúc đó đã có entry (race hai `watch`) thì gửi `StopHeartbeat` cho command vừa tạo và trả entry cũ; nếu không thì chèn.
- `report`: bỏ qua nếu peer không còn trong bảng hoặc `monitor.id` khác (command cũ sau `unwatch`). Thành công: `misses = 0`, trạng thái mới Online. Thất bại: `++misses`; nếu `misses >= missLimit` thì Offline, nếu không giữ nguyên. Đổi trạng thái → `lastChangeUnixMs = now`, copy danh sách subscriber ra, nhả lock, `sendMessage(sub, make_unique<PeerStatusMsg>(peer, state), peer)` cho từng subscriber.
- Responder (trong `Init`): `registerMessage(MSG_HEARTBEAT_ID, …HeartbeatMsg)`, `registerMessage(MSG_HEARTBEAT_REPLY_ID, …HeartbeatMsg(MSG_HEARTBEAT_REPLY_ID))`, `registerHandler(MSG_HEARTBEAT_ID, h)` với `h(msg, from)`: dựng `HeartbeatMsg rsp(MSG_HEARTBEAT_REPLY_ID)`, `rsp.setTID(req.getTID())`, `MessageRouter::send(from, rsp)`.

### 4.3 `HeartbeatCommand` (`platform/messaging/HeartbeatCommand.{h,cpp}`, mới)

```cpp
// The message unwatch() sends to stop a heartbeat command.
class StopHeartbeat : public CCMessage::IMessage {};

class HeartbeatCommand : public CCCommand::ICommand {
	public:
		HeartbeatCommand(CCCommand::Peer peer, HeartbeatOptions opt);
		int onStart       (Context& ctx, const IMessage*) override;              // beat now
		int onMessage     (Context& ctx, const IMessage& m, const Peer& from) override;
		int onTimeout     (Context& ctx, uint64_t timerId) override;             // interval elapsed: beat
		int onReplyTimeout(Context& ctx, uint64_t tid) override;                 // miss
};
```
```text
beat(ctx):    tid = ctx.sendRequest(make_unique<HeartbeatMsg>(), peer, opt.timeoutMs)
              if tid == 0: report(miss); arm(ctx)            // send failed counts as a miss
              else: mPending = tid
arm(ctx):     mTimer = ctx.startTimer(opt.intervalMs)
onMessage:    StopHeartbeat → CMD_STOP
              IIPBaseMessage with id MSG_HEARTBEAT_REPLY_ID and TID == mPending → mPending = 0; report(success); arm
              anything else → CMD_CONTINUE
onReplyTimeout(tid): if tid == mPending: mPending = 0; report(miss); arm
onTimeout:    beat
every callback returns CMD_CONTINUE except StopHeartbeat
```
- `report(...)` gọi `PeerMonitor::report(peer, ctx.self().id, success, opt.missLimit)`.

### 4.4 `MessageRouter::onReceive`

Sau khi gói qua mọi kiểm tra kênh/độ dài/loại và decode thành công, trước khi định tuyến: `PeerMonitor::noteReceived(from)`.

### 4.5 App
- `server/server.cpp`: sau `MessageRouter::Init()` gọi `PeerMonitor::Init()`.
- App phía client (lúc đó là `m2m/client.cpp`, đã bỏ khỏi dự án này): `PeerMonitor::Init()`; một command nhỏ `PeerStatusLogger` (trong app hoặc `platform/command`) đăng ký `subscribe` trong `onStart` và log mỗi `PeerStatusMsg`; `watch(serverPeer, {5000, 2000, 3})`.

---

## 5. Đặc tả test (`tests/peer_monitor_test.cpp`, mới)

Dùng `RouterSession` và `FakeLink` (A ↔ B trong cùng process) như `tests/router_test.cpp`; chuyển `FakeLink` sang `tests/test_helpers.h` nếu cần dùng chung. `FakeLink` thêm cờ `dropAToB`/`dropBToA` (atomic) để mô phỏng mất gói. Thêm `PeerMonitorSession` (RAII: `PeerMonitor::Reset()` khi vào và ra). Một command `StatusProbe` subscribe trong `onStart` và ghi lại mọi `PeerStatusMsg` (có mutex).

Options dùng trong test: `{interval 20, timeout 30, missLimit 2}`; mọi chờ ≤ 2 s.

| Test | Kiểm tra |
|---|---|
| `responder_answers_heartbeat` | B có `PeerMonitor::Init()`; A gửi request `0x1001` qua `sendRequest` → `onMessage` với reply `0x2001` cùng TID |
| `watched_peer_goes_online` | `watch(peerB)` → subscriber nhận đúng 1 `PeerStatusMsg{peerB, Online}`; `info(peerB)->state == Online`, `misses == 0` |
| `peer_goes_offline_after_miss_limit` | Online rồi `dropBToA = true` → nhận `Offline` đúng 1 lần sau ≥ 2 miss; `info->misses >= 2` |
| `peer_comes_back_online` | sau Offline, `dropBToA = false` → nhận `Online` lần nữa; tổng chuỗi trạng thái `{Online, Offline, Online}` |
| `no_duplicate_notifications_while_stable` | online ổn định 300 ms → subscriber chỉ nhận 1 thông báo |
| `watch_twice_returns_same_ref` | hai lần `watch(peerB)` → cùng `CommandRef` |
| `unwatch_stops_heartbeats` | `unwatch` → command bị huỷ (đếm qua số request B nhận được không tăng sau 100 ms); `info(peerB)` rỗng |
| `last_seen_updated_on_any_packet` | peer đang được watch; B gửi một notify bất kỳ tới A → `lastSeenUnixMs` tăng |
| `unwatched_peer_not_tracked` | `noteReceived` cho peer không watch → `info` rỗng |
| `two_subscribers_each_notified_once` | 2 `StatusProbe` → mỗi cái nhận đúng 1 `Online` |
| `unsubscribe_stops_notifications` | `unsubscribe` rồi gây Offline → không nhận |
| `send_failure_counts_as_miss` | watch `Peer{999, 1}` (kênh không tồn tại) → `Offline` sau `missLimit` nhịp, không treo |
| `shutdown_with_watched_peers_is_clean` | 3 peer đang watch → `Shutdown()` trả về, `TidTable::size()` về giá trị cũ |

Mọi test bước 1–5 phải vẫn qua.

---

## 6. Bàn giao

Như bước 4–5: `test`, `asan`, `tsan` (5/5), `apps-check`, các grep layering. Commit trên `feature/worker-event-step6`:
1. `Messaging: PeerMonitor and HeartbeatCommand`
2. `Apps and docs: heartbeat (design step 6)`

## 7. Checklist review

| # | Mục |
|---|---|
| R1 [B] | Đủ test §5; test/asan/tsan 5/5 |
| R2 [B] | C2: không gọi ra ngoài khi giữ lock của `PeerMonitor` |
| R3 [B] | C4, C5, C6 |
| R4 [B] | C3 và race hai `watch` |
| R5 | `report` của command cũ sau `unwatch` bị bỏ qua |
