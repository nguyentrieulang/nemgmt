# LLD — PeerMgmt, phía worker và command: `ctx.reply` và bỏ `CCCommand::Peer`

Kiến trúc đã được Lang duyệt (Q-013, QĐ-071, 28/12/2026).

| Mục | Giá trị |
|---|---|
| Lịch sử | 1.4 (Lan, 28/12/2026): luật của `MessageRouter::send` (4.8) theo code đã commit; gỡ câu "chưa kiểm vì chưa viết". 1.3 (Lan, 28/12/2026): sửa cho khớp code sau review của Tú và Dũng, 28/12/2026. 1.2 (Lan, 28/12/2026): sửa theo `BAO-CAO-review-peermgmt-fw-v2-lld.md` mục 3 và 5 (W1–W3, X2, X3, X4, X6) |
| Phiên bản | 1.4. Bản 1.1 (28/12/2026), Lan: thêm chốt P1 của Quân và phát hiện P8, P9 của Tú khi review HLD |
| HLD | `docs/DE-XUAT-KT-peermgmt.md` (KT-20261226-02): mục 1.3, 5.7, 5.11, 6, 7 |
| Code nền | nhánh `main`, commit `027dd34` |
| Nhánh thực hiện | `main` (QĐ-030) |
| Mức | M4 |
| Commit HLD phủ ở đây | K5, K6 (K4, K7 chỉ ở chỗ giáp ranh) |
| LLD liên quan | `docs/LLD-peermgmt-module.md` (`IPeer`, `UdpPeer`, `FifoPeer`, `LocalPeerMgmt`, `RemotePeerMgmt`, heartbeat, `getdeviceinfo`, hàm load); `docs/LLD-fw-update-v2-*.md` (dùng `ctx.reply`, `requestPeer`, `sendNotify`) |

## 1. Bối cảnh: code hiện tại

- `Worker::mCmds` là `unordered_map<CmdId, unique_ptr<ICommand>>` (`worker.h:147`). Mỗi command chỉ được chạm trên thread worker sở hữu nó.
- `CCCommand::Peer { uint32_t channel; uint64_t addr; }` (`CommandTypes.h:15`) đi xuyên: `MessageRouter::onReceive` → `Event.peer` → `onMessage(ctx, msg, from)`; và ngược lại qua `ctx.sendRequest(req, to, ms)`, `ctx.sendReply(rsp, to, tid)` → `TxLedger` → `ISender::send(to, msg)`.
- Request từ mạng: `MessageRouter::registerCommand<T>` gọi `WorkerManagement::create<T>(initial = request, from)`. `T` cất `from` rồi tự trả lời bằng `sendReply(rsp, mFrom, req->getTID())`.
- Không command nào trong `platform/` đọc tham số `from` của `onMessage`.
- Reply ghép với request chỉ bằng TID (`TidTable`, `TxLedger`).
- Command dừng đi qua `Worker::stopCommand`; dừng hệ thống đi qua `shutdownCommands` rồi `destroyAllCommands`.

## 2. Phạm vi

### 2.1 Trong phạm vi
- Worker giữ nguồn gốc của request; `Context::reply`, `requestPeer`, `sendNotify`; bỏ `Context::sendReply`.
- P1 (Quân chốt): `Context::sendNotify` thuộc lượt PeerMgmt và **tài liệu này định nghĩa đầy đủ** (mục 4.4.1); LLD firmware chỉ dùng.
- `ICommand::onMessage` bỏ `from`; `Event`, `TxLedger`, `ISender`, `WorkerManagement`, `MessageRouter` đổi kiểu.
- Chuyển mọi nơi dùng `CCCommand::Peer`, xóa `struct Peer`.
- Test cũ phải sửa và các ca mới số 2, 14, 15, 16, 17 của HLD mục 7.1.

### 2.2 Ngoài phạm vi
- `LocalPeerMgmt::setFwVersion(uint32_t)` và `platform/message/FwVersion.h` (P1): thuộc `LLD-peermgmt-module.md`, không định nghĩa ở đây.
- Nội dung `platform/peermgmt`, bản tin, `PeerMessages`, `PeerFeature`, `PeerIni`, hàm load, luật của `HeartbeatCommand` và command `getdeviceinfo`: xem `LLD-peermgmt-module.md`.
- `CommandRef`, `CmdId`, `TidTable`, cách ghép reply, timer, blocking pool: giữ nguyên.
- Kiểm nguồn của reply (F17): không đổi.

### 2.3 Chỗ khác HLD / đề nghị sửa HLD

| # | HLD | LLD | Lý do |
|---|---|---|---|
| H1 | 5.7: `IChannel` thêm hàm cho biết loại peer; mục 7 không nói thuộc commit nào | Phải có từ **K4**, cùng chỗ nối `Peer` ↔ `PeerPtr` (mục 4.8) | Heartbeat ở K4 đã cần đối tượng `IPeer` cho `heartbeatSeen`. Đề nghị Dũng ghi vào dòng K4 |
| H2 | 5.7 khai `requestPeer()` cùng `reply` | `requestPeer()` thêm ở **K6**, không ở K5 | Ở K5 nguồn gốc còn kiểu `Peer` cũ. Hệ quả: từ K5 tới K6, dòng log của `SampleResponderCommand` không có phần "from" |
| H3 | 7.1 ca 17 `request_origin_freed_with_command` | Viết ở **K6** | Ở K5 nguồn gốc là struct giá trị, không có đối tượng để giải phóng |
| H4 | Dòng K5: "Hưng: worker, command. Long: registerCommand" | Thêm **Vân: tests** vào K5 | Xóa `sendReply` và constructor nhận `Peer` làm ba file test không biên dịch được |
| H5 | Dòng K6: "Hưng: worker, command" | `HeartbeatCommand` (đã dời sang `platform/command` ở K4) do **Hưng** sửa ở K6 | Theo chủ thư mục |
| H6 | Không nói TID của notify | `sendNotify` luôn đặt TID 0 trước khi gửi [GIẢ ĐỊNH] | Notify không có reply, `TidTable` không tham gia; bên nhận không được coi TID của notify là có nghĩa. Khớp giả định trong `LLD-fw-update-v2-client.md` |
| H7 | 7: K5 khoảng 45 file, K6 khoảng 50 | Đếm được K5: 48 file, K6: 55 file (mục 6) | Đếm trên code nền; X3 thêm `PeerMessages.cpp`, `peer_heartbeat_test.cpp` |
| H8 | 5.3, 5.7: `channel()`, `sendAddress()` công khai, "reviewer kiểm" | **P8:** hai hàm là `protected`, `MessageRouter` là friend | Trình biên dịch chặn command (và worker, test) thay cho reviewer. Hệ quả: 4.7, 4.8, 5.2 (T9), 8 |
| H9 | 5.7: `reply` trả `false` khi "rsp is not a reply" | **P9:** còn đòi `reply == (request & 0x0FFF) \| 0x2000` | Chặn trả nhầm loại bản tin với đúng TID. Mọi cặp request/reply hiện có đều theo luật này (0x1001, 0x1002, 0x11xx, 0x1301) |
| H10 | 7.1: 20 ca | Thêm ca `ctx_reply_after_peer_removed` (ca thứ 21) | Bảo đảm B4 ở mục 4.10 cần một ca |

## 3. Ràng buộc

- **C1.** `platform/worker` và `platform/command` không include `transport`, `messaging`. `worker` chỉ include `peermgmt/IPeer.h`.
- **C2.** Nguồn gốc của command chỉ đọc, ghi trên thread worker sở hữu command; không có khóa mới trong `worker`.
- **C3.** `reply`, `requestPeer`, `sendNotify` gọi ngoài thread worker: log ERROR, trả `false` hoặc null, không chạm `mCmds`.
- **C4.** Không giữ khóa nào khi gọi `ISender::send` (như hiện nay). `send` chỉ được phép re-entry bằng `post`/`create` (`ISender.h`), nên `mCmds` không đổi trong lúc gửi.
- **C5.** Đường dừng command và dừng hệ thống không cấp phát thêm và không ném exception.
- **C6.** Mỗi request trả lời thành công tối đa một lần.
- **C7 (P8).** `IPeer::channel()` và `sendAddress()` là `protected`, chỉ `MessageRouter` (friend) gọi được. Command so sánh bằng `sameAddress`, hỏi có gửi tới được không bằng `sendable()`, log bằng `info()`; test cũng chỉ dùng API công khai.
- **C8.** Giữ kiểu xuống dòng của file có sẵn; file mới LF; thụt lề tab; comment tiếng Anh.

## 4. Thiết kế chi tiết (trạng thái sau K6)

### 4.1 Thành phần

```mermaid
classDiagram
  class ICommand {
    <<interface>>
    +onStart(ctx, initial) int
    +onMessage(ctx, msg) int
  }
  class Context {
    +reply(rsp) bool
    +requestPeer() PeerPtr
    +sendRequest(req, to, ms) u64
    +sendNotify(msg, to) bool
  }
  class Worker {
    -mCmds : CmdId đến CommandSlot
    -mLedger : TxLedger
  }
  class CommandSlot {
    +cmd : unique_ptr ICommand
    +origin : RequestOrigin
  }
  class RequestOrigin {
    +from : PeerPtr
    +tid : u64
    +replyId : u16
    +replied : bool
  }
  class TxLedger {
    +sendRequest()
    +sendReply()
    +sendNotify()
  }
  class ISender {
    <<interface>>
    +send(to IPeer, msg) int
  }
  class MessageRouter {
    +registerCommand~T~(msgId)
    +onReceive()
    +send(to IPeer, msg) int
  }
  class IPeer {
    <<xem LLD module>>
  }
  Context --> Worker
  Worker o-- CommandSlot
  CommandSlot *-- RequestOrigin
  CommandSlot *-- ICommand
  RequestOrigin --> IPeer : shared_ptr hằng
  Worker *-- TxLedger
  TxLedger --> ISender
  MessageRouter ..|> ISender : RouterSender
  MessageRouter --> Worker : createFromRequest, deliverReply
```

| Layer | Làm | Không làm |
|---|---|---|
| `messaging` (`MessageRouter`) | Giải mã, tạo đối tượng peer của bên gửi, gọi handler, đổi `IPeer` thành (channel, địa chỉ) khi gửi | Không giữ nguồn gốc, không nhớ TID chiều nhận |
| `command` | Xử lý request, gọi `ctx.reply` | Không cất địa chỉ để trả lời, không đặt TID của reply |
| `worker` | Giữ nguồn gốc theo command, đóng TID, gửi qua `ISender`, giữ luật một lần | Không biết loại peer, không gọi hàm nào của `IPeer` |

### 4.2 Luồng: request đến → tạo command → `ctx.reply`

```mermaid
sequenceDiagram
  participant R as MessageRouter (thread nhận)
  participant Q as Hàng đợi worker
  participant W as Worker (thread worker)
  participant C as Command
  participant L as TxLedger
  participant S as RouterSender (thread worker)
  R->>R: onReceive: giải mã, kind = Request, có handler
  R->>R: from = makePeer(loại của kênh, channel, fromAddr)
  R->>Q: createFromRequest(req, from), Event Start mang RequestOrigin
  Note over R,Q: hàng đợi đầy: Event bị hủy, PeerPtr được giải phóng
  W->>Q: lấy batch
  W->>W: dispatchStart: dựng command, chuyển origin vào CommandSlot
  W->>C: onStart(ctx, req)
  C->>W: ctx.reply(rsp)
  W->>W: kiểm thread, kind, origin, mã reply, replied
  W->>L: sendReply(sender, rsp, *origin.from, origin.tid)
  L->>S: send(to, rsp)
  S-->>L: >= 0
  L-->>W: true
  W->>W: origin.replied = true
  C-->>W: CMD_STOP
  W->>W: stopCommand: cancelAll, commandStopped, erase slot (nhả PeerPtr)
```

### 4.3 Dữ liệu nguồn gốc (`platform/worker/Event.h`)

```cpp
namespace CCWorker {
	// Where the message that created a command came from. Owned by the command's slot.
	struct RequestOrigin {
		CCPeer::PeerPtr from;                  // null: the command was not created from a received message
		uint64_t        tid = 0;               // TID of that message; 0 is a legal value from the network
		uint16_t        replyId = 0;           // the only MsgID reply() accepts; 0: no reply expected
		bool            replied = false;       // set once a reply was handed to the sender successfully
	};

	enum class EventType { Start, Message, Reply, JobResult };

	struct Event {
		EventType                            type = EventType::Message;
		CCCommand::CmdId                     cmd = 0;
		std::unique_ptr<CCMessage::IMessage> msg;      // Start (initial, may be null) / Message / Reply
		RequestOrigin                        origin;   // Start only
		CommandFactory                       factory;  // Start
		uint64_t                             tid = 0;  // Reply
		uint64_t                             jobId = 0;
		std::unique_ptr<JobResult>           result;
	};
}
```
`Event::peer` bị xóa. Không dùng `tid == 0` làm dấu hiệu "không có nguồn": dùng `from != null`.

Trong `worker.h`:
```cpp
struct CommandSlot {
	std::unique_ptr<CCCommand::ICommand> cmd;
	RequestOrigin                        origin;
};
std::unordered_map<CCCommand::CmdId, CommandSlot> mCmds;   // worker thread only
```

| Lúc | Việc |
|---|---|
| Ghi | `dispatchStart`, trước `onStart` |
| Đọc | `reply`, `requestPeer` |
| Sửa | `reply` đặt `replied` |
| Xóa khi command dừng | `stopCommand`: `erase` slot, origin bị hủy trước destructor của command |
| Xóa khi dừng hệ thống | `destroyAllCommands`: cùng cách; `onShutdown` đã chạy trước đó nên **`reply` trong `onShutdown` vẫn được** (sender còn, vì `MessageRouter::Close` chạy sau `Shutdown`) |
| Command không dựng được | factory ném, id trùng, hết bộ nhớ: origin nằm lại trong `Event`, hủy cùng batch |
| Event bị bỏ | hàng đợi đầy (`post`), `dropEvents`: hủy cùng `Event` |

Event `Start` còn trong hàng đợi lúc dừng hệ thống bị bỏ: request đó không được trả lời (như hiện nay).

### 4.4 `Context` (`platform/worker/Context.h`)

`Context.h` thêm `#include "../peermgmt/IPeer.h"`. Khai báo đầy đủ:

```cpp
class Context {
	public:
		Context(Worker& worker, CCCommand::CmdId id);
		Context(const Context&) = delete;
		Context& operator=(const Context&) = delete;

		CCCommand::CommandRef self() const;
		uint64_t startTimer (uint64_t ms);          // unchanged
		void     cancelTimer(uint64_t timerId);     // unchanged

		// Sends req to `to` and arms one ReplyTimeout. Returns the tid, or 0 if called off the
		// worker thread, req is not a request, `to` is null, there is no sender, the tid table
		// is full, or the send fails.
		uint64_t sendRequest(std::unique_ptr<CCMessage::IIPBaseMessage> req,
		                     const CCPeer::PeerPtr& to, uint64_t timeoutMs);
		// Sends rsp to where the request that created this command came from, with that
		// request's TID. rsp's MsgID must be (request & 0x0FFF) | 0x2000. false if called off the
		// worker thread, rsp is null or not a reply, this command was not created from a request,
		// the MsgID does not answer that request, it already replied, there is no sender,
		// or the send fails (a failed send may be retried). May be called from any callback,
		// including onJobResult, onTimeout and onShutdown.
		bool     reply(std::unique_ptr<CCMessage::IIPBaseMessage> rsp);
		// Sender of the message that created this command (peerId() is 0); null if the command
		// was not created from a received message, or off the worker thread.
		CCPeer::PeerPtr requestPeer() const;
		// Sends one notify (0x3xxx) once; no answer is expected and no state is kept.
		// false if off the worker thread, msg is null or not a notify, `to` is null, there is
		// no sender, or the send fails. The message is sent with TID 0.
		bool     sendNotify(std::unique_ptr<CCMessage::IIPBaseMessage> msg, const CCPeer::PeerPtr& to);

		uint64_t runBlocking(BlockingFn fn, uint64_t timeoutMs);   // unchanged

	private:
		Worker&          mWorker;
		CCCommand::CmdId mId;
};
```
Bỏ: `sendReply(rsp, to, tid)`. Mỗi hàm mới chỉ chuyển xuống `Worker` kèm `mId`, như các hàm hiện có.

Gọi sai:

| Gọi | Kết quả | Log |
|---|---|---|
| Ngoài thread worker | `false` / null / 0 | ERROR |
| `reply` với bản tin null hoặc không phải reply | `false` | ERROR |
| `reply` từ command tạo bằng `create<T>` / `createIn<T>` | `false` | ERROR |
| `reply` từ command tạo từ notify | `false` | ERROR |
| `reply` với mã không khớp request (P9) | `false`, không gửi, `replied` giữ `false` | ERROR, kèm mã request và mã reply |
| `reply` lần hai sau lần gửi được | `false` | ERROR |
| Gửi thất bại | `false`, `replied` giữ `false` | không log thêm ở worker |
| `sender.send` ném exception | exception đi lên callback (`guarded` dừng command), `replied` giữ `false` | theo `guarded` |
| `sendRequest` / `sendNotify` với `to` null | 0 / `false` | ERROR |

#### 4.4.1 `sendNotify` (P1)

```cpp
bool Context::sendNotify(std::unique_ptr<CCMessage::IIPBaseMessage> msg, const CCPeer::PeerPtr& to);
bool Worker::sendNotify (std::unique_ptr<CCMessage::IIPBaseMessage> msg, const CCPeer::PeerPtr& to);
bool TxLedger::sendNotify(ISender& sender, CCMessage::IIPBaseMessage& msg, const CCPeer::IPeer& to);
```
```
Worker::sendNotify(msg, to):
    nếu tCurrentWorker != this           -> ERROR, false
    nếu !msg hoặc kind != Notify         -> ERROR, false
    nếu !to                              -> ERROR, false
    sender = GetSender(); nếu null       -> ERROR, false
    return mLedger.sendNotify(*sender, *msg, *to)     // msg.setTID(0); return sender.send(to, msg) >= 0
```
- **Lỗi trả về:** chỉ `true`/`false`, không mã lỗi. Gửi thất bại (kênh không còn, địa chỉ không gửi được, mã hóa quá dài, `send` lỗi) trả `false`, worker không log thêm. `send` ném thì exception đi lên callback như `sendRequest`.
- **TID:** luôn 0, kể cả khi bên gọi đã đặt khác.
- **Trạng thái:** không có. Không timer, không `TidTable`, không gửi lại, không cần `msg` đến từ request.
- Gọi được từ mọi callback, gồm `onShutdown`.
- `msg` bị tiêu thụ ở mỗi lần gọi: gửi cho nhiều peer thì tạo bản tin mới cho từng peer.
- **Một lần gọi gửi cho đúng một peer.** Một callback gửi tới tối đa 256 peer có thể vượt mục tiêu 1 ms của `DESIGN-worker-event.md` §7; việc chia lô qua nhiều lượt (ví dụ `startTimer(0)`) do command gọi quyết định, LLD firmware lo. Worker không xếp hàng, không chia lô.

### 4.5 `Worker` (`worker.h`, `worker.cpp`)

Khai báo thêm, đổi:
```cpp
uint64_t sendRequest(CCCommand::CmdId cmd, std::unique_ptr<CCMessage::IIPBaseMessage> req,
                     const CCPeer::PeerPtr& to, uint64_t timeoutMs);
bool            reply      (CCCommand::CmdId cmd, std::unique_ptr<CCMessage::IIPBaseMessage> rsp);
CCPeer::PeerPtr requestPeer(CCCommand::CmdId cmd) const;
bool            sendNotify (std::unique_ptr<CCMessage::IIPBaseMessage> msg, const CCPeer::PeerPtr& to);   // 4.4.1
```

```
reply(cmd, rsp):
    nếu tCurrentWorker != this           -> ERROR, false
    nếu !rsp hoặc kind != Reply          -> ERROR, false
    it = mCmds.find(cmd); nếu hết        -> false
    o = it->second.origin
    nếu !o.from hoặc o.replyId == 0      -> ERROR "command is not serving a request", false
    nếu rsp->getMsgID() != o.replyId     -> ERROR "reply id does not match the request", false
    nếu o.replied                        -> ERROR "request already replied", false
    sender = GetSender(); nếu null       -> ERROR, false
    nếu !mLedger.sendReply(*sender, *rsp, *o.from, o.tid) -> false
    o.replied = true; true
```
Tham chiếu `o` còn hợp lệ qua `send` nhờ C4.

`dispatchStart`: thay đoạn `emplace` hiện tại (`worker.cpp:274-285`):
```cpp
CCCommand::ICommand& ref = *cmd;
decltype(mCmds)::iterator it;
try {
	// Inserts an empty slot first: if this throws, cmd is still owned here and destroyed once.
	it = mCmds.try_emplace(ev.cmd).first;
} catch (...) {
	LogPrint(ERROR_LOG, "worker %u: cannot register command %llu, dropped", ...);
	cmd.reset();
	subLoad();
	return;
}
it->second.cmd    = std::move(cmd);          // noexcept
it->second.origin = std::move(ev.origin);    // noexcept
```

Mọi chỗ đang dùng `->second` hoặc `*c.second` của `mCmds` đổi thành `.cmd`: `shutdownCommands`, `destroyAllCommands`, `dispatch`, `dispatchReply`, `dispatchJobResult`, `dispatchTimers` (ba nhánh), `stopCommand`. Hai đường dừng có thứ tự khác nhau: `stopCommand` lấy `cmd` ra, `erase`, `subLoad`, rồi hủy command; `destroyAllCommands` lấy `cmd` ra, `erase`, hủy command **trước**, rồi mới `subLoad` (thứ tự có từ trước K5).

`sendRequest` với `to` null thì log ERROR và trả 0. Comment ở `WorkerManagement::create()` ghi: command cần trả lời phải tạo bằng `createFromRequest()`.

`dispatchReply` và `invoke` gọi `onMessage(ctx, *ev.msg)`.

### 4.6 `ICommand` và `CommandTypes.h`

```cpp
virtual int onMessage(CCWorker::Context& ctx, const CCMessage::IMessage& msg) = 0;
```
Áp dụng cho cả ba đường vào `onMessage`: reply của `sendRequest`, `sendMessage` nội bộ, `post`. Các callback khác (`onStart`, `onTimeout`, `onReplyTimeout`, `onJobResult`, `onJobTimeout`, `onShutdown`) giữ nguyên chữ ký. Sửa comment của `onShutdown`: "may send (sendRequest, sendNotify) and reply".

`CommandTypes.h` còn `CMD_CONTINUE`, `CMD_STOP`, `CmdId`, `CommandRef`. Xóa `struct Peer`. `ICommand.h` không include `peermgmt`; command nào cất peer thì tự include `../peermgmt/IPeer.h`.

### 4.7 `ISender`, `TxLedger`, `WorkerManagement`

```cpp
// ISender.h (includes ../peermgmt/IPeer.h instead of CommandTypes.h)
virtual int send(const CCPeer::IPeer& to, const CCMessage::IIPBaseMessage& msg) = 0;

// TxLedger.h
uint64_t sendRequest(CCCommand::CmdId cmd, ISender& sender, CCMessage::IIPBaseMessage& req,
                     const CCPeer::IPeer& to, uint64_t timeoutMs, bool awaitReply);
bool     sendReply (ISender& sender, CCMessage::IIPBaseMessage& rsp, const CCPeer::IPeer& to, uint64_t tid);
bool     sendNotify(ISender& sender, CCMessage::IIPBaseMessage& msg, const CCPeer::IPeer& to);
         // setTID(0), send, no state (the ledger owns every send of the worker), see 4.4.1
```
`TidTable` không đổi.

**Đường lấy địa chỉ gửi (P8).** `worker`, `TxLedger`, `ISender` chỉ chuyển `const IPeer&`, không đọc gì trong đó. `RouterSender::send` (lớp trong namespace ẩn của `MessageRouter.cpp`, **không** phải friend) gọi `MessageRouter::send(to, msg)`; chỉ hàm thành viên này (friend của `IPeer`) gọi `to.channel()` và `to.sendAddress()`. Khai báo cần có trong `IPeer.h` (LLD module giữ file):
```cpp
namespace CCMessaging { class MessageRouter; }          // forward declaration, no include
class IPeer {
	public:
		/* peerId, type, info, sameAddress, withPeerId */
		bool             sendable() const;      // sendAddress() != 0; takes no lock
	protected:
		uint32_t         channel() const;
		virtual uint64_t sendAddress() const = 0;
	private:
		friend class CCMessaging::MessageRouter;
};
```
Lớp dẫn xuất khai `sendAddress` cũng `protected`. Sender giả trong test không đọc được địa chỉ; nó giữ bản sao `to.withPeerId(to.peerId())` và so bằng `sameAddress` (T9).

```cpp
// worker.h, class WorkerManagement
// Builds T from copies of args... like create(), with req as the initial message, and records
// `from` and req's TID as the command's origin, so Context::reply works. A null req returns an
// invalid ref. A null from creates the command without an origin (reply returns false).
template <class T, class... Args>
static CCCommand::CommandRef createFromRequest(std::unique_ptr<CCMessage::IIPBaseMessage> req,
                                               CCPeer::PeerPtr from, Args&&... args);
static bool deliverReply(CCCommand::CommandRef ref, uint64_t tid, std::unique_ptr<CCMessage::IMessage> msg);
static bool sendMessage (CCCommand::CommandRef ref, std::unique_ptr<CCMessage::IMessage> msg);

// private
static CCCommand::CommandRef startCommand(CommandFactory factory,
                                          std::unique_ptr<CCMessage::IMessage> initial,
                                          const std::string* group = nullptr,
                                          RequestOrigin origin = {});

template <class T, class... Args>
CCCommand::CommandRef WorkerManagement::createFromRequest(
		std::unique_ptr<CCMessage::IIPBaseMessage> req, CCPeer::PeerPtr from, Args&&... args) {
	if (!req) return CCCommand::CommandRef{};
	RequestOrigin origin;
	origin.tid          = req->getTID();
	if (CCMessage::msgKindOf(req->getMsgID()) == CCMessage::MsgKind::Request)
		origin.replyId  = static_cast<uint16_t>((req->getMsgID() & MSG_BASE_MSK) | MSG_BASE_REPLY_MSK);
	origin.from         = std::move(from);
	return startCommand(makeFactory<T>(std::forward<Args>(args)...), std::move(req),
	                    nullptr, std::move(origin));
}
```
Chưa có biến thể theo nhóm worker (chưa ai cần).

### 4.8 `MessageRouter` (Long)

```cpp
class IChannel {
	public:
		virtual ~IChannel() = default;
		virtual CCPeer::PeerType peerType() const = 0;   // which IPeer class the router builds
		virtual int sendBytes(const uint8_t* buf, int len, uint64_t addr) = 0;
};

using RequestHandler = std::function<void(std::unique_ptr<CCMessage::IMessage>, CCPeer::PeerPtr)>;
static CCPeer::PeerPtr udpPeer (uint32_t channel, const char* ip, uint16_t port);  // null if ip is null or invalid
static CCPeer::PeerPtr fifoPeer(uint32_t channel, const std::string& path);        // null if path is empty
static int send(const CCPeer::IPeer& to, const CCMessage::IIPBaseMessage& msg);

template <class T>
static bool registerCommand(uint16_t msgId) {
	static_assert(std::is_default_constructible<T>::value, "T must be default constructible");
	return registerHandler(msgId, [](std::unique_ptr<CCMessage::IMessage> msg, CCPeer::PeerPtr from) {
		auto* raw = dynamic_cast<CCMessage::IIPBaseMessage*>(msg.get());
		if (raw == nullptr) return;
		msg.release();
		CCWorker::WorkerManagement::createFromRequest<T>(
			std::unique_ptr<CCMessage::IIPBaseMessage>(raw), std::move(from));
	});
}
```

- `peerType()` là thuần ảo ngay từ K4 (Dũng chốt): mặc định ngầm "Udp" sẽ làm một kênh FIFO tự viết bị dựng sai lớp mà không ai biết. Bảy kênh giả trong test thêm một dòng.
- `EndpointChannel::peerType()` suy từ `IEndpoint::kind()` ("udp", "fifo"). `openEndpoint` kiểm kind trước khi đăng ký kênh: kind lạ thì log ERROR, trả 0.
- `State::channels` giữ `{ shared_ptr<IChannel>, PeerType }`; `addChannel` gọi `peerType()` một lần, ngoài khóa. `onReceive` chép `PeerType` trong khối khóa đầu tiên, không gọi hàm ảo khi đang giữ khóa và không giữ thêm `shared_ptr` của kênh trên thread nhận.
- `onReceive`: nhánh `Reply` không tạo peer (`deliverReply(*owner, tid, std::move(msg))`). Nhánh `Request`/`Notify`: kiểm handler trước, rồi mới `makePeer`. `bad_alloc` khi tạo peer rơi vào khối `catch` sẵn có (gói bị bỏ, đếm `droppedException`).
- `send` (hàm thành viên duy nhất đọc địa chỉ, P8): tra kênh theo `to.channel()` như cũ; `uint64_t addr = to.sendAddress();` gọi **ngoài** khóa router (FIFO lấy khóa của `transport`); `addr == 0` thì trả `-1`.
- `send` so loại của peer (`to.type()`, gọi ngoài khóa) với loại kênh đã lưu. Sai loại, hoặc địa chỉ không gửi được (`addr == 0`), thì trả `-1` và đếm `RouterStats::droppedNotSendable`. Sai loại còn ghi WARN giới hạn tần suất, ghi **ngoài khóa** router (lỗi cấu hình của app, không phải dữ liệu mạng).
- `makePeer` là hàm nội bộ của `MessageRouter.cpp`:
  ```cpp
  // Throws std::bad_alloc only. Null is never returned for a known type.
  CCPeer::PeerPtr makePeer(CCPeer::PeerType type, uint32_t channel, uint64_t addr);
  ```
  Udp: tách `addr` bằng hàm trong `transport/PeerAddress.h`, dựng `UdpPeer`, `setAddress`, `setPort`. Fifo: dựng `FifoPeer`, `setAddress(addr)`; `addr` bằng 0 hoặc lạ thì peer không gửi tới được (`sendable()` bằng `false`), không null. Không có `setPath` (X4). Constructor cụ thể theo `LLD-peermgmt-module.md`; yêu cầu với LLD đó ở mục 11.3.

### 4.9 Dạng tạm ở K5

K5 đổi hành vi, chưa đổi kiểu:

| Chỗ | Dạng ở K5 | K6 đổi thành |
|---|---|---|
| `RequestOrigin` | `{ bool present; CCCommand::Peer from; uint64_t tid; uint16_t replyId; bool replied; }` | `from` là `PeerPtr`, bỏ `present` |
| `Event` | thêm `origin`, **giữ** `peer` cho Message/Reply | bỏ `peer` |
| `createFromRequest` | `(req, CCCommand::Peer from, args...)`, luôn đặt `present = true` | `PeerPtr` |
| `Worker::reply` | điều kiện `!o.present \|\| o.replyId == 0`, kiểm mã reply (P9) như 4.5; gọi `sendReply(*sender, *rsp, o.from, o.tid)` | như 4.5 |
| `Context::sendNotify` | `(msg, const CCCommand::Peer& to)`; `to.channel == 0` thì `false` | `PeerPtr` |
| `requestPeer` | chưa có | thêm |
| `registerCommand<T>` | `is_default_constructible`, gọi `createFromRequest<T>(…, from)` | đổi kiểu |

### 4.10 Bảo đảm vòng đời (Tú đã kiểm ở mức thiết kế)

| # | Bảo đảm | Vì sao đúng | Ca test |
|---|---|---|---|
| B1 | Nguồn gốc nằm trong mục của `mCmds`, được dọn ở `stopCommand` và `destroyAllCommands`, không có đường rò | Xóa mục là hủy `RequestOrigin` (4.3, 4.5) | `request_origin_freed_with_command`, nhánh dừng, ném, `Shutdown` |
| B2 | Event `Start` bị rơi (hàng đợi đầy) được hủy **ngoài** khóa hàng đợi | `Worker::post` không move `ev` khi từ chối; `ev` là tham số, bị hủy sau khối khóa (`worker.cpp:66-103`). Event bị bỏ lúc dừng cũng được hủy ngoài khóa (`worker.cpp:178-184`) | Cùng ca, nhánh hàng đợi đầy: deleter của `PeerPtr` gọi `WorkerManagement::getStats()` (lấy khóa hàng đợi); nếu hủy trong khóa thì ca treo |
| B3 | `reply` trong `onShutdown` chạy được | `shutdownCommands` chạy trước `destroyAllCommands`; sender còn tới `MessageRouter::Close` | `ctx_reply_late_and_in_shutdown` |
| B4 | Peer bị xóa khỏi danh sách khi command còn cầm thì vẫn an toàn | `shared_ptr` tới đối tượng không đổi sau khi chia sẻ; danh sách chỉ nhả bản của nó | `ctx_reply_after_peer_removed` |

## 5. Bảng chuyển đổi

### 5.1 Theo thư mục

| Thư mục | Nơi dùng | Kiểu (mục 5.2) | Ai | Commit |
|---|---|---|---|---|
| `platform/command` | 15 responder thiết bị | T1 | Hưng | K5 |
| | `DeviceResponderBase` | T2 (K5), T4 (K6) | Hưng | K5, K6 |
| | `SampleResponderCommand`, `PerfQueryCommand` | T3 (K5), T4 (K6) | Hưng | K5, K6 |
| | `PerfPollCommand`, `SetGpioCommand`, `ReadFlashIdCommand`, `SampleRequestCommand`, `SamplePeriodicRequestCommand` | T4, T5 | Hưng | K6 |
| | `SampleCommand` | T4 | Hưng | K6 |
| | `HeartbeatCommand` (vị trí sau K4) | T4, T5 | Hưng | K6 |
| | `ICommand.h`, `CommandTypes.h` | mục 4.6 | Hưng | K6 |
| `platform/worker` | `Context`, `Event`, `worker` | mục 4 | Hưng | K5, K6 |
| | `TxLedger` | mục 4.7 | Hưng | K5 (`sendNotify`), K6 |
| | `ISender` | mục 4.7 | Hưng | K6 |
| `platform/messaging` | `MessageRouter.h` `registerCommand` | T1 | Long | K5 |
| | `MessageRouter.h/.cpp`, `PeerMessages.cpp` | mục 4.8 | Long | K6 |
| `client` | `udpPeer`, biến `to` | T6 | Long | K6 |
| `server` | không dùng `Peer` | | | |
| `tests` | mục 8 | T7 đến T11 | Vân | K5, K6 |

### 5.2 Mẫu trước → sau

**T1. Responder dẫn xuất: bỏ constructor nhận `Peer` (K5)**
```cpp
// trước
explicit SetGpioResponderCommand(Peer from);
SetGpioResponderCommand::SetGpioResponderCommand(Peer from) : DeviceResponderBase(from, kRequestId, kReadCommand) {}
// sau
SetGpioResponderCommand();
SetGpioResponderCommand::SetGpioResponderCommand() : DeviceResponderBase(kRequestId, kReadCommand) {}
```

**T2. `DeviceResponderBase` (K5)**
```cpp
// trước
DeviceResponderBase(Peer from, uint16_t requestId, bool readCommand);
Peer mFrom;
bool ok = ctx.sendReply(std::move(rsp), mFrom, req->getTID());
// sau
DeviceResponderBase(uint16_t requestId, bool readCommand);
bool ok = ctx.reply(std::move(rsp));          // mFrom removed
```

**T3. Responder độc lập (K5, thêm dòng log ở K6)**
```cpp
// trước
explicit SampleResponderCommand(Peer from);
printf("... from channel %u addr %llx\n", ..., mFrom.channel, mFrom.addr);
bool ok = ctx.sendReply(std::move(rsp), mFrom, req->getTID());
// K5: constructor mặc định (bỏ khai báo), bỏ mFrom, bỏ phần "from"
bool ok = ctx.reply(std::move(rsp));
// K6
const CCPeer::PeerPtr from = ctx.requestPeer();
printf("[server] got request: msgid 0x%x, tid %llx, from %s\n", ..., from ? from->info().c_str() : "-");
```
`PerfQueryCommand`: bỏ `PerfQueryCommand(Peer)` và `mFrom`; `if (!ctx.reply(std::move(rsp))) logNotSent(bytes);`.

**T4. Tham số `from` không dùng (K6)**
```cpp
// trước
int onMessage(CCWorker::Context& ctx, const CCMessage::IMessage& msg, const Peer& from) override;
// sau
int onMessage(CCWorker::Context& ctx, const CCMessage::IMessage& msg) override;
```

**T5. Command chủ động gửi (K6)**
```cpp
// trước
SetGpioCommand(Peer to, uint8_t index, CCMessage::GpioTiming timing, ResultCallback onResult, uint64_t timeoutMs = ...);
Peer mTo;
// sau
SetGpioCommand(CCPeer::PeerPtr to, uint8_t index, CCMessage::GpioTiming timing, ResultCallback onResult, uint64_t timeoutMs = ...);
CCPeer::PeerPtr mTo;                         // : mTo(std::move(to))
```
Lời gọi `ctx.sendRequest(std::move(req), mTo, ...)` giữ nguyên. `mTo` null thì `sendRequest` trả 0 và command đi theo nhánh gửi lỗi sẵn có; không thêm kiểm tra trong command.

**T6. App (K6)**
```cpp
// trước
CCCommand::Peer to = CCMessaging::MessageRouter::udpPeer(channel, "127.0.0.1", 3388);
void startPerfPoll(const char* iniPath, const CCCommand::Peer& to);
// sau
const CCPeer::PeerPtr to = CCMessaging::MessageRouter::udpPeer(channel, "127.0.0.1", 3388);
void startPerfPoll(const char* iniPath, const CCPeer::PeerPtr& to);
```
IP là hằng hợp lệ nên không thêm nhánh lỗi. `create<...>(nullptr, to, ...)` không đổi (factory chép `shared_ptr`).

**T7. Handler thô trong test (K6): `device_sim.h`, `router_test`, `router_exception_test`, `worker_shutdown_test`**
```cpp
// trước
[](std::unique_ptr<CCMessage::IMessage>, CCCommand::Peer) {...}
MessageRouter::send(from, reply);
// sau
[](std::unique_ptr<CCMessage::IMessage>, CCPeer::PeerPtr) {...}
MessageRouter::send(*from, reply);
```

**T8. Hook `onMessage` (K6)**
```cpp
// trước
probe->msgHook = [](CCWorker::Context&, const CCMessage::IMessage&, const CCCommand::Peer&) {...};
// sau
probe->msgHook = [](CCWorker::Context&, const CCMessage::IMessage&) {...};
```

**T9. Sender giả (K6)**: chỉ nhận `const IPeer&` và không đọc được địa chỉ (P8).
```cpp
struct Sent { CCPeer::PeerPtr to; uint16_t id; uint64_t tid; };
int send(const CCPeer::IPeer& to, const CCMessage::IIPBaseMessage& msg) override {
	...
	sent.push_back(Sent{to.withPeerId(to.peerId()), msg.getMsgID(), msg.getTID()});
}
// check
CHECK(sent[0].to->sameAddress(*testPeer(1, 77)));
```
`OomSender` trong `ledger_oom_main.cpp` trả 0 mà không chép (chép là một lần cấp phát, làm lệch số đếm).

**T10. Địa chỉ viết tay và `{}` (K6)**. Thêm vào `test_helpers.h`:
```cpp
// A peer for fake senders and fake channels; no endpoint is needed.
inline CCPeer::PeerPtr testPeer(uint32_t channel = 1, uint16_t port = 77) {
	return CCMessaging::MessageRouter::udpPeer(channel, "127.0.0.1", port);
}
// trước                                                   // sau
ctx.sendRequest(std::move(m), {}, 1000);                   ctx.sendRequest(std::move(m), testPeer(), 1000);
ctx.sendRequest(std::move(m), CCCommand::Peer{ch, 1}, t);  ctx.sendRequest(std::move(m), testPeer(ch, 1), t);
CHECK(MessageRouter::send(CCCommand::Peer{ch, 1}, msg) >= 0);   CHECK(MessageRouter::send(*testPeer(ch, 1), msg) >= 0);
```
**Chú ý:** `{}` vẫn **biên dịch được** (thành `PeerPtr` null) và lúc chạy `sendRequest` trả 0. Trình biên dịch không chỉ ra các chỗ này; phải soát bằng grep `sendRequest\(.*\{\}`.

**T11. Test trả lời từ command (K5)**: `ctx.reply` chỉ chạy với command tạo từ request.
```cpp
// trước
CCWorker::WorkerManagement::create<ProbeCmd>(nullptr, probe, CMD_CONTINUE, CMD_CONTINUE);
... ctx.sendReply(std::make_unique<TestIpMsg>(0x2002), {}, 7) ...
// sau (K5; K6 đổi peer thành testPeer())
CCWorker::WorkerManagement::createFromRequest<ProbeCmd>(
	std::make_unique<TestIpMsg>(0x1002, 7), CCCommand::Peer{1, 1}, probe, CMD_CONTINUE, CMD_CONTINUE);
... ctx.reply(std::make_unique<TestIpMsg>(0x2002)) ...
```

**T12. `deliverReply` (K6)**: bỏ đối số `{}` cuối; `sendMessage` không đổi ở nơi gọi (đang dùng giá trị mặc định).

## 6. File theo commit

### K5 — nguồn gốc trong worker, `ctx.reply`, `ctx.sendNotify` (48 file)

| Ai | Số | File |
|---|---|---|
| Hưng, `platform/worker` | 7 | `Context.h`, `Context.cpp`, `Event.h`, `worker.h`, `worker.cpp`, `TxLedger.h`, `TxLedger.cpp` |
| Hưng, `platform/command` | 36 | `.h` và `.cpp` của `DeviceResponderBase`, `SampleResponderCommand`, `PerfQueryCommand` và 15 responder: `SetGpio`, `SaveGpio`, `ReadGpio`, `ClearGpio`, `GpioReload`, `ManualTestGpio`, `ManualGpioMask`, `ResetSystem`, `SetGpioCmd`, `ReadFlashId`, `ReadRdac`, `ReadMax2871`, `DacSetFreq`, `Dac61416Set`, `Adl4355Set` (mỗi tên kèm hậu tố `ResponderCommand`) |
| Long, `platform/messaging` | 1 | `MessageRouter.h` |
| Vân, `tests` | 4 | `router_test.cpp`, `worker_tx_test.cpp`, `worker_shutdown_test.cpp`, `ctx_reply_test.cpp` (mới, tên [GIẢ ĐỊNH]) |

### K6 — `CCCommand::Peer` → `PeerPtr`, bỏ `from`, xóa `struct Peer` (61 file)

| Ai | Số | File |
|---|---|---|
| Hưng, `platform/worker` | 8 | `Context.h`, `Context.cpp`, `Event.h`, `ISender.h`, `TxLedger.h`, `TxLedger.cpp`, `worker.h`, `worker.cpp` |
| Hưng, `platform/command` | 22 | `CommandTypes.h`, `ICommand.h`; `.h` và `.cpp` của `DeviceResponderBase`, `SampleResponderCommand`, `PerfQueryCommand`, `PerfPollCommand`, `SetGpioCommand`, `ReadFlashIdCommand`, `SampleRequestCommand`, `SamplePeriodicRequestCommand`, `SampleCommand`, `HeartbeatCommand` |
| Long, `platform/messaging` | 3 | `MessageRouter.h`, `MessageRouter.cpp` (xóa chỗ nối `peerOf` của K4), `PeerMessages.cpp` (handler heartbeat nhận `PeerPtr`) |
| Long, app | 2 | `client/client.cpp`, `m2m/client.cpp` (app `m2m` đã bỏ khỏi dự án này) |
| `platform/peermgmt`, `platform/message` | 3 | `UdpPeer.h`, `UdpPeer.cpp`, `GetDeviceInfoReply.cpp` |
| Vân, `tests` | 23 | `test_helpers.h`, `device_sim.h`, `ledger_oom_main.cpp`, `router_test.cpp`, `router_exception_test.cpp`, `worker_test.cpp`, `worker_tx_test.cpp`, `worker_ledger_test.cpp`, `worker_shutdown_test.cpp`, `worker_job_test.cpp`, `worker_limits_test.cpp`, `worker_monitor_test.cpp`, `worker_reentry_test.cpp`, `worker_timer_test.cpp`, `stress_test.cpp`, `device_cmd_test.cpp`, `device_hw_test.cpp`, `perf_poll_test.cpp`, `ctx_reply_test.cpp`, `peer_heartbeat_test.cpp` (test của K4, chạm chỗ nối), `peer_feature_test.cpp`, `peer_address_test.cpp`, `worker_stop_test.cpp` (test đã có trước K6) |

15 responder dẫn xuất không sửa ở K6. K4 đã để `HeartbeatCommand` giữ cả `PeerPtr mTo` và `Peer mWire` (LLD module 4.9); K6 bỏ `wire`, `mWire` và tham số `from`. K6 cũng sửa comment nhóm A4 còn nói `emplace` trong `ledger_oom_main.cpp` (dòng 33 và 718) thành `try_emplace` (W2).

## 7. Thứ tự làm và cách ba người không đè nhau

Điều kiện: K4 đã commit, cây làm việc sạch. Không chạy K5, K6 song song với việc khác sửa các file trên.

```mermaid
flowchart LR
  K4["K4 đã commit"] --> H5["K5: Hưng sửa worker rồi command"]
  H5 --> L5["Long: MessageRouter.h"]
  H5 --> V5["Vân: ba test cũ và ctx_reply_test"]
  L5 --> C5["Build, plain, asan, tsan, apps-check<br/>Tú và Dũng đọc diff, Quân commit K5"]
  V5 --> C5
  C5 --> H6["K6: Hưng đổi header chung"]
  H6 --> L6["Long: messaging, app"]
  H6 --> V6["Vân: tests"]
  L6 --> C6["Build, kiểm như trên, Quân commit K6"]
  V6 --> C6
```

- Mỗi người chỉ sửa file ở bảng mục 6; không `git add`, không commit (Quân gom một commit).
- Chữ ký ở mục 4 là hợp đồng: Long và Vân viết theo tài liệu này, không chờ Hưng xong hết.
- Cây ở giữa commit không biên dịch được. Hưng tự kiểm phần của mình trước vì `worker`, `command` không phụ thuộc `messaging`:
  `wsl -e bash -lc 'cd /mnt/c/Works/nemgmt && for f in platform/worker/*.cpp platform/command/*.cpp; do g++ -std=c++17 -pthread -fsyntax-only $f || exit 1; done'`
- Build cả bộ chỉ khi cả ba đã xong; không hai người build cùng cấu hình cùng lúc trên một checkout.
- Đổi chữ ký ngoài mục 4 thì báo Quân trước để hai người kia sửa theo.
- Mỗi commit phải qua: `make -C tests plain` và các ca liên quan, `make -C tests test` (gồm `run_ledger_oom`), `apps-check`, `asan`, `tsan` (5 lần). Không commit nào còn cả `sendReply` của `Context` lẫn `ctx.reply`.

## 8. Ảnh hưởng tới test sẵn có

| File | K5 | K6 |
|---|---|---|
| `test_helpers.h` | | `msgHook`, `ProbeCmd::onMessage`, `FakeSender::Sent` (T8, T9), thêm `testPeer` |
| `worker_tx_test.cpp` | `send_request_off_thread_returns_zero`, `send_request_rejects_non_request`, `send_request_without_sender_returns_zero`: `sendReply` → `reply`. Ba ca này dùng `createFromRequest` (T11) để `false` đến từ đúng điều đang kiểm, không phải vì thiếu nguồn | T8, T10, T12 |
| `worker_shutdown_test.cpp` | `on_shutdown_can_send_reply`: T11; TID gửi ra vẫn là 7 | `NullChannel` đã có `peerType` từ K4; T7, T9 |
| `router_test.cpp` | `EchoResponder`: constructor mặc định, `ctx.reply`; bỏ `gEchoChannel`, `gEchoAddr` và các `CHECK` đi kèm | `fake_link_request_gets_one_reply`, `udp_request_reply_roundtrip`, `fifo_request_reply_roundtrip`: reply không còn `from`. Kiểm ở phía nhận request: `EchoResponder::onStart` so `ctx.requestPeer()->sameAddress(*peer mong đợi)` rồi ghi kết quả vào biến atomic (địa chỉ giả `0x1111` ứng với `udpPeer(ch, "0.0.0.0", 0x1111)`; FIFO: `fifoPeer(ch, pathA)`). Phía gửi chỉ kiểm reply tới với đúng TID. `udp_peer_packs_network_order_ip`: gửi qua `CaptureChannel` tới `udpPeer(ch, …)` và kiểm địa chỉ u64 nhận ở `sendBytes`; IP sai thì `nullptr`. `fifo_request_reply_roundtrip`: thay `toB.channel`, `toB.addr` bằng `type()` và `FifoPeer::path()`. Kiểm reply về đúng nơi gửi bằng `FakeChannel::mLastDest` (địa chỉ của `sendBytes` gần nhất), thay `gEchoAddr`. T7, T10 |
| `worker_ledger_test.cpp` | | `FakeSender::lastPeer` thành `PeerPtr` chép bằng `withPeerId` (T9), so bằng `sameAddress`; `Fixture::peer = testPeer(1, 77)`; gọi ledger với `*peer` |
| `ledger_oom_main.cpp` | Không đổi mã; soát bằng cách chạy: `dispatchStart` đổi `emplace` thành `try_emplace`, `mCmds` đổi kiểu giá trị. Số lần cấp phát khi đăng ký command không tăng | Sửa comment nhóm A4 (`emplace` → `try_emplace`, W2). `OomSender`/`FakeSender::send` đổi chữ ký. Hai `Peer peer{1, 77}` và hai `Peer{}` thay bằng một `PeerPtr` **tạo trước khi bật bộ tiêm lỗi** (tạo trong callback sẽ cấp phát và làm lệch số đếm). `deliverReply` bỏ `{}`. `ScriptCmd::onMessage`: T4 |
| `worker_job_test`, `worker_limits_test`, `worker_monitor_test`, `worker_reentry_test`, `worker_timer_test`, `worker_test`, `stress_test` | | T8; `ThrowingSender` trong `worker_reentry_test`: T9 |
| `device_sim.h`, `router_exception_test.cpp` | | T7 |
| `device_cmd_test`, `device_hw_test`, `perf_poll_test` | | đổi kiểu biến `to`; `Peer{channelId, 1}` → `testPeer(channelId, 1)` |
| `perf_query_test.cpp` | | không phải sửa (truyền thẳng kết quả `udpPeer`) |
| `peer_feature_test.cpp`, `peer_address_test.cpp`, `worker_stop_test.cpp` | | sửa theo chữ ký của K6 |
| `peer_monitor_test.cpp` | | đã bị K4 xóa |
| `peer_heartbeat_test.cpp` | | test của K4: bỏ `peerOf`, `wire`; handler và `startHeartbeat` theo chữ ký `PeerPtr` (X3) |

Không ca cũ nào bị xóa ở K5, K6. Số ca chạy được sau mỗi commit không giảm.

## 9. Kế hoạch test

File `tests/ctx_reply_test.cpp` (mới), **6 ca**. Cả sáu ca **không biên dịch được với code cũ** (chưa có `reply`, `sendNotify`, `createFromRequest`), nên không có ca nào "đỏ lúc chạy".

| # HLD | Tên ca | Commit | Kịch bản | Kết quả mong đợi |
|---|---|---|---|---|
| 14 | `ctx_reply_goes_to_request_sender` | K5 | Một kênh giả ghi lại (địa chỉ, TID, MsgID). `onReceive` hai request cùng TID từ hai địa chỉ A và B; `registerCommand` một responder gọi `ctx.reply` | Đúng hai gói gửi ra, một tới A, một tới B, cùng TID |
| 15 | `ctx_reply_only_once_and_only_for_requests` | K5 | (a) request: `reply` hai lần; (b) `create<ProbeCmd>`; (c) `createFromRequest` với MsgID notify; (d) sender `fail = 1` lần đầu rồi `0`; (e) request 0x1002, `reply` mã 0x2005 rồi 0x2002 (P9) | (a) `true` rồi `false`, một gói; (b), (c) `false`, không gói; (d) `false` rồi `true`; (e) `false` không gói, rồi `true` một gói mã 0x2002 |
| 16 | `ctx_reply_late_and_in_shutdown` | K5 | Một command trả lời trong `onJobResult`, một trong `onTimeout`, một trong `onShutdown` khi `Shutdown()` | Cả ba `true`, TID đúng với request tạo ra từng command |
| 2 | `ctx_send_notify_checks_kind` | K5, sửa kiểu ở K6 | Gọi với notify (đã đặt TID 9) và peer hợp lệ; với reply; với `nullptr`; với peer rỗng (K5: `Peer{}`; K6: null); ngoài thread worker; sender lỗi | Chỉ lần đầu `true`, một gói tới đúng peer, **TID 0**; các lần khác `false`, không gói |
| mới (H10) | `ctx_reply_after_peer_removed` | K6 | `PeerMgmt::Init`; `heartbeatSeen(id, testPeer(..))` phải trả `Added`; lấy `peer = find(id)->peer` (đúng đối tượng danh sách giữ); `createFromRequest` với `peer` đó, giữ `weak_ptr` tới nó; bỏ mọi `shared_ptr` của test; `PeerMgmt::Reset()`; rồi cho command `reply` trong `onTimeout` | Sau `Reset` `weak` chưa hết hạn (command còn giữ); `reply` trả `true`, gói tới đúng địa chỉ; `weak` hết hạn sau khi command dừng. Asan sạch (W1) |
| 17 | `request_origin_freed_with_command` | K6 | Giữ `std::weak_ptr` của peer, bỏ `shared_ptr` của test. Bốn nhánh: `onStart` trả `CMD_STOP`; `onStart` ném; command còn sống rồi `Shutdown()`; `queueLimit = 1`, worker bị chặn ở cổng nên `createFromRequest` thất bại, deleter gọi `getStats()` (B2) | `weak.expired()` (hoặc deleter đã chạy) ở cả bốn nhánh, không treo |

Bổ sung trong `ctx_reply_test.cpp` ở K6 (cùng ca 15): `requestPeer()` khác null và `sameAddress` với peer đã truyền; command tạo bằng `create<T>` nhận null. Thêm `static_assert` kiểu phát hiện (SFINAE) rằng `channel()`, `sendAddress()` không gọi được từ ngoài (P8).

Yêu cầu asan, tsan (chạm luồng và vòng đời): chạy sau K5 và K6, TSan 5/5; asan phải bắt được rò `PeerPtr` hoặc dùng sau giải phóng trên đường dừng.
```
make -C tests run CFG=plain|asan|tsan T=ctx_reply_goes_to_request_sender
make -C tests run CFG=plain|asan|tsan T=ctx_reply_only_once_and_only_for_requests
make -C tests run CFG=plain|asan|tsan T=ctx_reply_late_and_in_shutdown
make -C tests run CFG=plain|asan|tsan T=ctx_send_notify_checks_kind
make -C tests run CFG=plain|asan|tsan T=request_origin_freed_with_command
make -C tests run CFG=plain|asan|tsan T=ctx_reply_after_peer_removed
```

## 10. Kiểm sau K6 bằng grep

| Lệnh | Mong đợi |
|---|---|
| `git grep -nE 'CCCommand::Peer\|struct Peer\b' -- platform server client tests` | rỗng |
| `git grep -nE '\bsendReply\(' -- platform/command platform/worker/Context.h tests` | chỉ còn `TxLedger::sendReply` trong `worker_ledger_test` |
| `git grep -nE '#include .*(transport\|messaging)/' -- platform/worker platform/command` | rỗng |
| `git grep -n 'peermgmt/' -- platform/worker` | chỉ `IPeer.h` |
| `git grep -n 'friend' -- platform/peermgmt/IPeer.h` | chỉ `MessageRouter` (việc chặn gọi địa chỉ do trình biên dịch lo) |
| `git grep -nE 'sendRequest\(.*\{\}' -- tests platform` | rỗng |

## 11. Giả định, câu hỏi, chỗ giáp ranh

### 11.1 [GIẢ ĐỊNH]
1. Mỗi request trả lời thành công tối đa một lần (HLD A8).
2. (đã chốt, không còn là giả định) `IChannel::peerType()` thuần ảo từ K4: Dũng chốt (mục 4.8).
3. `sendNotify` đặt TID 0 (H6).
4. `createFromRequest` với `from` null vẫn tạo command, chỉ không trả lời được.
5. Tên file test `ctx_reply_test.cpp`, hàm test `testPeer`.
6. Lỗi lập trình khi gọi `reply` log ERROR không giới hạn tần suất, như các lỗi gọi sai của `Context` hiện nay. Nếu một handler notify lỗi gọi `reply`, mỗi gói sinh một dòng log.

**Giới hạn phải xem lại trước khi mở cổng (W3):** dòng ERROR đó không giới hạn tần suất và bên ngoài kích được theo từng gói. Không thêm cơ chế ở đợt này.

### 11.2 [CẦN XÁC NHẬN]
- Có app nào ngoài repo đang dùng `libnemgmt.a` không (HLD mục 8)? K6 đổi API không tương thích.

### 11.3 Chỗ giáp ranh với `LLD-peermgmt-module.md`: đã khớp (X6)

| # | Yêu cầu | LLD module |
|---|---|---|
| 1 | `IPeer.h` chỉ include thư viện chuẩn; `PeerPtr` là `shared_ptr<const IPeer>`; `channel()`, `sendAddress()` `protected`, friend `MessageRouter` (P8) | 4.3 |
| 2 | `UdpPeer` giữ nguyên địa chỉ khi đi vòng, `setAddress("0.0.0.0")` được | 4.3 |
| 3 | K4 có `IChannel::peerType()`, `makePeer`, một hàm nối; bảy kênh giả thêm một dòng | 4.11 |
| 4 | `HeartbeatCommand` sau K4 giữ cả `PeerPtr` và `Peer` | 4.9 |
| 5 | Command `getdeviceinfo` viết theo chữ ký sau K6 | 4.10 |
| 6 | `IPeer::sendable()` công khai cho `RemotePeerMgmt` | 4.3 |
| 7 | Chỗ nối của K4 là hàm thành viên `MessageRouter::peerOf` | 4.11 |
| 8 | `setFwVersion` và `FwVersion.h` định nghĩa ở LLD module (P1) | 4.4, 4.8 |

### 11.4 `LLD-fw-update-v2-*.md`
Dùng đúng `reply`, `requestPeer`, `sendNotify`, `createFromRequest` ở mục 4.4 và 4.7, không định nghĩa lại. `requestPeer()` trả đối tượng có `peerId() == 0`. Mã reply phải theo luật P9. Notify đi với TID 0; gửi cho nhiều peer thì tạo một bản tin cho mỗi peer và tự chia lô (4.4.1).
