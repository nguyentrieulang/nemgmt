# LLD — Bước 3: Bảng TID và chuyển reply

| | |
|---|---|
| Phiên bản | 1.0 (2026-12-11) |
| Thiết kế tổng thể (HLD) | `docs/DESIGN-worker-event.md`: §4.5 Context, §4.6 bảng TID, §4.7 thread nhận, §5.2 request/reply, §5.3 reply và timeout tranh nhau, §5.4 cleanup, §10 bước 3 |
| Lỗi liên quan | `docs/ARCHITECTURE.md` §7, lỗi 7 và lỗi 8 |
| Code nền | nhánh `main`, commit `7e15dc2` (bước 2 đã xong) |
| Nhánh thực hiện | `feature/worker-event-step3`, tạo từ `main` |
| Kế hoạch theo task | `docs/superpowers/plans/2026-12-11-worker-event-step3.md` |
| Người review | Claude, đối chiếu code với tài liệu này (xem §12) |

Tài liệu này đủ để code mà không cần đọc lại lịch sử thảo luận. Với những gì thuộc bước 3, tài liệu này thắng HLD. Các chỗ cố ý khác HLD được liệt kê ở §2.3.

---

## 1. Bối cảnh: code hiện tại cần biết

### 1.1 Worker và timer (bước 1 và 2, đã có)

- `CCWorker::WorkerManagement` (`platform/worker/worker.h`) quản lý N `Worker`.
  - Mỗi worker có một thread, một hàng đợi `Event` (bảo vệ bằng `mLock` + `mCond`), và các command của nó trong `mCmds: CmdId → unique_ptr<ICommand>`.
  - Command chỉ được chạm tới trên thread worker sở hữu nó.
- **Vòng lặp worker:** lấy cả batch event ra, `dispatch` từng cái, rồi `dispatchTimers()`. Event chạy trước, timer chạy sau.
- **Command dừng** thì đi qua `Worker::stopCommand(id)`: `mTimers.cancelAll(id)`, `mCmds.erase(id)`, `subLoad()`.
- **Callback** được bọc trong `Worker::guarded(id, fn)`: exception thì log rồi coi như `CMD_STOP`.
- **`TimerHeap`** (`platform/worker/TimerHeap.h`):
  - `add(cmd, now, ms)`, `cancel(cmd, id)` (chỉ huỷ được timer của chính `cmd`), `cancelAll(cmd)`, `nextDeadline`, `collectExpired(now, out)`, `take(id)`.
  - Timer đã `collectExpired` vẫn còn active cho tới khi `take`, nên một `cancel` xen giữa vẫn thắng.
- **`Context`** (`platform/worker/Context.h`) hiện có `self()`, `startTimer(ms)`, `cancelTimer(id)`. Bên trong, nó giữ `Worker& mWorker` và `CmdId mId`.
- **`Event`** (`platform/worker/Event.h`): `EventType { Start, Message }`, các field `cmd`, `msg` (`unique_ptr<IMessage>`), `peer`, `factory`.
- **`CommandTypes.h`:**
  - `CmdId` (`uint64_t`, 0 = không hợp lệ);
  - `CommandRef{uint16_t worker; CmdId id;}`;
  - `Peer{uint32_t channel; uint64_t addr;}`: handle mờ, chỉ tầng gửi/nhận mới hiểu nghĩa.
- **`WorkerManagement`:** `Init(n)`, `Shutdown()`, `create<T>(unique_ptr<IMessage> initial, args...)`, `post(ref, Event)`, `sendMessage(ref, msg, from)`.
- `worker.cpp` có `thread_local const Worker* tCurrentWorker`, cho biết code đang chạy trên thread worker nào.

### 1.2 Message: header và lỗi 7, 8

`platform/message/IMessage.h`:
- Header trên dây (8 byte, big-endian) là `MsgHdr_t { uint16_t mMsgID; uint16_t mLen; uint32_t mTID; }` (packed).
- `IIPBaseMessage` lưu `mMsgHdr` ở **network order**:
  - setter dùng `htons`/`htonl`, getter dùng `ntohs`/`ntohl`;
  - `encode` chép nguyên `mMsgHdr` ra buffer.
- Bốn nibble cao của MsgID cho biết loại: `0x1xxx` request, `0x2xxx` reply, `0x3xxx` notify.
- **Lỗi 8:** `IIPBaseMessage::decode` sau khi `memcpy` lại `ntohs`/`ntohl` thêm một lần. `mMsgHdr` thành host order, rồi getter đổi byte order lần nữa, nên MsgID, Len và TID đọc ra đều sai.
- **Lỗi 7:**
  - `CHECK_MASK(X,Y) ((X&Y)==X)`, nên `IS_MSG_REQ(0x3001)` cũng đúng: notify bị coi là request.
  - `IS_MSG_REPLY` dùng macro `MSG_BASE_REPLY_ID`, vốn không tồn tại.
  - `MSG_SAMPLE_ID = 0x0002` không mang bit loại nào.
- `encode` yêu cầu `sizeof(MsgHdr_t) < len`: một buffer vừa đúng 8 byte bị từ chối. Đây là lỗi lệch-một.
- `SampleMsg` (`platform/message/sample_msg.*`) chỉ có header, không có payload.

### 1.3 Transport (UDP)

- `IConnection` (`platform/transport/IConnection.h`):
  - `Bind()`;
  - `SendData(uint8_t* buf, int len, int port, uint32_t ip)`: `ip` ở **network order**, `port` ở host order.
- `ConnectionFactory::createConnection(UDP_TYPE, char* ip, int16_t port, Receivecb_fp cb)`.
  - Callback có dạng `void cb(uint8_t* buf, int len, uint32_t ip, int16_t port)`: `ip` ở network order, `port` ở host order. `port` là `int16_t`, nên phải ép về `uint16_t` trước khi dùng.
  - Callback chạy trên thread nhận của UDP và **không mang con trỏ dữ liệu người dùng**.
- `UDPConnection::Bind()` gọi `abort()` khi lỗi. Kết nối không có đường dừng: thread nhận chạy tới khi process kết thúc.
- `ConnectionManagement` (`platform/transport/ConnectionManagement.*`) là phần còn sót lại:
  - `sendMsg(conn, port, ip, msg)`;
  - `receiveData(...)` với bảng handler rỗng (stub).
  - Nó include tầng message, trái với nguyên tắc "transport chỉ biết bytes". **Bước 3 sẽ xoá file này.**
- `server/server.cpp` và app gửi request (`m2m/client.cpp`, đã bỏ khỏi dự án này) tạo một kết nối UDP và chuyển dữ liệu nhận được vào `ConnectionManagement::receiveData`.

### 1.4 Bộ test

- `tests/testlib.h`: `TEST`, `CHECK`, `REQUIRE`, `waitUntil(pred, ms)`.
- `tests/test_helpers.h`: `TestMsg`, `Probe`, `ProbeCmd`, `WorkerSession`.
- Lệnh build và chạy: `make -C tests test|asan|tsan|apps-check`, trên Linux hoặc WSL.
- Makefile tự lấy `tests/*_test.cpp` và mọi `.cpp` trong các thư mục ở `PLATFORM_DIRS`.

---

## 2. Phạm vi

### 2.1 Trong phạm vi

1. **Sửa lỗi 7 và 8**, thêm `CCMessage::MsgKind` cùng `msgKindOf(id)`. **Đổi TID thành 8 byte** (4 byte đếm tăng + 4 byte ngẫu nhiên), nên header trên dây tăng từ 8 lên **12 byte** (§5.1). Thêm `CCWorker::secureRandom32()`.
2. **`TimerHeap` có thêm loại timer:** `TimerKind { User, ReplyTimeout }`, kèm một tham số.
3. **`TidTable`:** bảng định tuyến toàn cục `tid → CommandRef`.
4. **Phía worker:**
   - `ISender` (interface gửi);
   - `Context::sendRequest` và `Context::sendReply`;
   - `ICommand::onReplyTimeout`;
   - `EventType::Reply`;
   - `mPendingTx`;
   - dọn TID khi command dừng.
5. **Tầng mới `platform/messaging/` (`CCMessaging::MessageRouter`):**
   - bảng kênh;
   - phân loại bản tin nhận được (reply, request, notify);
   - bảng factory theo MsgID;
   - cài đặt `ISender`;
   - helper UDP.
6. **Xoá `ConnectionManagement`.** Sửa `transport_test`, `nemgmt.h` và hai Makefile.
7. **Sample:** `SampleRequestCommand` và `SampleResponderCommand`. `server` trả lời, app phía client gửi request (lúc đó là `m2m`, đã bỏ khỏi dự án này).
8. **Cập nhật tài liệu** `DESIGN-worker-event.md`.

### 2.2 Ngoài phạm vi, không làm

- Giới hạn hàng đợi và drop (bước 5), blocking pool (bước 4), `onShutdown` (bước 5).
- Gửi notify từ command (`sendNotify`). Bước sau sẽ thêm nếu cần.
- **Heartbeat và giám sát peer online/offline.** Đây là một bước riêng sau bước 3, dùng chính `sendRequest`/`onReplyTimeout` của bước này (xem §5.11).
- Kiểm tra peer khi nhận reply. Đã chốt **không** làm: chống giả mạo dựa vào 32 bit ngẫu nhiên trong TID (§5.4).
- Payload thật của `SampleMsg`; trường `mLen` vẫn do người dùng tự đặt.
- Bỏ `<arpa/inet.h>` khỏi `IMessage.h`.
- Sửa `UDPConnection`, `ProxyConnection`, `IConnection`, `Connection.cpp`.
- MQTT và oneM2M: `cmdline/`, `client/`, `platform/mqtt*`, `restapi`, `restclient`, `mqttm2mmessage`. Bỏ qua, không cần compile được. (Phần MQTT/oneM2M/REST và app `cmdline` đã bỏ khỏi dự án này.)

### 2.3 Chỗ cố ý khác HLD

| HLD | LLD | Lý do |
|---|---|---|
| `sendReply(rsp, to)`, "giữ nguyên TID của request" | `sendReply(rsp, to, requestTid)` | Ghi TID một cách tường minh, không để command quên gán. |
| Thread nhận nằm "trong transport" | Thread nhận thuộc transport, nhưng phần phân loại và định tuyến nằm ở tầng mới `platform/messaging` | Giữ transport chỉ biết bytes; worker và command không phụ thuộc transport. |
| `TidTable` không nói rõ thuộc tầng nào | `TidTable` thuộc `platform/worker` | Worker dùng nó trực tiếp (`allocAndInsert`, `erase`); messaging chỉ `find`. Tránh phụ thuộc vòng. |
| TID 32 bit, đếm tăng | TID **64 bit** = 32 bit đếm tăng (quay về 0) + 32 bit ngẫu nhiên; header trên dây 12 byte | TID đếm tăng rất dễ đoán. Phần ngẫu nhiên khiến việc giả reply gần như không thể, mà không cần kiểm tra peer. |
| `TimerKind` trong `TimerEntry` | `TimerKind` + `arg` trong `TimerHeap` | `cancelTimer` của command không được huỷ được reply-timeout. |

---

## 3. Ràng buộc bắt buộc

| # | Ràng buộc |
|---|---|
| C1 | C++17, g++, `-pthread`. Không thêm thư viện ngoài. |
| C2 | Code mới trong `platform/` chỉ dùng thread, mutex và condition qua `IThread`/`ILock`/`ICondition`. Không dùng `std::thread`, `std::mutex`, `std::condition_variable` ngoài `platform/thread` và `platform/lock`. Được dùng `std::atomic`, `std::chrono` và `std::optional`. `platform/messaging` được dùng `<arpa/inet.h>` (`inet_pton`) cho phần UDP. |
| C3 | **Layering** (kiểm tra bằng grep ở §11.2): `platform/transport` không include gì từ `message`, `command`, `worker` hay `messaging`. `platform/command` và `platform/worker` không include gì từ `transport` hay `messaging`. Chỉ `platform/messaging` được include cả `worker`, `command`, `message` và `transport`. |
| C4 | Mỗi request cho ra **đúng một** kết quả: hoặc `onMessage` với reply, hoặc `onReplyTimeout`; không bao giờ cả hai, không bao giờ hai lần. Command đã dừng thì không nhận kết quả nào. |
| C5 | Chỉ worker sở hữu request mới được xoá TID khỏi `TidTable`: khi nhận reply, khi reply-timeout, hoặc khi command dừng hay `Shutdown`. Thread nhận chỉ được `find`. |
| C6 | Trong cùng một vòng, nếu reply đã nằm trong batch và reply-timeout cũng đã tới hạn, thì **reply thắng**. Điều này đúng sẵn nhờ thứ tự event trước, timer sau. |
| C7 | Reply chỉ được giao khi `tid` còn trong `mPendingTx` **và** thuộc đúng command của event. Nếu không thì bỏ; bản tin được giải phóng. **Không** kiểm tra peer. |
| C8 | `TID` là `uint64_t` = `(seq << 32) \| rnd`. `seq` là bộ đếm `uint32_t` toàn cục, tăng dần và tự quay từ `0xFFFFFFFF` về `0`. `rnd` là 32 bit từ `secureRandom32()`. `TID != 0`, không trùng giá trị đang dùng. Tối đa `kMaxPendingTx = 1 << 20` TID cùng lúc; vượt thì `sendRequest` trả 0. |
| C9 | `Context::cancelTimer` của command **không** huỷ được reply-timeout. |
| C10 | Không chỗ nào giữ lock trong lúc gọi ra ngoài: `ISender::send`, `IChannel::sendBytes`, handler, `create`, `post`, `onReceive`. Đường loopback đồng bộ trong test gọi lồng `send → onReceive → create/post`, nên giữ lock sẽ deadlock. |
| C11 | `sendRequest`, `sendReply`, `startTimer` và `cancelTimer` chỉ hợp lệ trên thread worker. Gọi ở nơi khác thì log ERROR và trả về giá trị thất bại. |
| C12 | File có sẵn giữ nguyên kiểu xuống dòng trong repo (xem bảng ở §8). File mới dùng LF. |
| C13 | Quy ước code theo file xung quanh: tab; namespace `CCMessage`, `CCWorker`, `CCCommand`, `CCMessaging`; header guard `NAME_H_NEMGMT`; log bằng `LogPrint(level, ...)`. Comment viết bằng tiếng Anh. |

---

## 4. Tổng quan sau thay đổi

```text
                 ┌──────────────── platform/messaging (MỚI) ────────────────┐
 UDP thread ───► │ MessageRouter::onReceive(channel, bytes, addr)            │
 (transport)     │   kiểm tra độ dài → đọc header → MsgKind                   │
                 │   Reply   : TidTable::find(tid) → WorkerManagement::deliverReply
                 │   Req/Notify: handler[msgId](msg, from) → create<T>(msg, from)
                 │ RouterSender : CCWorker::ISender  ── send(to, msg) ──► IChannel::sendBytes
                 └───────────────────────────────────────────────────────────┘
                        ▲ include                                  │ include
 platform/worker:  ISender, TidTable, Worker(mPendingTx), Context::sendRequest/sendReply
 platform/command: ICommand::onReplyTimeout
 platform/message: MsgKind, sửa lỗi 7, 8
 platform/transport: chỉ bytes (đã xoá ConnectionManagement)
```

**Luồng một request:**
1. Worker gọi `TidTable::allocAndInsert`.
2. `ISender::send`. Nếu thất bại thì xoá TID ngay.
3. Đặt timer `ReplyTimeout`, ghi `mPendingTx[tid]`.
4. Reply về thread nhận → `find(tid)` → `deliverReply` → `post(Event{Reply})` tới đúng worker.
5. Worker kiểm tra `mPendingTx` (tid và command); khớp thì gỡ timer, `TidTable::erase`, rồi gọi `onMessage`.

---

## 5. Thiết kế chi tiết

### 5.1 Message: sửa lỗi 7, 8 và thêm `MsgKind`

**File:** `platform/message/IMessage.h`, `platform/message/IMessage.cpp` (LF).

```cpp
// IMessage.h -- replaces the macro block
#define MSG_BASE_MSK         0x0FFF
#define MSG_KIND_MSK         0xF000
#define MSG_BASE_REQ_MSK     0x1000
#define MSG_BASE_REPLY_MSK   0x2000
#define MSG_BASE_NOTIFY_MSK  0x3000

#define MSG_REPLY_ID(X)  (MSG_BASE_REPLY_MSK | ((X) & MSG_BASE_MSK))
#define IS_MSG_REQ(X)    ((((X) & MSG_KIND_MSK)) == MSG_BASE_REQ_MSK)
#define IS_MSG_REPLY(X)  ((((X) & MSG_KIND_MSK)) == MSG_BASE_REPLY_MSK)
#define IS_MSG_NOTIF(X)  ((((X) & MSG_KIND_MSK)) == MSG_BASE_NOTIFY_MSK)

#define MSG_SAMPLE_ID        (MSG_BASE_REQ_MSK | 0x0002)      // 0x1002
#define MSG_SAMPLE_REPLY_ID  MSG_REPLY_ID(MSG_SAMPLE_ID)      // 0x2002

namespace CCMessage {
	enum class MsgKind { Unknown, Request, Reply, Notify };
	inline MsgKind msgKindOf(uint16_t msgId) {
		switch (msgId & MSG_KIND_MSK) {
			case MSG_BASE_REQ_MSK:    return MsgKind::Request;
			case MSG_BASE_REPLY_MSK:  return MsgKind::Reply;
			case MSG_BASE_NOTIFY_MSK: return MsgKind::Notify;
			default:                  return MsgKind::Unknown;
		}
	}
	static constexpr int kMsgHeaderSize = sizeof(MsgHdr_t);   // 12
}
```

**Header mới, TID 8 byte** (thay `MsgHdr_t` cũ, vẫn packed):

```cpp
typedef struct __attribute__((packed)) {
	uint16_t mMsgID;
	uint16_t mLen;
	uint32_t mTidSeq;   // TID bytes 0..3: incrementing counter (wraps to 0)
	uint32_t mTidRnd;   // TID bytes 4..7: random
} MsgHdr_t;             // 12 bytes on the wire, all fields big-endian
static_assert(sizeof(MsgHdr_t) == 12, "wire header is 12 bytes");
```

```cpp
// IIPBaseMessage: TID is one uint64_t in code = (seq << 32) | rnd; big-endian 8 bytes on the wire.
uint64_t getTID() const { return ((uint64_t)ntohl(mMsgHdr.mTidSeq) << 32) | ntohl(mMsgHdr.mTidRnd); }
void     setTID(uint64_t tid) { mMsgHdr.mTidSeq = htonl((uint32_t)(tid >> 32));
                                mMsgHdr.mTidRnd = htonl((uint32_t)tid); }
```

- Hai nửa 32 bit tránh phụ thuộc `htobe64`, vốn không có trên mọi nền tảng.
- `mLen` vẫn là tổng độ dài bản tin, gồm cả header; `SampleMsg` không có payload nên `mLen == 12`.
- **Không tương thích ngược** với header 8 byte cũ. Đã chốt với chủ dự án: `server` và app phía client đổi cùng lúc, không có thiết bị ngoài nào dùng giao thức cũ.
- Bỏ `CHECK_MASK` và `MSG_BASE_ID` nếu không còn ai dùng. Kiểm tra bằng `grep` ngoài vùng MQTT. Nếu vùng MQTT còn dùng thì vẫn bỏ: vùng đó không cần compile được (§2.2).
- **`IIPBaseMessage::decode`** (lỗi 8): nếu `len >= kMsgHeaderSize` thì `memcpy(&mMsgHdr, buf, kMsgHeaderSize)` và trả `kMsgHeaderSize`; nếu không thì trả `-1`. **Không** `ntoh*`, vì `mMsgHdr` luôn ở network order.
- **`IIPBaseMessage::encode`:** điều kiện đổi thành `kMsgHeaderSize <= len` (sửa lỗi lệch-một).
- Sửa comment của `decode` thành "returns bytes consumed (> 0) or < 0 on failure", thay cho câu "0: success" hiện tại.
- `SampleMsg` giữ nguyên, ngoại trừ việc `MSG_SAMPLE_ID` giờ là `0x1002`.

### 5.2 `secureRandom32` (mới)

**File:** `platform/worker/SecureRandom.h`, `platform/worker/SecureRandom.cpp` (LF), namespace `CCWorker`. (Đặt ở `platform/worker` vì `platform/utils` chỉ có header, không được build thành thư viện.)

```cpp
namespace CCWorker {
	// 32 unpredictable bits (OS entropy via std::random_device). Thread-safe.
	uint32_t secureRandom32();
}
```

- Một `std::random_device` dùng chung, bảo vệ bằng một `ILock` (`random_device` không bảo đảm an toàn khi nhiều thread gọi cùng lúc).
- **Không** dùng `std::mt19937` hay `rand()`: quan sát đủ đầu ra là đoán được các giá trị sau, mất tác dụng chống giả reply.
- Trên Linux/g++, `std::random_device` đọc từ `/dev/urandom` hoặc lệnh `rdrand`, không chặn.

### 5.3 `TimerHeap`: loại timer

**File:** `platform/worker/TimerHeap.{h,cpp}` (LF).

```cpp
enum class TimerKind : uint8_t { User, ReplyTimeout };

struct Fired { CCCommand::CmdId cmd; uint64_t timerId; TimerKind kind; uint64_t arg; };

uint64_t add(CCCommand::CmdId cmd, Clock::time_point now, uint64_t ms,
             TimerKind kind = TimerKind::User, uint64_t arg = 0);
// Unchanged name, narrower rule: true only for an active USER timer owned by cmd.
bool     cancel(CCCommand::CmdId cmd, uint64_t timerId);
```

- `Entry` và `mActive` lưu thêm `kind` và `arg`. `mActive: timerId → Owner{CmdId cmd; TimerKind kind; uint64_t arg;}`.
- `cancelAll` và `take` gỡ được timer thuộc **mọi** loại.
- `collectExpired` trả về `Fired` kèm `kind` và `arg`.
- `compactIfNeeded` giữ nguyên `kind` và `arg` khi dựng lại heap.
- Mọi test của bước 2 vẫn phải qua nguyên văn, vì tham số mặc định là `User`.

### 5.4 `TidTable` (mới)

**File:** `platform/worker/TidTable.h`, `platform/worker/TidTable.cpp` (LF).

```cpp
namespace CCWorker {
	// Process-wide routing table tid -> owning command. Thread-safe (one ILock).
	// It only ROUTES replies; the owning worker's mPendingTx decides the outcome.
	class TidTable {
		public:
			static constexpr size_t kMaxPendingTx = 1u << 20;

			// Allocates tid = (seq << 32) | rnd, unused and != 0, and maps it to owner.
			// Returns 0 if kMaxPendingTx entries exist.
			static uint64_t allocAndInsert(CCCommand::CommandRef owner);
			static std::optional<CCCommand::CommandRef> find(uint64_t tid);   // lookup only
			static void   erase(uint64_t tid);                                 // no-op if absent
			static size_t size();

			// Tests only. setSeqForTest: next sequence value. setRandomForTest: replace the
			// random source (nullptr restores secureRandom32).
			static void   setSeqForTest(uint32_t nextSeq);
			static void   setRandomForTest(uint32_t (*rnd)());
	};
}
```

- **Lưu trữ:** trong `TidTable.cpp`, dùng các biến tĩnh trong một namespace ẩn danh. Truy cập qua một hàm trả về static cục bộ, để khởi tạo an toàn khi nhiều thread cùng gọi:
  - `std::unordered_map<uint64_t, CommandRef> map`;
  - `uint32_t nextSeq = 0`;
  - `uint32_t (*rnd)() = &secureRandom32`;
  - `std::unique_ptr<CCLock::ILock> lock` (`STD_MUTEX_LOCK`).
- **`allocAndInsert`:** dưới lock:
  1. Nếu `map.size() >= kMaxPendingTx` thì trả `0`.
  2. `seq = nextSeq++` (bộ đếm `uint32_t`, tự quay từ `0xFFFFFFFF` về `0`; seq được lấy **một lần** cho mỗi lần cấp).
  3. Lặp: `tid = ((uint64_t)seq << 32) | rnd()`; nếu `tid == 0` hoặc `map.count(tid)` thì lấy `rnd()` mới.
  4. Chèn và trả `tid`.

  Vòng lặp ở bước 3 thực tế chạy một lần; trùng chỉ xảy ra với xác suất ≈ (số TID đang dùng có cùng seq) / 2^32. Với test thay nguồn ngẫu nhiên bằng hàm trả hằng số, bước 3 phải vẫn dừng: nếu sau **16** lần thử vẫn trùng thì chuyển sang `seq = nextSeq++` mới rồi thử tiếp. Tổng số lần thử bị chặn bởi `kMaxPendingTx + 16`, vì mỗi seq mới chỉ có thể trùng với các TID đang dùng.
- **Gọi `rnd()` khi đang giữ lock** là chấp nhận được: `secureRandom32` không gọi lại `TidTable`, và không gây deadlock vì lock của nó là lá (không giữ lock nào khác khi đã có nó).
- **Ý nghĩa:** phần seq giữ TID không lặp lại trong thời gian ngắn và dễ đọc trong log; phần rnd khiến bên thứ ba không đoán được TID của request đang chờ (xác suất đoán trúng mỗi lần thử ≈ 1/2^32).
- `find`, `erase` và `size` đều chạy dưới lock.
- Bảng sống suốt đời process. `WorkerManagement::Shutdown()` không xoá bảng; mỗi worker tự xoá TID của mình (§5.6.5).

### 5.5 `ISender` và các API mới của `WorkerManagement`

**File:** `platform/worker/ISender.h` (mới, LF), `platform/worker/worker.{h,cpp}` (LF).

```cpp
namespace CCWorker {
	// Sends one message to a peer. Implemented above the worker layer (platform/messaging).
	// Called on worker threads; must not block for long and must not call back into the
	// caller's worker synchronously except through post()/create().
	class ISender {
		public:
			virtual ~ISender() = default;
			// >= 0: bytes sent; < 0: failure (nothing was sent).
			virtual int send(const CCCommand::Peer& to, CCMessage::IIPBaseMessage& msg) = 0;
	};
}
```

Thêm vào `WorkerManagement`:

```cpp
// Any thread. Independent of Init/Shutdown. nullptr clears it.
static void SetSender(std::shared_ptr<ISender> sender);
static std::shared_ptr<ISender> GetSender();
// Any thread (the receive path). Posts Event{Reply, ref.id, msg, from, tid} to ref.worker.
// false (msg freed) if not initialised, ref invalid or the worker is stopping.
static bool deliverReply(CCCommand::CommandRef ref, uint64_t tid,
                         std::unique_ptr<CCMessage::IMessage> msg, CCCommand::Peer from);
```

- `sSender` là `static std::shared_ptr<ISender>`, đọc và ghi bằng `std::atomic_load`/`std::atomic_store`, giống `sInstance`.
- `post()` hiện có phải **từ chối** `EventType::Reply`, như đang từ chối `Start`. `Reply` chỉ đi vào qua `deliverReply`, để `tid` không bị giả mạo bằng `post`.

### 5.6 Worker

#### 5.6.1 `Event` và `ICommand`

```cpp
// Event.h
enum class EventType { Start, Message, Reply };
struct Event { ...; uint64_t tid = 0; };   // Reply only

// ICommand.h
// A reply never arrived within timeoutMs of sendRequest. Default: stop the command.
virtual int onReplyTimeout(CCWorker::Context& ctx, uint64_t tid) { return CMD_STOP; }
```

- Reply được giao qua `onMessage(ctx, msg, from)` như mọi bản tin khác. Command nhận ra đó là reply bằng `static_cast<const IIPBaseMessage&>(msg).getTID()`, so với `tid` mà `sendRequest` đã trả về.

#### 5.6.2 `Context`

```cpp
// Sends req (must be a Request id) to `to`, waits up to timeoutMs for its reply.
// Returns the tid (!= 0); the outcome is exactly one of onMessage(reply) / onReplyTimeout(tid).
// Returns 0 (req freed, nothing pending) if: req is null or not a Request id, no sender,
// the tid table is full, the send fails, or called off the worker thread.
uint64_t sendRequest(std::unique_ptr<CCMessage::IIPBaseMessage> req, const CCCommand::Peer& to, uint64_t timeoutMs);

// Sends rsp (must be a Reply id) to `to` with TID = requestTid. true if sent.
bool     sendReply  (std::unique_ptr<CCMessage::IIPBaseMessage> rsp, const CCCommand::Peer& to, uint64_t requestTid);
```

Cả hai chuyển tiếp sang `mWorker.sendRequest(mId, ...)` và `mWorker.sendReply(mId, ...)`.

#### 5.6.3 Trạng thái mới trong `Worker` (chỉ thread worker dùng)

```cpp
struct PendingTx { CCCommand::CmdId cmd; uint64_t timerId; };
std::unordered_map<uint64_t, PendingTx>                             mPendingTx;   // tid -> request
std::unordered_map<CCCommand::CmdId, std::unordered_set<uint64_t>>  mTxByCmd;     // cmd -> its tids
```

**Bất biến T1:** `mPendingTx` và `mTxByCmd` luôn khớp nhau và không có set rỗng. Mọi `tid` trong `mPendingTx` đều có trong `TidTable`, trỏ về `{mIndex, cmd}`, và có đúng một timer `ReplyTimeout` đang active với `arg == tid`.

#### 5.6.4 Thuật toán

```text
Worker::sendRequest(cmd, req, to, timeoutMs):
    if tCurrentWorker != this:                     log ERROR; return 0
    if !req || msgKindOf(req->getMsgID()) != Request: log ERROR; return 0
    sender = WorkerManagement::GetSender(); if !sender: log ERROR; return 0
    tid = TidTable::allocAndInsert({mIndex, cmd}); if tid == 0: log ERROR; return 0
    req->setTID(tid)
    if sender->send(to, *req) < 0: TidTable::erase(tid); return 0      // không rò rỉ
    timerId = mTimers.add(cmd, Clock::now(), timeoutMs, TimerKind::ReplyTimeout, tid)
    mPendingTx[tid] = {cmd, timerId}; mTxByCmd[cmd].insert(tid)
    return tid
    // req được giải phóng khi hàm trả về (đã encode xong trong send)
```

- `allocAndInsert` được gọi **trước** `send`, để reply về rất nhanh vẫn tìm thấy đường đi.
- Reply có thể tới worker trước cả khi `mPendingTx` được ghi. Điều đó không sao: event chỉ được xử lý sau khi callback hiện tại trả về.

```text
Worker::sendReply(cmd, rsp, to, tid):
    if tCurrentWorker != this: log ERROR; return false
    if !rsp || msgKindOf(rsp->getMsgID()) != Reply: log ERROR; return false
    sender = GetSender(); if !sender: return false
    rsp->setTID(tid); return sender->send(to, *rsp) >= 0

Worker::dispatch(ev) — thêm nhánh:
    if ev.type == Reply: dispatchReply(ev); return

Worker::dispatchReply(ev):
    it = mPendingTx.find(ev.tid)
    if it == end || it->cmd != ev.cmd: return     // C7: trễ, trùng hoặc giả → bỏ, ev.msg tự giải phóng
    timerId = it->timerId
    eraseTx(ev.tid)                       // xoá khỏi mPendingTx, mTxByCmd, TidTable
    mTimers.take(timerId)                 // gỡ reply-timeout
    c = mCmds.find(ev.cmd); if c == end: return                         // phòng thủ
    ret = guarded(ev.cmd, onMessage(ctx, *ev.msg, ev.peer))
    if ret == CMD_STOP: stopCommand(ev.cmd)

Worker::dispatchTimers() — sau take(f.timerId):
    if f.kind == ReplyTimeout:
        tid = f.arg
        it = mPendingTx.find(tid)
        if it == end || it->cmd != f.cmd:          // theo T1 KHÔNG THỂ xảy ra
            log ERROR "worker %u: orphan reply-timeout tid %llx"; continue
        eraseTx(tid)
        c = mCmds.find(f.cmd); if c == end: continue
        ret = guarded(f.cmd, onReplyTimeout(ctx, tid)); if ret == CMD_STOP: stopCommand(f.cmd)
    else: (như bước 2) onTimeout

Worker::eraseTx(tid):     mPendingTx.erase; gỡ tid khỏi mTxByCmd[cmd] (xoá set rỗng); TidTable::erase(tid)

Worker::stopCommand(id):  mTimers.cancelAll(id)
                          for tid in mTxByCmd[id]: mPendingTx.erase(tid); TidTable::erase(tid)
                          mTxByCmd.erase(id); if mCmds.erase(id): subLoad()

Worker::destroyAllCommands(): for (tid, _) in mPendingTx: TidTable::erase(tid)
                              mPendingTx.clear(); mTxByCmd.clear(); mTimers = TimerHeap(); (rồi như cũ)
```

- `Worker::cancelTimer` không cần đổi: `TimerHeap::cancel` đã chỉ huỷ timer loại `User` (C9).
- **Không có "timeout message".** Reply-timeout không đi qua hàng đợi event: worker tự thức dậy đúng deadline gần nhất (`waitUntil`, có từ bước 2) và gọi `onReplyTimeout` ngay trong `dispatchTimers`. Không cần thread quét định kỳ; thêm thread như vậy sẽ khiến hai thread cùng sửa `mPendingTx` và phá C4.
- Nhánh "orphan reply-timeout" ở trên chỉ để phòng thủ: reply hợp lệ luôn `take` timer trước, command dừng thì `cancelAll`. Gặp log này nghĩa là có bug, không phải tình huống bình thường.

#### 5.6.5 Shutdown

`destroyAllCommands` chạy trên thread worker khi worker dừng, nên mọi TID của worker đó đều bị xoá khỏi `TidTable`. Sau `Shutdown()`, `TidTable::size()` phải trở về giá trị trước khi có request.

### 5.7 `MessageRouter` (mới, `platform/messaging/`)

**File (LF):**
- `platform/messaging/MessageRouter.h`, `MessageRouter.cpp`;
- `platform/messaging/UdpChannel.h`, `UdpChannel.cpp`;
- `platform/messaging/Makefile`: chép `platform/worker/Makefile`, nội dung không đổi (Makefile tự lấy tên thư mục).

```cpp
namespace CCMessaging {
	// One way to send bytes to peers. `addr` is the transport-defined half of a Peer.
	class IChannel {
		public:
			virtual ~IChannel() = default;
			virtual int sendBytes(const uint8_t* buf, int len, uint64_t addr) = 0;  // >= 0 ok
	};

	using MessageFactory = std::function<std::unique_ptr<CCMessage::IIPBaseMessage>()>;
	using RequestHandler = std::function<void(std::unique_ptr<CCMessage::IIPBaseMessage> msg,
	                                          const CCCommand::Peer& from)>;

	struct RouterStats {   // counters, read with stats()
		uint64_t received, routedReplies, startedRequests,
		         droppedNoChannel, droppedShort, droppedTooLong, droppedDecode,
		         droppedUnknownKind, droppedNoRoute, droppedNoHandler, droppedDelivery;
	};

	class MessageRouter {
		public:
			static constexpr int kMaxMsgSize      = 1024;
			static constexpr int kMaxUdpChannels  = 8;

			static void Init();    // installs the router as WorkerManagement's ISender; idempotent
			static void Reset();   // clears channels, factories, handlers, stats; clears the sender (tests)

			static uint32_t addChannel(std::shared_ptr<IChannel> ch);   // id >= 1, never reused
			static void     registerMessage(uint16_t msgId, MessageFactory f);
			static bool     registerHandler(uint16_t msgId, RequestHandler h);   // false unless Request/Notify id
			template <class T>
			static bool     registerCommand(uint16_t msgId);   // handler: WorkerManagement::create<T>(std::move(msg), from)

			// Any thread (transport receive threads, or a worker thread in loopback tests).
			static void onReceive(uint32_t channel, const uint8_t* buf, int len, uint64_t addr);
			// ISender path: encode msg (<= kMaxMsgSize) and send through to.channel. < 0 on failure.
			static int  send(const CCCommand::Peer& to, CCMessage::IIPBaseMessage& msg);

			// UDP helpers (§5.8).
			static uint32_t        openUdp(const char* ip, uint16_t port);   // 0 on failure
			static CCCommand::Peer udpPeer(uint32_t channel, const char* ip, uint16_t port);

			static RouterStats stats();
	};
}
```

**Trạng thái:** biến tĩnh trong `MessageRouter.cpp`, bảo vệ bằng **một** `ILock` (`STD_MUTEX_LOCK`):
- `channels: uint32_t → shared_ptr<IChannel>`, `nextChannel = 1`;
- `factories: uint16_t → MessageFactory`;
- `handlers: uint16_t → RequestHandler`;
- `stats`: `std::atomic<uint64_t>` cho từng bộ đếm.

**Thuật toán nhận** (`onReceive`, chạy trên thread bất kỳ):

```text
stats.received++
lock: ch = channels.find(channel); unlock          ; không thấy → droppedNoChannel; return
if len < kMsgHeaderSize            → droppedShort; return
if len > kMaxMsgSize               → droppedTooLong; return
copy buf → local uint8_t tmp[kMaxMsgSize]          ; decode() nhận buffer không-const
peek: IIPBaseMessage h; h.decode(tmp, len); id = h.getMsgID(); kind = msgKindOf(id)
if kind == Unknown                 → droppedUnknownKind; return
lock: f = factories[id] (copy); h2 = handlers[id] (copy, chỉ Request/Notify); unlock
msg = f ? f() : make_unique<IIPBaseMessage>()
if !msg || msg->decode(tmp, len) < 0 → droppedDecode; return
from = Peer{channel, addr}
Reply:      ref = TidTable::find(msg->getTID())
            không thấy → droppedNoRoute; return
            WorkerManagement::deliverReply(*ref, tid, std::move(msg), from) ? routedReplies++ : droppedDelivery++
Request/Notify: if !h2 → droppedNoHandler; return
            h2(std::move(msg), from); startedRequests++
```

**Gửi** (`send`):

```text
lock: ch = channels.find(to.channel) (copy shared_ptr); unlock   ; không thấy → return -1
uint8_t buf[kMaxMsgSize]; n = msg.encode(buf, kMaxMsgSize); if n <= 0 → return -1
return ch->sendBytes(buf, n, to.addr)
```

**Các điểm khác:**
- `Init()` gọi `WorkerManagement::SetSender(std::make_shared<RouterSender>())`. `RouterSender::send(to, msg)` chỉ gọi `MessageRouter::send(to, msg)`.
- `Reset()` gọi `SetSender(nullptr)`. Sau `Reset()` phải `Init()` lại.
- `registerCommand<T>` (template trong header): T phải dựng được từ `CCCommand::Peer`; `onStart` nhận bản tin request làm `initial`.
  ```cpp
  return registerHandler(msgId, [](std::unique_ptr<CCMessage::IIPBaseMessage> m, const CCCommand::Peer& from) {
      CCWorker::WorkerManagement::create<T>(std::move(m), from);
  });
  ```
- C10: không bao giờ giữ lock khi gọi `sendBytes`, factory, handler, `deliverReply` hay `create`.

### 5.8 UDP glue (`UdpChannel`)

- **`UdpChannel : IChannel`:** giữ `CCTransport::IConnection* conn`, không sở hữu và không xoá, vì transport không có đường đóng kết nối.
  - `sendBytes(buf, len, addr)`:
    - `ip = (uint32_t)(addr >> 16)` (network order);
    - `port = (uint16_t)(addr & 0xFFFF)`;
    - gọi `conn->SendData(const_cast<uint8_t*>(buf), len, port, ip)`.
- **Mã hoá địa chỉ UDP:** `addr = ((uint64_t)ip_network_order << 16) | (uint16_t)port_host_order`. Đây cũng là nội dung comment hiện có trong `CommandTypes.h`.
- **Callback nhận:** callback của transport không mang dữ liệu người dùng, nên dùng `kMaxUdpChannels` hàm trampoline sinh bằng template:
  ```cpp
  std::atomic<uint32_t> gUdpSlotChannel[kMaxUdpChannels];   // slot -> channel id, 0 = unused
  template <int N> void udpRx(uint8_t* buf, int len, uint32_t ip, int16_t port) {
      uint32_t ch = gUdpSlotChannel[N].load();
      if (ch) MessageRouter::onReceive(ch, buf, len, ((uint64_t)ip << 16) | (uint16_t)port);
  }
  // table: Receivecb_fp kUdpRx[kMaxUdpChannels] = { udpRx<0>, ..., udpRx<7> };
  ```
- **`openUdp(ip, port)`:**
  1. Lấy slot kế tiếp (atomic, không dùng lại). Hết slot thì trả `0`.
  2. `conn = ConnectionFactory::createConnection(UDP_TYPE, (char*)ip, (int16_t)port, kUdpRx[slot])`. `conn == nullptr` thì trả `0`.
  3. `ch = addChannel(make_shared<UdpChannel>(conn))`.
  4. `gUdpSlotChannel[slot] = ch`. Phải làm **trước** khi `Bind`, vì thread nhận bắt đầu chạy ngay trong `Bind`.
  5. `conn->Bind()`, rồi trả `ch`.
  
  `Bind` gọi `abort()` khi lỗi (hành vi có sẵn của transport, chấp nhận).
- **`udpPeer(channel, ip, port)`:** `inet_pton(AF_INET, ip, &ipNet)`, rồi `Peer{channel, ((uint64_t)ipNet << 16) | port}`. `ip` không hợp lệ thì trả `Peer{}` (channel 0, sẽ gửi thất bại).
- Sau `Reset()`, slot UDP cũ vẫn trỏ tới channel id cũ, nhưng channel đó đã bị xoá khỏi bảng, nên mọi gói tới đều thành `droppedNoChannel`. Chấp nhận được, vì transport sẽ được viết lại.

### 5.9 Sample và app

**`platform/command/SampleRequestCommand.{h,cpp}` (mới):**
- Constructor: `explicit SampleRequestCommand(CCCommand::Peer server)`.
- `onStart`:
  - `tid = ctx.sendRequest(std::make_unique<CCMessage::SampleMsg>(), mServer, 3000)`;
  - nếu `0` thì `CMD_STOP`, ngược lại `CMD_CONTINUE`.
- `onMessage`: log `"reply tid %u"`, rồi `CMD_STOP`.
- `onReplyTimeout`: log, rồi `CMD_STOP`.
- `onTimeout`: `CMD_STOP`.

**`SampleResponderCommand(CCCommand::Peer from)`:**
- `onStart(ctx, initial)`:
  - `req = dynamic_cast<const IIPBaseMessage*>(initial)`; nếu null thì `CMD_STOP`;
  - `rsp = make_unique<SampleMsg>()`; `rsp->setMsgID(MSG_SAMPLE_REPLY_ID)`;
  - `ctx.sendReply(std::move(rsp), mFrom, req->getTID())`;
  - `CMD_STOP`.
- `onMessage` và `onTimeout`: `CMD_STOP`.

**`server/server.cpp`** (bỏ `ReceiveCB` và `ConnectionManagement`):
```text
WorkerManagement::Init(6); MessageRouter::Init();
registerMessage(MSG_SAMPLE_ID, [] { return std::make_unique<SampleMsg>(); });
registerCommand<SampleResponderCommand>(MSG_SAMPLE_ID);
MessageRouter::openUdp("127.0.0.1", 3388); vòng lặp như cũ
```

**App gửi request (lúc đó là `m2m/client.cpp`, đã bỏ khỏi dự án này):**
```text
WorkerManagement::Init(6); MessageRouter::Init();
registerMessage(MSG_SAMPLE_REPLY_ID, [] { return std::make_unique<SampleMsg>(); });
ch = MessageRouter::openUdp("127.0.0.1", 3399);
create<SampleRequestCommand>(nullptr, MessageRouter::udpPeer(ch, "127.0.0.1", 3388)); vòng lặp như cũ
```

`SampleCommand` (sample timer) giữ nguyên.

### 5.10 Xoá và sửa file khác

| File | Thay đổi |
|---|---|
| `platform/transport/ConnectionManagement.{h,cpp}` | `git rm` |
| `platform/include/nemgmt.h` | bỏ include `transport/ConnectionManagement.h`; thêm `messaging/MessageRouter.h` |
| `platform/Makefile` (**CRLF**) | thêm `messaging` vào `SUBDIRS`, ngay sau `transport` |
| `tests/Makefile` | thêm `messaging` vào `PLATFORM_DIRS` |
| `tests/transport_test.cpp` | bỏ `ConnectionManagement`; gửi bằng `a->SendData(buf, n, 39002, inet_addr("127.0.0.1"))`, trong đó `buf`/`n` lấy từ `SampleMsg::encode`. Phần kiểm tra giữ như cũ: độ dài nhận được so với kết quả `encode` (nay là 12). `setTID(7)` vẫn hợp lệ với TID 64 bit |

### 5.11 Tài liệu `docs/DESIGN-worker-event.md`

Viết bằng tiếng Việt, chỉ sửa đúng các chỗ sau:
- **§4.6:**
  - `TidTable` thuộc `platform/worker`;
  - có giới hạn `kMaxPendingTx`;
  - TID 64 bit = 32 bit đếm tăng + 32 bit ngẫu nhiên (`secureRandom32`); header trên dây 12 byte;
  - không kiểm tra peer khi nhận reply.
- **§4.7:** phần phân loại và định tuyến nằm ở `platform/messaging` (`MessageRouter`); transport chỉ còn bytes; đã xoá `ConnectionManagement`.
- **§4.5:** chữ ký `sendReply(rsp, to, requestTid)`.
- **§10 bước 3:** đánh dấu **Đã xong**, kèm nhánh và commit. Ghi chú các điểm khác HLD ở §2.3 và việc lỗi 7, 8 đã được sửa.
- **§10:** thêm một bước mới ngay sau bước 3, **"Giám sát peer (heartbeat)"**, chưa làm, nội dung:
  - `HeartbeatCommand` mỗi peer: timer định kỳ → `sendRequest(HeartbeatReq, peer, T)`; reply → online, reset bộ đếm; `onReplyTimeout` → tăng bộ đếm, quá N lần → offline;
  - bảng trạng thái peer (`online/offline`, `lastSeen` cập nhật trong `MessageRouter::onReceive`);
  - API để command khác đăng ký nhận sự kiện online/offline;
  - transport có kết nối thật (TCP, FIFO) sau này có thể báo thêm sự kiện kết nối/mất kết nối qua `IChannel`.
- **`docs/ARCHITECTURE.md` §7:** thêm vào cuối mục lỗi 7 và lỗi 8 dòng "Đã sửa ở bước 3".

---

## 6. Luồng xử lý

**Request, rồi reply về đúng hạn**
```text
cmd.onStart → ctx.sendRequest(req, P, 3000)
  TidTable[t] = {k, id}; send; timer RT(t) 3 s; mPendingTx[t] = {id, RT}  → trả t
UDP thread: onReceive → Reply → find(t) = {k,id} → deliverReply → post Event{Reply, id, msg, P, t}
worker k: dispatchReply: khớp t, id → eraseTx(t); take(RT) → onMessage(reply)
```

**Reply và timeout cùng tới hạn (C6)**
```text
worker bận; trong lúc đó reply được post và RT(t) tới hạn
vòng kế tiếp: batch = [Reply t] → dispatchReply → eraseTx(t), take(RT) → onMessage
              dispatchTimers: RT không còn active → không bắn
```

**Không có reply**
```text
worker tự thức đúng deadline (waitUntil, không cần message nào tới)
RT(t) tới hạn → take ✓ → kind ReplyTimeout → mPendingTx có t → eraseTx(t) → onReplyTimeout(t)
reply tới trễ: onReceive → find(t) không thấy → droppedNoRoute
               (hoặc tới giữa lúc find và dispatch → dispatchReply không thấy t → bỏ)
```

**Command dừng khi còn request đang chờ**
```text
stopCommand(id) → cancelAll (gỡ cả RT) → TidTable::erase mọi t của id → erase command
reply tới sau đó → droppedNoRoute, hoặc bị bỏ trong dispatchReply
```

**Request hoặc notify mới từ mạng**
```text
onReceive → Request/Notify → handlers[id](msg, from) → create<T>(msg, from)
T::onStart(ctx, msg) → ctx.sendReply(rsp, from, msg.getTID())
```

---

## 7. Luật thread

| Dữ liệu | Ai đọc/ghi | Bảo vệ |
|---|---|---|
| `TidTable` | mọi worker (`allocAndInsert`, `erase`), thread nhận (`find`) | lock riêng của `TidTable` |
| `mPendingTx`, `mTxByCmd`, `mTimers` | chỉ thread worker sở hữu | không lock |
| Bảng `channels`, `factories`, `handlers` của router | mọi thread | lock riêng của router: copy ra rồi nhả lock, sau đó mới gọi |
| `sSender` | mọi thread | `atomic_load` / `atomic_store` |
| `gUdpSlotChannel[]` | `openUdp`, thread UDP | `std::atomic` |

- Không có chỗ nào giữ hai lock cùng lúc.
- Không gọi ra ngoài khi đang giữ lock (C10).

---

## 8. Lỗi và các trường hợp biên

| Trường hợp | Hành vi |
|---|---|
| Gói ngắn hơn 12 byte (header) / dài hơn 1024 byte | `droppedShort` / `droppedTooLong` |
| MsgID có nibble loại là `0x0`, `0x4`–`0xF` | `droppedUnknownKind` |
| Notify `0x3xxx` | Đi theo nhánh handler, **không** bị coi là request; không động tới `TidTable` |
| Reply có `tid` lạ, `tid == 0`, reply trễ hoặc trùng lặp | `droppedNoRoute`, hoặc bị bỏ trong `dispatchReply`; không callback nào được gọi |
| Reply có đúng seq nhưng sai phần ngẫu nhiên (đoán TID) | `TidTable::find` không thấy → `droppedNoRoute`; request vẫn chờ reply thật hoặc timeout |
| Reply từ peer khác `to` nhưng đúng TID | **Được nhận** (không kiểm tra peer, §2.3). Bên gửi phải biết TID đầy đủ 64 bit |
| Request không có handler | `droppedNoHandler` |
| `send` thất bại / chưa có sender / `TidTable` đầy | `sendRequest` trả 0; không rò rỉ TID hay timer |
| `sendRequest` với MsgID không phải request | Trả 0, log ERROR |
| `sendReply` với MsgID không phải reply | Trả `false`, không gửi gì |
| Command `cancelTimer(id)` trúng id của reply-timeout | Không có tác dụng (C9) |
| `deliverReply` khi worker đang dừng | `false`, `droppedDelivery`, bản tin được giải phóng |
| `onReplyTimeout` hoặc `onMessage` ném exception | Như bước 2: log rồi `CMD_STOP`; mọi TID và timer của command bị dọn |

**Kiểu xuống dòng của các file sẽ sửa** (cột index của `git ls-files --eol`):

| File | Kiểu |
|---|---|
| `platform/Makefile` | **CRLF**: stage bằng `git -c core.autocrlf=false add` |
| Các file còn lại trong §5 | LF |

---

## 9. Đặc tả test

Quy ước chung:
- Mọi lần chờ đều có giới hạn.
- `WorkerSession` và `RouterSession` khai báo **sau** các biến local mà hook capture.
- Bản tin trong test dùng `TestIpMsg : IIPBaseMessage` có bộ đếm `destroyed` (thêm vào `tests/test_helpers.h`).

### 9.1 `tests/message_test.cpp` (mới): lỗi 7, 8

| Test | Kiểm tra |
|---|---|
| `header_roundtrip_preserves_fields` | `kMsgHeaderSize == 12`. `setMsgID(0x1002)`, `setMsgLen(12)`, `setTID(0x0102030405060708)`; `encode(buf, 12) == 12`; byte trên dây: `buf[0..1] == {0x10, 0x02}`, `buf[2..3] == {0x00, 0x0C}`, `buf[4..11] == {0x01, …, 0x08}`. `decode` vào một bản tin mới → `getMsgID()==0x1002`, `getMsgLen()==12`, `getTID()==0x0102030405060708` |
| `decode_short_buffer_fails` | `decode(buf, 11) < 0` |
| `encode_exact_header_size_ok` | `encode(buf, 12) == 12`; `encode(buf, 11) < 0` |
| `msg_kind_classification` | `msgKindOf`: `0x1002` → Request, `0x2002` → Reply, `0x3005` → Notify, `0x0002` → Unknown, `0x4001` → Unknown. `IS_MSG_REQ(0x3000)==false`, `IS_MSG_NOTIF(0x3000)`, `IS_MSG_REPLY(0x2002)`, `IS_MSG_REQ(0x1002)` |
| `sample_ids` | `MSG_SAMPLE_ID==0x1002`, `MSG_SAMPLE_REPLY_ID==0x2002` |

### 9.2 `tests/timer_heap_test.cpp` (thêm)

| Test | Kiểm tra |
|---|---|
| `heap_fired_carries_kind_and_arg` | `add(1, t0, 10, ReplyTimeout, 77)` → `collectExpired` cho ra `kind==ReplyTimeout` và `arg==77` |
| `heap_user_cancel_ignores_reply_timeout` | `cancel(1, id) == false` cho timer `ReplyTimeout`; sau đó `take(id) == true` |
| `heap_cancelAll_removes_every_kind` | Command 1 có một timer `User` và một `ReplyTimeout`; sau `cancelAll(1)` thì `activeCount()==0` |
| `heap_compaction_keeps_kind_arg` | 3000 timer `User` 1 h (đã huỷ) và 1 timer `ReplyTimeout` (arg 5, 10 ms); sau khi gọn heap, `collectExpired` cho ra đúng timer đó với `arg==5` |

### 9.3 `tests/tid_table_test.cpp` (mới)

| Test | Kiểm tra |
|---|---|
| `tid_alloc_nonzero_unique_and_routes` | 1000 lần cấp: không có 0, không trùng; `find(t)` trả về đúng owner; phần seq (`t >> 32`) của các lần cấp liên tiếp tăng đúng 1. Sau khi `erase` hết: `find` rỗng và `size()` trở về giá trị trước đó |
| `tid_seq_wraps_to_zero` | `setSeqForTest(0xFFFFFFFF)` → TID đầu có `t >> 32 == 0xFFFFFFFF`, TID kế có `t >> 32 == 0`. Dọn sạch sau test |
| `tid_random_part_varies` | 100 TID liên tiếp: phần thấp (`(uint32_t)t`) có ít nhất 90 giá trị khác nhau (nguồn thật, không thay) |
| `tid_zero_never_issued` | `setSeqForTest(0)` + `setRandomForTest` trả lần lượt `0, 0, 5` → TID được cấp là `5` (seq 0, rnd 5), không phải 0. Khôi phục `setRandomForTest(nullptr)` |
| `tid_collision_retries_and_terminates` | `setRandomForTest` luôn trả `7`; `setSeqForTest(100)` → cấp `t1`; `setSeqForTest(100)` lần nữa → cấp `t2 != t1` (đổi sang seq mới sau khi thử hết). Khôi phục nguồn ngẫu nhiên |
| `tid_concurrent_alloc_unique` | 4 `std::thread`, mỗi thread cấp 10000 TID → 40000 TID khác nhau; sau khi xoá hết thì `size()` về giá trị cũ |

### 9.4 `tests/worker_tx_test.cpp` (mới)

**Hạ tầng test:**
- `FakeSender : ISender`, lưu dưới mutex mỗi bản tin đã gửi dạng `{Peer to, msgId, tid}`. Có cờ `fail` để `send` trả `-1`.
- Đặt bằng `WorkerManagement::SetSender`, và gỡ lại bằng `SetSender(nullptr)` trong destructor của một helper RAII.
- Reply được tiêm từ thread test: `auto r = TidTable::find(t); WorkerManagement::deliverReply(*r, t, make_unique<TestIpMsg>(0x2002, t), P)`.
- `Probe` thêm:
  - `replyTimeoutHook`;
  - bộ đếm `replyTimeouts`;
  - `replyTimeoutTids`;
  - `messageTids` (TID của các `IIPBaseMessage` nhận được);
  - `order` thêm `'R'` cho `onReplyTimeout`.

| Test | Kịch bản và kiểm tra |
|---|---|
| `request_then_reply_delivers_onMessage_once` | onStart: `t = sendRequest(TestIpMsg(0x1002), P, 300)`, trả CONTINUE; msgHook trả STOP. Sender thấy `tid==t`, `msgId==0x1002`, `to==P`. Tiêm reply → `messages==1`, `messageTids=={t}`, `destroyed==1`. Chờ 500 ms → `replyTimeouts==0`; `TidTable::find(t)` rỗng |
| `no_reply_calls_onReplyTimeout_once` | `timeout=50`; replyTimeoutHook trả STOP → `replyTimeouts==1`, `replyTimeoutTids=={t}`, `destroyed==1`, `find(t)` rỗng. Tiêm reply trễ bằng ref đã lưu → `messages==0`; `TestIpMsg::destroyed` tăng (bản tin được giải phóng) |
| `reply_wins_over_expired_timeout_same_turn` | onStart: `t = sendRequest(..., 10)`, đặt `phase=1`, chờ tới khi `phase==2` (tối đa 1 s) rồi busy-wait thêm 30 ms. Test: chờ `phase==1`, tiêm reply, đặt `phase=2`. Kiểm tra: `order == {'S','M'}`, `replyTimeouts==0` (chờ thêm 300 ms) |
| `duplicate_reply_dropped` | msgHook trả CONTINUE; tiêm reply hai lần → `messages==1`; cả hai bản tin đều bị giải phóng |
| `reply_with_wrong_random_part_dropped` | `t = sendRequest(...)`. Từ thread test gọi `TidTable::find(t ^ 1)` → rỗng (giống đường nhận thật). Tiêm thẳng `deliverReply(ref, t ^ 1, …)` → `messages==0` (bị bỏ trong `dispatchReply`). Tiêm reply với `t` → `messages==1` |
| `stop_with_pending_request_cleans_up` | `t = sendRequest(..., 200)`; `sendMessage` (TestMsg) làm command dừng → `destroyed==1`, `find(t)` rỗng; chờ 400 ms → `replyTimeouts==0` |
| `shutdown_clears_pending_tids` | Ghi lại `TidTable::size()` ban đầu; 3 command, mỗi command 1 request 1 h; `Shutdown()` → `size()` trở về giá trị ban đầu |
| `send_failure_returns_zero_and_leaks_nothing` | `fail=true` → `sendRequest == 0`; `TidTable::size()` không đổi; chờ 200 ms → `replyTimeouts==0` |
| `no_sender_returns_zero` | `SetSender(nullptr)` → `sendRequest == 0` |
| `sendRequest_rejects_non_request_ids` | ID `0x2002` → 0; `0x3001` → 0; `nullptr` → 0; sender không nhận được gì |
| `sendReply_sets_tid_and_requires_reply_id` | `sendReply(TestIpMsg(0x2002), P, 1234) == true`; sender thấy `tid==1234`. `sendReply(TestIpMsg(0x1002), P, 1) == false`; sender không nhận thêm gì |
| `cancelTimer_cannot_cancel_reply_timeout` | onStart: `t = sendRequest(..., 50)`; `ctx.cancelTimer(i)` với `i` từ 1 tới 20 → `onReplyTimeout(t)` vẫn tới |
| `independent_requests_resolve_independently` | 3 request (timeout 100 ms); chỉ tiêm reply cho request thứ hai → `messageTids=={t2}`; `replyTimeoutTids` gồm `t1` và `t3` (thứ tự nào cũng được); `destroyed==0` (các hook trả CONTINUE) |
| `default_onReplyTimeout_stops_command` | Một command không override `onReplyTimeout`, `timeout=20` → `destroyed==1` |
| `exception_in_onReplyTimeout_cleans_up` | replyTimeoutHook ném exception; command còn request thứ hai đang chờ (1 h) → `destroyed==1`; `find(t2)` rỗng |

### 9.5 `tests/router_test.cpp` (mới)

**Hạ tầng test:**
- `RouterSession` (RAII): khi dựng gọi `MessageRouter::Reset(); MessageRouter::Init();`, khi huỷ gọi `MessageRouter::Reset()`.
- `FakeLink` nối hai `FakeChannel` A và B:
  - `A.sendBytes(buf, len, addr)` gọi `MessageRouter::onReceive(chB, buf, len, kAddrA)`;
  - `B.sendBytes` gọi `onReceive(chA, buf, len, kAddrB)`.
  - Với `kAddrA = 0xA`, `kAddrB = 0xB`, bên A gửi tới `Peer{chA, kAddrB}` và bên B thấy người gửi là `Peer{chB, kAddrA}`.
- Command `EchoResponder(Peer from)`: trả lời bằng ID `0x2002` với cùng TID, rồi STOP.
- Factory đăng ký cho `0x1002`, `0x2002`, `0x3005`: `TestIpMsg`.

| Test | Kiểm tra |
|---|---|
| `fake_link_request_reply_end_to_end` | `registerCommand<EchoResponder>(0x1002)`. Requester (ProbeCmd) gửi tới `Peer{chA, kAddrB}` → `onMessage` với `tid==t` trong 2 s; `stats().routedReplies==1`, `startedRequests==1` |
| `notify_goes_to_handler_not_tid_table` | `registerHandler(0x3005, ...)` đếm số lần gọi; `onReceive` một notify → handler được gọi 1 lần; `droppedNoRoute==0` |
| `register_handler_rejects_reply_and_unknown_ids` | `registerHandler(0x2002, h) == false`; `registerHandler(0x0002, h) == false` |
| `short_long_unknown_packets_dropped` | `len=5` → `droppedShort`; `len=1025` → `droppedTooLong`; header `0x0002` → `droppedUnknownKind` |
| `reply_without_route_dropped` | Reply `0x2002` với TID chưa cấp → `droppedNoRoute==1` |
| `request_without_handler_dropped` | Request `0x1003` → `droppedNoHandler==1` |
| `unknown_channel_dropped` | `onReceive(999, ...)` → `droppedNoChannel==1` |
| `send_to_unknown_channel_fails` | `MessageRouter::send(Peer{999, 1}, msg) < 0`; một command gọi `sendRequest` tới channel 999 nhận về 0 |
| `udpPeer_encoding` | `udpPeer(3, "127.0.0.1", 39011) == Peer{3, ((uint64_t)inet_addr("127.0.0.1") << 16) \| 39011}` |
| `udp_end_to_end_request_reply` | `c1 = openUdp("127.0.0.1", 39011)`, `c2 = openUdp("127.0.0.1", 39012)`; `registerCommand<EchoResponder>(0x1002)`; requester gửi tới `udpPeer(c1, "127.0.0.1", 39012)` → `onMessage` trong 2 s. Dùng port 39011/39012, khác với `transport_test` |

### 9.6 Test có sẵn

Mọi test hiện có phải vẫn qua. `transport_test` phải được sửa theo §5.10.

---

## 10. Thứ tự commit

Mỗi commit đều build được và test qua.

1. `Message: fix header byte order (bug 8) and kind classification (bug 7)`: §5.1, test §9.1.
2. `Worker: TimerKind in TimerHeap; secureRandom32; TidTable`: §5.2–5.4, test §9.2–9.3.
3. `Worker: sendRequest/sendReply, Reply events, onReplyTimeout, pending tx cleanup`: §5.5–5.6, test §9.4.
4. `Messaging: MessageRouter (routing, handlers, UDP glue)`: §5.7–5.8, test §9.5. Thêm `messaging` vào `tests/Makefile` ngay ở commit này.
5. `Remove ConnectionManagement; samples, apps and docs for design step 3`: §5.9–5.11.

---

## 11. Bàn giao

### 11.1 Commit message

Mỗi commit message kết thúc bằng trailer mô tả người thực hiện, theo quy ước của bên thực hiện.

### 11.2 Lệnh kiểm tra trước khi bàn giao

```bash
make -C tests test && make -C tests asan && make -C tests tsan && make -C tests apps-check
# chạy TSan thêm 4 lần
for i in 1 2 3 4; do tests/build/run_tests_tsan | tail -1; done
# các grep sau phải KHÔNG ra dòng nào:
grep -rn "ConnectionManagement\|CHECK_MASK\|MSG_BASE_REPLY_ID" platform server tests --include=*.cpp --include=*.h \
     | grep -v "^platform/mqtt\|^platform/rest"
grep -rn "#include.*\(message\|command\|worker\|messaging\)/" platform/transport --include=*.cpp --include=*.h
grep -rn "#include.*\(transport\|messaging\)/" platform/worker platform/command --include=*.cpp --include=*.h
grep -rn "std::thread\|std::mutex\|std::condition_variable\|pthread_\|usleep" platform/worker platform/command platform/messaging
```

### 11.3 Bàn giao để review

- Push nhánh `feature/worker-event-step3` và mở PR, hoặc báo tên nhánh.
- Mô tả PR (hoặc một báo cáo như `docs/BAO-CAO-buoc2-worker-timer.md`) gồm:
  - output của §11.2;
  - mọi chỗ làm khác tài liệu này, kèm lý do.

---

## 12. Tiêu chí nghiệm thu và checklist review

Bất kỳ mục **[B]** nào không đạt đều chặn merge.

| # | Mục | Cách kiểm tra |
|---|---|---|
| R1 [B] | Đủ mọi test ở §9; test, asan và tsan qua 5/5 lần | Chạy lại §11.2 |
| R2 [B] | C4: đúng một kết quả cho mỗi request | Đọc `dispatchReply`, nhánh `ReplyTimeout` trong `dispatchTimers`, `eraseTx`, `stopCommand`. Mọi đường đi đều xoá `mPendingTx` **trước** khi gọi callback |
| R3 [B] | Bất biến T1; không rò rỉ TID trong mọi đường thoát của `sendRequest` | Đọc code; test `send_failure_…`, `shutdown_clears_pending_tids` |
| R4 [B] | C5: thread nhận chỉ `find`; chỉ worker gọi `erase` | `grep -n "TidTable::erase" platform`: chỉ được xuất hiện trong `worker.cpp` |
| R5 [B] | C7, C8: kiểm tra tid và cmd khi nhận reply; TID = seq + ngẫu nhiên từ `secureRandom32` (không dùng `mt19937`/`rand`) | Đọc `dispatchReply`, `TidTable.cpp`, `SecureRandom.cpp`; test `reply_with_wrong_random_part_dropped`, §9.3 |
| R6 [B] | C9: `cancel` của heap chỉ huỷ timer `User` | Đọc `TimerHeap::cancel`; test ở §9.2 và `cancelTimer_cannot_cancel_reply_timeout` |
| R7 [B] | C10: không gọi ra ngoài khi giữ lock (router, `TidTable`) | Đọc `MessageRouter.cpp` và `TidTable.cpp` |
| R8 [B] | C3: layering | Các grep ở §11.2 |
| R9 [B] | Lỗi 7 và 8 đã được sửa | Test §9.1 |
| R10 [B] | `post()` từ chối `Reply` và `Start` | Đọc `WorkerManagement::post` |
| R11 | `openUdp` gán slot → channel trước `Bind` | Đọc code |
| R12 | Sample và app đúng §5.9; `apps-check` qua | Đọc diff |
| R13 | Tài liệu §5.11 khớp với hành vi thật | Đọc diff tài liệu |
| R14 | Line ending đúng §8; không sửa file ngoài §5 | `git diff --stat main...`, `git ls-files --eol` |
| R15 | Test không thể treo; `WorkerSession`/`RouterSession` khai báo sau các biến bị capture | Đọc test |
