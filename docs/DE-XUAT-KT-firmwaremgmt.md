# Đề xuất kiến trúc hệ thống: module `platform/firmwaremgmt`

| | |
|---|---|
| Mã | KT-20261225-01 |
| Người viết | Dũng |
| Ngày | 25/12/2026 |
| Liên quan | QĐ-058 (kiến trúc), QĐ-059 (thiết kế theo layer), QĐ-057; `DE-XUAT-KT-fw-update.md`, `LLD-fw-update-step2.md` |
| Code nền | `main` tại `0b78f86` |
| Mức | M4 |
| Trạng thái | **Đã hiện thực** trên `main`: `15fc295`, `10f4bbd`, `825b3a1`. Lang duyệt thiết kế 25/12/2026 (QĐ-058, QĐ-060). Nội dung đã sửa cho khớp code; việc còn mở ở mục 7 |

Tài liệu này vừa là đề xuất vừa là LLD. "Hiện trạng" ở mục 1.1 là code trước khi tách (`0b78f86`).

## 1. Bối cảnh

### 1.1 Hiện trạng

```mermaid
flowchart LR
  R["MessageRouter<br/>6 handler FW_*"]
  subgraph W["Worker"]
    S["FwSessionCommand<br/>tạo lúc khởi động, sống suốt<br/>giữ trạng thái, luật, timer, job, reply"]
  end
  P["BlockingPool"]
  I["IFirmwareStore<br/>(platform/command)"]
  F["FileFirmwareStore<br/>(server/)"]
  C["FwControl<br/>cancel, jobRunning"]
  R -->|"sendMessage"| S
  S -->|"lambda gọi thẳng kho"| P
  P --> I
  I -.-> F
  S --- C
```

`FwSessionCommand` ôm mọi việc: version đang chạy, `boot_id`, ảnh đang giữ, máy trạng thái, luật nghiệp vụ, timer, gọi kho lưu và dựng reply. Vì trạng thái nằm trong command nên command phải sống suốt, và phải nán lại chờ job quá hạn (`pumpClosing`, thăm dò mỗi 1 s).

### 1.2 Đích

```mermaid
flowchart TB
  subgraph L1["Layer bản tin và định tuyến: message, messaging"]
    R["MessageRouter"]
    H["Handler FW_*<br/>FwUpdateMessages"]
  end
  subgraph L2["Layer command"]
    S["FwSessionCommand<br/>một cho mỗi phiên<br/>timer, job, reply"]
    Q["FwQueryCommand<br/>ngắn: STATUS và gói<br/>không có phiên"]
  end
  subgraph L3["Layer firmwaremgmt"]
    M["FirmwareMgmt<br/>thông tin, trạng thái, luật,<br/>cờ kho bận"]
    T["Thread dọn rác<br/>mỗi 5 phút"]
  end
  subgraph L4["Layer kho lưu"]
    I["IFirmwareStore"]
    F["FileFirmwareStore<br/>(server/)"]
  end
  R --> H
  H -->|"sendMessage hoặc create"| S
  H -->|"create"| Q
  H -.->|"owner(): gửi cho ai"| M
  S -->|"hàm ngắn, trên worker"| M
  S -->|"hàm chặn, qua runBlocking"| M
  Q --> M
  T --> M
  M --> I
  I -.-> F
```

| Layer | Làm | Không làm |
|---|---|---|
| `message`, `messaging` | Giải mã bản tin, hỏi module "phiên thuộc command nào", chuyển gói tới command đó hoặc tạo command mới; giữ trần số command ngắn | Không giữ trạng thái firmware, không áp luật, không dựng reply |
| `command` | Nhận bản tin, hỏi module, chạy hàm chặn qua `runBlocking`, giữ timer của phiên và địa chỉ chờ trả lời, dựng reply | Không giữ trạng thái hay luật nghiệp vụ, không thấy `IFirmwareStore` |
| `firmwaremgmt` | Giữ thông tin và trạng thái, quyết mọi luật, là chỗ duy nhất gọi kho lưu, tự dọn rác | Không biết worker, transport. Chỉ dùng mã trạng thái và mã lỗi (`FwMsgIds.h`), không dựng hay giải mã bản tin; không gửi gì, không giữ timer của phiên |
| Kho lưu (app) | Đọc, ghi, kiểm CRC, áp dụng, xóa | Không biết phiên hay trạng thái |

### 1.3 Luồng chính

```mermaid
sequenceDiagram
  participant H as Handler (thread nhận)
  participant S as FwSessionCommand (worker)
  participant P as Thread pool
  participant M as FirmwareMgmt
  participant K as Kho lưu

  H->>M: owner() → không có phiên
  H->>S: create(START, peer)
  S->>M: open(ver, size, crc, self)
  M-->>S: kRun, ticket, OPENING
  S->>P: runBlocking(begin)
  P->>M: begin(job)
  M->>K: begin(size)
  Note over M: kho xong → RECEIVING
  P-->>S: onJobResult
  S-->>H: reply START (session, chunk_max)
  loop mỗi khối
    H->>S: DATA (qua owner)
    S->>M: acceptBlock → kRun
    S->>P: runBlocking(write)
    P->>M: write → kho ghi, tăng next
    S-->>H: reply DATA (next_offset)
  end
  H->>S: END
  S->>M: acceptEnd → VERIFYING, kRun
  S-->>H: reply END
  S->>P: runBlocking(verify)
  Note over M: CRC khớp → VERIFIED
  H->>S: APPLY
  S->>M: acceptApply → APPLYING, kRun
  S->>P: runBlocking(apply)
  S-->>H: reply APPLY
  Note over S: 500 ms sau
  S->>M: requestRestart(ticket)
```

### 1.4 STATUS lúc rảnh và job quá hạn

```mermaid
sequenceDiagram
  participant H as Handler
  participant Q as FwQueryCommand
  participant S as FwSessionCommand
  participant N as FwSessionCommand mới
  participant P as Thread pool
  participant M as FirmwareMgmt
  participant T as Thread dọn

  Note over H,Q: STATUS lúc rảnh
  H->>Q: create(STATUS, peer)
  Q->>M: info()
  Q-->>H: reply STATUS, rồi tự hủy

  Note over S,T: Ghi quá 5 s
  P->>M: write(job): cờ bận = 1
  S->>S: onJobTimeout
  S->>M: jobOverdue(ticket, write) → chưa xong: FAILED, bỏ owner
  S-->>H: reply DATA lỗi, command tự hủy
  H->>N: create(START mới, peer)
  N->>M: open(...)
  M-->>N: kho còn bận → BUSY
  N-->>H: reply START BUSY, rồi tự hủy
  P->>M: write trả về muộn: cờ bận = 0, bỏ kết quả
  Note over M: START từ đây được nhận
  T->>M: tới kỳ 5 phút, vẫn FAILED: có rác
  M->>M: cờ bận = 1, discard, cờ bận = 0
```

## 2. Vì sao đây là thay đổi kiến trúc mức hệ thống

- [x] Ranh giới module và phụ thuộc: thêm `firmwaremgmt`; `command` và `messaging` phụ thuộc nó.
- [x] Mô hình luồng: **một thread nền mới** trong platform. Lang đã quyết (QĐ-058 điểm 7).
- [x] Thêm thành phần.
- [x] Cấu trúc build: `SUBDIRS` thêm `firmwaremgmt`.
- [x] Quyết định đã ghi: thay phần "một phiên, sống suốt" của QĐ-045, `ARCHITECTURE.md` §4.9.
- [ ] Định dạng bản tin, giao thức, transport, mô hình tiến trình: **không đổi**.

## 3. Các phương án

Lang đã chọn; ghi lại những gì bị loại (QĐ-058): (a) giữ một command sống suốt; (b) command gọi thẳng kho lưu theo hai pha xin phép và báo kết quả; (c) handler của router tự trả lời STATUS; (d) để `begin` của phiên sau dọn rác.

Dũng loại thêm trong lúc viết:

- **Bảng "phiên → command" trong `messaging`.** Phiên và chủ của nó sẽ nằm sau hai khóa khác nhau, nên có khoảng hở khi phiên mở hoặc đóng. Chọn: module giữ một địa chỉ mờ (`FwOwner`) đặt và xóa cùng lúc với trạng thái.
- **Handler gọi luật START ngay trên thread nhận.** Khi đó layer bản tin làm việc của layer command, và lúc bị từ chối cũng không có `Context` để trả lời.

## 4. Thiết kế chi tiết

### 4.1 File

| File | Việc |
|---|---|
| `platform/firmwaremgmt/IFirmwareStore.h` | **Mới.** Nội dung hiện có, namespace `CCFirmware`; sửa comment (ai gọi, thread nào) |
| `platform/firmwaremgmt/FirmwareTypes.h`, `FirmwareMgmt.h/.cpp`, `Makefile` | **Mới** |
| `platform/firmwaremgmt/FwMgmtConfig.h` | **Mới** (X24, `ffdb77c`). Cấu hình cho bên gọi `Init`; là header duy nhất của module include `IFirmwareStore.h`, nên layer `command` không thấy kho lưu |
| `platform/command/IFirmwareStore.h` | **Xóa hẳn ở commit 3** (Lang cho phép 25/12/2026, QĐ-060). Ở commit 1 và 2 tạm còn vài dòng chuyển tiếp (include file mới, `using CCFirmware::IFirmwareStore; using CCFirmware::FwStoreResult;` trong `CCCommand`) để command cũ còn build; commit 3 sửa ba chỗ include (`FwSessionCommand.h`, `server/FileFirmwareStore.h`, `tests/fw_mem_store.h`) rồi `git rm` file |
| `platform/command/FwSessionCommand.h/.cpp` | Viết lại, giữ tên |
| `platform/command/FwQueryCommand.h/.cpp`, `FwReplyUtil.h/.cpp` | **Mới** |
| `platform/messaging/FwUpdateMessages.h/.cpp`, `server/server.cpp`, `server/FileFirmwareStore.h/.cpp` | Sửa |
| `platform/Makefile`, `tests/Makefile`, `tests/fw_*` | Sửa |

Chỉ một file đã theo dõi bị xóa: `platform/command/IFirmwareStore.h`, Lang đã cho phép (G4, QĐ-060), để layer `command` không còn giữ gì của kho lưu. Không file nào khác bị xóa hay đổi tên.

**Layering.** `firmwaremgmt` chỉ include `lock`, `thread`, `log` và `message/FwMsgIds.h`. Nó không include `worker`, `command`, `transport`, `messaging`. Vì `secureRandom32()` nằm trong `platform/worker`, app truyền nó vào qua cấu hình thay vì module include. Kiểm (không được có kết quả):

```sh
grep -nE '#include.*(worker|command|transport|messaging)/' platform/firmwaremgmt/*
grep -rn 'IFirmwareStore' platform/command/Fw*.h platform/command/Fw*.cpp platform/messaging
```

### 4.2 Kiểu dữ liệu — `FirmwareTypes.h`, `FwMgmtConfig.h`

```cpp
namespace CCFirmware {
	// Opaque address of whoever runs the session. The module stores, compares and returns it only.
	struct FwOwner {
		uint16_t worker = 0;
		uint64_t id = 0;                      // 0: none
		bool valid() const { return id != 0; }
	};

	// Names one opening of a session inside the process. Never sent on the wire. 0: none.
	using FwTicket = uint64_t;

	enum class FwOp : uint8_t { kBegin, kWrite, kVerify, kApply, kDiscard, kClean };   // kClean: cleaner only

	// One store operation handed to the pool. From queueJob() until the operation starts, or until
	// the job is dropped, the store counts as busy. Copyable through shared_ptr only.
	class FwJob;

	// Consistent copy of everything a reply can need.
	struct FwInfo {
		uint32_t runningVersion = 0, bootId = 0;
		CCMessage::FwState state = CCMessage::FwState::kIdle;
		CCMessage::FwErr   lastErr = CCMessage::FwErr::kNone;   // not kNone in kFailed only
		uint64_t session = 0;                                   // wire session number, 0: none
		uint32_t ver = 0, size = 0, crc = 0, next = 0;          // held image and bytes stored
		uint16_t chunkMax = 0;
	};

	enum class FwAction : uint8_t {
		kReply,     // nothing to run: answer with status/err/info
		kRun,       // accepted, the caller owns the session: run the blocking call of this request
		kWait,      // the same request is already running: answer the newest tid when it ends
		kForward    // not for this command: hand it to owner, or drop it if owner is invalid
	};

	struct FwVerdict {
		FwAction action = FwAction::kReply;
		CCMessage::FwStatus status = CCMessage::FwStatus::kFail;
		CCMessage::FwErr    err = CCMessage::FwErr::kBusy;
		bool     activity = false;            // counts as a sign of life of the client
		FwTicket ticket = 0;                  // with kRun
		FwOwner  owner;                       // with kForward
		FwInfo   info;                        // taken under the same lock as the decision
	};

	// Result of a blocking call.
	struct FwOpResult {
		// stale: the session is gone or failed meanwhile, or the module stopped, and the result was not
		// applied. err is then why the session failed, or kNone: there is nothing to answer.
		bool stale = true;
		CCMessage::FwErr err = CCMessage::FwErr::kStoreFail;
		FwInfo info;
	};
}
```

`FwMgmtConfig.h`, chỉ bên gọi `Init` (app, test) và `FirmwareMgmt.cpp` include:

```cpp
namespace CCFirmware {
	struct FwMgmtConfig {
		std::shared_ptr<IFirmwareStore> store;       // required
		std::function<uint32_t()> random32;          // required; may throw; any thread
		std::function<void()>     requestRestart;    // on a worker; must only set a flag
		uint32_t bootId       = 0;                   // 0: random
		uint32_t maxImageSize = 128u * 1024u * 1024u;
		uint16_t chunkMax     = CCMessage::kFwDefaultChunkSize;   // from CCMessaging::fwChunkMax()
		uint64_t minOpenIntervalMs = 5000;
		uint64_t cleanIntervalMs   = 300000;         // 5 minutes; 0 is taken as the default
	};
}
```

### 4.3 API — `FirmwareMgmt.h`

```cpp
namespace CCFirmware {
	// Firmware of this device: information, session state, rules, and the only caller of the store.
	// Static like MessageRouter. Before Init() and after Reset() every call is harmless:
	// requests are refused with kBusy, blocking calls return stale.
	class FirmwareMgmt {
		public:
			static constexpr uint16_t kMinChunkSize = 64;     // Init refuses a smaller chunkMax

			// ---- life cycle: main thread only ----
			// Reads store->runningVersion(), makes boot_id, starts the cleaner thread. If random32
			// throws, boot_id comes from the clock (never 0) with a WARN, as today.
			// false (reason logged): already initialised, no store, no random32, chunkMax too small.
			static bool Init(FwMgmtConfig cfg);
			// Idempotent. Raises the cancel flag seen by verify(), refuses new store operations,
			// wakes and joins the cleaner. Call between MessageRouter::Stop() and
			// WorkerManagement::Shutdown(). After it accept*() and abort() still change the state and may
			// answer kRun; only open() is refused, and the blocking calls return stale.
			static void Stop();
			// Implies Stop(). Drops the state and the store. Call after WorkerManagement::Shutdown():
			// called earlier and followed by Init(), two store operations may overlap.
			static void Reset();

			// ---- short calls: any thread, never touch the store ----
			static FwInfo  info();
			static FwOwner owner();                    // invalid: no command runs a session
			// mayOpen: false once the caller has run (or runs) a session: it never starts another one.
			static FwVerdict open(uint32_t ver, uint32_t size, uint32_t crc, const FwOwner& caller, bool mayOpen);
			static FwVerdict acceptBlock(uint64_t session, uint32_t offset, size_t len, const FwOwner& caller);
			static FwVerdict acceptEnd(uint64_t session, const FwOwner& caller);
			static FwVerdict acceptApply(uint32_t ver, uint32_t crc, const FwOwner& caller);
			static FwVerdict abort(const FwOwner& caller, bool mayOpen);
			// Session timers. No effect if ticket is not the running session.
			// Only if the state is still expected: -> kClosing, true: the caller runs discard().
			static bool close(FwTicket ticket, CCMessage::FwState expected);
			// kOpening..kApplying -> kFailed, owner dropped. No effect in kClosing, kFailed, kIdle.
			static void fail(FwTicket ticket, CCMessage::FwErr err);
			// onJobTimeout: the result of op did not arrive (offset: kWrite only). Not finished: kFailed,
			// err = kStoreTimeout. Finished: its real result, to be handled like onJobResult.
			// stale: closing, or another session.
			static FwOpResult jobOverdue(FwTicket ticket, FwOp op, uint32_t offset = 0);
			static void requestRestart(FwTicket ticket);               // calls the hook at most once
			// The command is ending. A session still active then becomes kFailed/kStoreFail, except one
			// whose image is applied: it stays kApplying, and the restart hook is called here if it was not
			// yet and the module is not stopping. So kApplying without an owner happens at shutdown only,
			// or leads to a restart.
			static void release(FwTicket ticket);

			// ---- blocking calls: blocking-pool threads only. No call throws ----
			static FwOpResult begin  (FwJob& job);
			static FwOpResult write  (FwJob& job, uint32_t offset, const uint8_t* data, size_t len);
			static FwOpResult verify (FwJob& job);
			static FwOpResult apply  (FwJob& job);
			static FwOpResult discard(FwJob& job);
			// On the worker, before runBlocking(); the lambda keeps the job.
			static std::shared_ptr<FwJob> queueJob(FwTicket ticket);
	};
}
```

**Bên trong.** Giống `WorkerManagement::sInstance`: một `std::shared_ptr<Core>` đọc bằng `std::atomic_load`. Mỗi hàm chép con trỏ rồi mới làm, nên một thao tác kho về muộn sau `Reset()` vẫn chạm đúng `Core` cũ của nó. `Core` giữ: khóa, điều kiện, cấu hình, `FwInfo`, `FwTicket`, `FwOwner`, `mBusy`, `mQueued` (số job đang xếp hàng), `mStaged`, `mWriteLen`, `mApplied`, `mRestartAsked`, mốc mở phiên gần nhất, cờ `mCancel` (atomic), hai `LogRateLimit`, thread dọn. `~Core` tự báo dừng rồi `join` thread dọn, phòng khi app thoát mà quên `Stop()`/`Reset()`. `FwJob` giữ `shared_ptr<Core>` và ticket; `Core` không giữ `FwJob`.

**"Kho rảnh"** trong cả tài liệu nghĩa là `!mBusy && mQueued == 0`. `mQueued` tăng ở `queueJob`, giảm đúng một lần: trong `enterStore`, hoặc ở destructor của `FwJob` nếu job không bao giờ chạy (pool từ chối hoặc bỏ). `mQueued` chỉ tăng sau khi cấp phát xong đối tượng. Trước `Init` hoặc sau `Reset`, `queueJob` vẫn trả một `FwJob` rỗng (không null), hàm chặn nhận nó thì trả `stale`. Nhờ vậy job quá hạn khi còn xếp hàng vẫn làm START nhận `BUSY`, đúng như cờ `jobRunning` hiện nay.

`Session` (64 bit ngẫu nhiên, đi trên dây) và `FwTicket` (số đếm tăng dần, chỉ trong tiến trình) là hai thứ khác nhau: `ABORT` xóa `session` ngay để DATA sau đó nhận `NO_SESSION`, nhưng command vẫn cần `ticket` để dọn.

Ticket đếm chung cho cả tiến trình, không quay lại từ đầu sau `Reset()`/`Init()`, nên command của lần trước không bao giờ trúng phiên của lần sau.

**`requestRestart()`** chỉ gọi hook khi đủ ba điều kiện: đúng ticket và đang APPLYING; kho đã áp dụng xong (`mApplied`); chưa gọi lần nào trong phiên (`mRestartAsked`). Thiếu một điều kiện thì không làm gì.

**`release()` khi ảnh đã áp dụng** giữ APPLYING và bỏ owner, không chuyển FAILED: ảnh mới đã có hiệu lực, chỉ còn chờ khởi động lại. Không còn command nào giữ timer 500 ms và 150 s, nên `release()` tự gọi hook nếu chưa gọi và module chưa `Stop()`. Nhờ vậy APPLYING không owner chỉ gặp lúc dừng hệ thống, hoặc ngay trước khi khởi động lại.

### 4.4 Luật khóa và thread

| Dữ liệu | Ai chạm | Bảo vệ |
|---|---|---|
| Mọi trường của `Core` trừ dòng dưới | thread nhận (`owner`), worker, pool, thread dọn, main | một `ILock` (`STD_MUTEX_LOCK`) |
| `mCancel` | main ghi, `verify` của kho đọc | `std::atomic<bool>` |
| `Core::cfg` (`store`, hook, `random32`) | đọc từ mọi thread | không đổi sau `Init` |
| Đối tượng `IFirmwareStore` | thread giữ `mBusy` | `mBusy`: mỗi lúc một thao tác |

1. Trong khóa chỉ so sánh và chép trường. **Không** gọi kho, `requestRestart`, `random32`, `LogPrint` hay module khác khi giữ khóa: quyết trong khóa, nhả rồi mới làm. Vì vậy đây là khóa lá, không thể tạo vòng chờ.
2. Worker được lấy khóa này trong callback. `DESIGN-worker-event.md` §7 cấm "chờ lock của module khác"; đây là ngoại lệ cùng loại với `TidTable`, chấp nhận được nhờ luật 1. Ghi vào DESIGN §6, §7 ở commit tài liệu.
3. Trạng thái đổi **trước**, reply gửi **sau**. Client nhận ACK rồi hỏi STATUS thì luôn thấy trạng thái không cũ hơn ACK, dù hai command nằm trên hai worker.
4. `requestRestart` chạy ngoài khóa, trên worker, chỉ được đặt cờ.

**Khung chung của hàm chặn:**

```text
enterStore(job, op):      [trong khóa]
	--mQueued (đúng một lần cho mỗi job; thread dọn dùng op kClean, không có job)
	đã Stop, sai ticket, hoặc trạng thái không phải của op → settle(), trả stale, KHÔNG chạm kho
		err = lastErr nếu chính phiên của job đã FAILED, không thì kNone
	mBusy đang bật → lỗi lập trình: log ERROR, phiên sang FAILED, trả kStoreFail
	mBusy = true; op là begin thì mStaged = true
gọi kho                   [ngoài khóa, bọc try/catch, exception → kIoError]
leaveStore(ticket, op):   [trong khóa, chạy ở mọi đường ra]
	mBusy = false; op là write thì mWriteLen = 0
	discard (kể cả kClean) hoặc apply trả kOk → mStaged = false
	còn đúng ticket và đúng trạng thái → áp kết quả (bảng dưới); không thì stale, err như ở enterStore
	settle()
```

| Hàm | Trạng thái phải có | Kho trả OK | Kho trả lỗi |
|---|---|---|---|
| `begin` | OPENING | RECEIVING | FAILED: `NO_SPACE` hoặc `STORE_FAIL` |
| `write` | RECEIVING, đúng `next` và đúng độ dài đã nhận | `next += len` | như trên |
| `verify` | VERIFYING | VERIFIED | FAILED: `CRC_MISMATCH` hoặc `STORE_FAIL` |
| `apply` | APPLYING, chưa áp dụng | giữ APPLYING, `mApplied = true` | FAILED: `STORE_FAIL` |
| `discard` | CLOSING | (chờ `settle`) | log, `mStaged` giữ nguyên cho thread dọn |

`settle()`: nếu đang CLOSING, **không có owner** và kho rảnh thì về IDLE, xóa thông tin ảnh. Nó được gọi ở mọi chỗ hạ `mBusy`, `mQueued` hoặc bỏ owner (`enterStore`, `leaveStore`, `release`, `~FwJob`), nên bên nào xong sau thì bên đó chuyển, không cần ai chờ ai.

**Job về muộn.** Command là bên giữ thời hạn (`timeoutMs` của `runBlocking`); quá hạn thì nó gọi `jobOverdue()`. Module xét theo thứ tự: sai ticket, CLOSING hoặc IDLE → `stale`; đã FAILED → trả `lastErr`, không ghi đè; sau đó mới phân biệt hai trường hợp:

- **Thao tác chưa xong** (`begin`: còn OPENING; `write`: `next <= offset`; `verify`: còn VERIFYING; `apply`: `mApplied` chưa bật) → FAILED, `STORE_TIMEOUT`. Khi kho trả về, `leaveStore` thấy trạng thái đã khác nên chỉ hạ cờ bận. Job còn xếp hàng thì `enterStore` chặn lại, không chạm kho. `apply` về muộn với `kOk`: không khởi động lại, ghi ERROR nói bản mới có hiệu lực ở lần khởi động sau (như hiện nay).
- **Đã xong nhưng mất kết quả** (hàng đợi worker đầy nên `JobResult` bị bỏ, hoặc hai sự kiện sát nhau) → trả OK. Phiên đi tiếp; với `apply` thì timer khởi động lại vẫn được đặt.

### 4.5 Bảng quyết định

Trong bảng, "owner khác" nghĩa là phiên có owner và đó không phải `caller`. Khi đó mọi quyết định làm đổi trạng thái hoặc cần `kRun`/`kWait` đều thành `kForward`.

**START `open()`**, theo đúng thứ tự: `size == 0` → `BAD_VALUE`; sau đó theo trạng thái:

| Trạng thái | Cùng file (`ver`, `size`, `crc`) | File khác |
|---|---|---|
| IDLE, FAILED | mở mới (dưới) | mở mới |
| OPENING | `kWait` | `BUSY` |
| RECEIVING | OK, trả lại `session`, `activity`; owner khác thì `kForward` | `BUSY` |
| VERIFYING | OK, trả lại `session` | `BUSY` |
| VERIFIED | `WAIT_APPLY` | `WAIT_APPLY` |
| APPLYING, CLOSING | `BUSY` | `BUSY` |

Mở mới: `OLD_VERSION`, `SAME_VERSION`, `TOO_LARGE`, rồi `BUSY` khi kho không rảnh, khi chưa đủ `minOpenIntervalMs`, khi đã `Stop()` hoặc khi không sinh được số ngẫu nhiên. `mayOpen = false` → `kForward` với owner rỗng. Qua hết thì đặt `ticket` mới, `session` mới, owner = `caller`, OPENING, **đặt lại `mWriteLen`, `mApplied`, `mRestartAsked`, `next`, `lastErr`**, trả `kRun`. Số ngẫu nhiên sinh ngoài khóa và chỉ cho START qua được các luật: kiểm trong khóa, nhả, sinh số, khóa lại và kiểm lại từ đầu.

**Các bản tin khác:**

| Hàm | Kết quả, xét từ trên xuống |
|---|---|
| `acceptBlock` | sai `session` → `NO_SESSION`; FAILED → `lastErr`; biên sai (`len > 0 && len <= chunkMax && off <= size && len <= size - off`) → `BAD_LENGTH`; `off < next` → OK; không ở RECEIVING → `WRONG_STATE`; `off > next` → `BAD_OFFSET`; đang ghi khối này → `kWait`; còn lại → nhớ độ dài, `kRun`. `activity` = đúng phiên và đang RECEIVING |
| `acceptEnd` | sai `session` → `NO_SESSION`; RECEIVING: thiếu dữ liệu → `INCOMPLETE`, đủ → VERIFYING và `kRun` với OK; VERIFYING, VERIFIED, APPLYING → OK; FAILED → **status OK, err = `lastErr`**; còn lại → `NO_SESSION`. `activity` = đúng phiên và đang RECEIVING |
| `acceptApply` | không ở VERIFIED/APPLYING → `WRONG_STATE`; sai `ver`/`crc` → `APPLY_MISMATCH`; VERIFIED → APPLYING, `kRun`; APPLYING: đang áp dụng → `kWait`, xong rồi → OK |
| `abort` | IDLE, CLOSING → OK; APPLYING → `WRONG_STATE`; OPENING…VERIFIED → `session = 0`, CLOSING, `kRun` với OK; FAILED và `mayOpen = false` → `kForward` với owner rỗng; FAILED và kho rảnh → `ticket` mới, owner = `caller`, CLOSING, `kRun`; FAILED và kho không rảnh → CLOSING không owner, OK (`settle` đưa về IDLE khi job về) |

Khi đang CLOSING, năm hàm trên chỉ trả `kReply`: START `BUSY`; DATA, END `NO_SESSION`; APPLY `WRONG_STATE`; ABORT OK.

**Một command chỉ chạy một phiên.** Khi kho báo lỗi, module sang FAILED ngay trên thread pool, trong lúc command cũ chưa nhận `onJobResult`. START hay ABORT còn nằm trong hàng đợi của command đó mà được `kRun` thì nó sẽ ôm hai phiên. Vì vậy command chỉ truyền `mayOpen = true` trong `onStart`; `onMessage` luôn truyền `false`. Module trả `kForward` với owner rỗng, command bỏ gói, client gửi lại tới command mới. Module không phải nhớ owner cũ.

FAILED **không bao giờ có owner**: `fail()`, `jobOverdue()` và nhánh lỗi của `leaveStore` xóa owner cùng lúc với đổi trạng thái. `session`, thông tin ảnh và `lastErr` giữ tới START kế tiếp, nên DATA và END đến sau vẫn nhận đúng lỗi như hiện nay.

### 4.6 Thread dọn rác

- **Rác** là `mStaged`, kho rảnh, và trạng thái IDLE hoặc FAILED. `mStaged` bật trước khi gọi `begin` của kho, tắt khi `discard` hoặc `apply` thành công. `Init()` cũng bật nó, vì tiến trình trước có thể chết và để lại `staged.img`.
- VERIFIED (chờ APPLY) và APPLYING không nằm trong điều kiện nên không bị đụng. Ảnh đã apply thì `mStaged` đã tắt; ngoài ra hợp đồng của `discard()` là không chạm ảnh đã áp dụng.
- Vì vậy **`IFirmwareStore` không cần thêm hàm**: `discard()` hợp lệ cả khi không có gì để xóa.

```text
next = now + cleanIntervalMs
lặp:
	[khóa] chờ mCond tới next hoặc tới khi Stop      // ICondition::waitUntil, vòng lặp điều kiện
	Stop → thoát
	enterStore(kClean): không có rác thì trả stale     // điều kiện "có rác" kiểm trong khóa
	có rác: store->discard() ngoài khóa, leaveStore(kClean)
	next = now + cleanIntervalMs                      // discard lỗi: WARN, kỳ sau thử lại
```

**START đến đúng lúc đang dọn:** quyết định "có rác" và "nhận START" cùng nằm trong một khóa. Dọn thắng thì START nhận `BUSY`, client thử lại sau 2 s như với mọi `BUSY`. START thắng thì trạng thái là OPENING, không còn là rác. Lần kiểm đầu tiên là sau một chu kỳ, không chạy ngay lúc khởi động.

Thread tạo bằng `ThreadFactory::createThread(STD_THREAD, …)`, chạy ở `Init`, `join` ở `Stop`. `Stop()` đặt cờ và báo điều kiện trong khóa, rồi `join` **ngoài khóa**; chờ lâu nhất bằng một lần `discard()` của kho. Cả thân vòng lặp nằm trong try/catch: exception chỉ ghi log, thread sống tiếp.

### 4.7 Command

```cpp
namespace CCCommand {
	struct FwSessionTiming {                  // milliseconds; only tests shorten them
		uint64_t beginTimeoutMs = 10000, writeTimeoutMs = 5000, verifyTimeoutMs = 60000;
		uint64_t applyTimeoutMs = 10000, discardTimeoutMs = 5000;
		uint64_t silenceMs = 60000, verifiedWaitMs = 120000;
		uint64_t restartDelayMs = 500, applyingDeadlineMs = 150000;
	};

	// Runs one session. Created for a START; ends in onStart if FirmwareMgmt refuses it.
	class FwSessionCommand : public ICommand {
		public:
			// slot: held while this command counts as short-lived; dropped once START is accepted.
			FwSessionCommand(Peer from, FwSessionTiming timing, std::shared_ptr<void> slot);
			~FwSessionCommand() override;         // FirmwareMgmt::release(mTicket)
			// onStart, onMessage, onTimeout, onJobResult, onJobTimeout
		private:
			struct Job { uint64_t id; CCFirmware::FwOp op; uint32_t offset; bool waiting; uint64_t tid; Peer peer; };
			// mTicket, std::vector<Job> mJobs, mClosing, four timer ids, mLastRx
	};

	// Answers one request: every STATUS, and any other request that arrives without a session.
	class FwQueryCommand : public ICommand {
		public:
			FwQueryCommand(Peer from, uint64_t discardTimeoutMs, std::shared_ptr<void> slot);
	};
}
```

`FwSessionConfig` và `FwControl` bị bỏ. Phần của module sang `FwMgmtConfig`, thời hạn sang `FwSessionTiming`; `cancel` thành `FirmwareMgmt::Stop()`, `jobRunning` thành `mBusy` và `mQueued`, `closingPollMs` không còn.

**`FwSessionCommand`:**

| Sự kiện | Việc |
|---|---|
| `onStart(START)` | `open(..., ctx.self(), true)`. `kReply` → trả lời, `CMD_STOP`. `kForward` → dựng lại `FwStartRequest` (ba trường và TID), `sendMessage` tới owner, `CMD_STOP`. `kRun` → nhớ ticket, bỏ `slot`, đặt chờ trả lời, `runBlocking(begin)` |
| `onMessage` | Gọi hàm tương ứng. `kReply` → trả lời. `kWait` → thay TID và địa chỉ chờ của job mới nhất cùng loại; không có job nào cùng loại thì là lỗi lập trình: ghi ERROR, `fail(ticket, kStoreFail)`, trả lỗi, `CMD_STOP`. `kForward` → bỏ gói. `kRun` → chạy job; START, DATA, APPLY trả lời khi job xong, END và ABORT trả lời ngay sau khi xếp được job. `activity` → `mLastRx = now` |
| `runBlocking` trả 0 | `fail(ticket, kStoreFail)`, trả lỗi, `CMD_STOP` . Riêng `discard`: `CMD_STOP`, `release` đưa phiên về IDLE và thread dọn xóa ảnh; ABORT vẫn được trả OK vì phiên đã đóng |
| `onJobResult`, không lỗi | trả lời chờ; `begin` → timer im lặng; `verify` → timer 2 phút; `apply` → **reply trước**, rồi timer 500 ms và timer 150 s; `discard` → `CMD_STOP` |
| `onJobResult`, lỗi | trả lỗi cho bên chờ, `CMD_STOP` (module đã FAILED). `stale` cũng xử lý như vậy khi `err` khác `kNone`: `err` do module điền, command không tự suy từ trạng thái |
| `onJobResult`, `stale` và `err` = `kNone` | Module đang dừng, phiên không hỏng: **không trả lời**, `CMD_STOP`. Client gửi lại và gặp server như sau khi khởi động lại, thay vì nhận một lỗi cuối |
| `onJobTimeout` | Đang đóng phiên → `CMD_STOP`. Không thì `jobOverdue(ticket, op, offset)` và xử lý kết quả **như `onJobResult`** (kể cả đặt timer); `stale` → trả `STORE_TIMEOUT`, `CMD_STOP` |
| Im lặng / hết 2 phút chờ APPLY | `close(ticket, kReceiving)` / `close(ticket, kVerified)`; `true` thì đóng như ABORT, `false` (trạng thái đã đi tiếp) thì bỏ qua |
| Hết 500 ms / hết 150 s | `requestRestart(ticket)` / `fail(ticket, kStoreTimeout)`, `CMD_STOP` |
| ABORT, `close` | Trả bên đang chờ: `NO_SESSION` cho DATA; `WRONG_STATE` cho START, kèm trạng thái OPENING lúc START được nhận (`mStartInfo`, chỉ để trả lời, không dùng để quyết định). `mJobs` rỗng → `runBlocking(discard)`. Còn job → `mClosing`, chờ hết kết quả rồi mới `discard`; job quá hạn thì `CMD_STOP`, `settle` lo phần còn lại |
| Exception trong callback | Bắt lại. Timer khởi động lại hoặc timer 150 s đang chạy → ở lại; không thì `requestRestart(ticket)` (chỉ có tác dụng khi ảnh đã áp dụng), rồi `fail(ticket, kStoreFail)`, `CMD_STOP` |

**Kết quả job có thể đến sau yêu cầu kế tiếp.** Module tăng `next` hoặc sang VERIFIED ngay khi kho xong, còn `onJobResult` nằm sau trong hàng đợi worker. Client có thể thấy trạng thái mới (qua STATUS, hoặc reply cho gói lặp) và gửi tiếp trước khi command xử lý kết quả cũ. Khi đó `kRun` là hợp lệ vì kho đã rảnh. Vì vậy command giữ danh sách `mJobs`, mỗi job mang bên chờ trả lời riêng, không giả định chỉ có một job; và timer đặt muộn thì vô hại nhờ tham số `expected` của `close()`. Kho vẫn chỉ có một thao tác mỗi lúc nhờ `mBusy`.

Lambda cho `runBlocking` chỉ bắt giá trị (`shared_ptr<FwJob>`, `offset`, `shared_ptr` dữ liệu) và trả `FwOpResult` bọc trong một `JobResult`. Destructor gọi `release()`, nên dù command kết thúc kiểu gì thì module không kẹt ở trạng thái đang có phiên.

**`FwQueryCommand::onStart`:** STATUS → `info()`, trả lời, `CMD_STOP`. DATA, END, APPLY, ABORT → gọi hàm của module với `caller = ctx.self()`, `mayOpen = true`: `kReply` → trả lời, `CMD_STOP`; ABORT nhận `kRun` (phiên FAILED) → `runBlocking(discard)`, trả lời, ở lại tới khi job xong hoặc quá hạn (`onJobResult`, `onJobTimeout` mặc định đã trả `CMD_STOP`), rồi `release` trong destructor. Không xếp được `discard` (`runBlocking` trả 0) thì vẫn trả OK và `CMD_STOP`, thread dọn xóa ảnh. `kForward`: ABORT được dựng lại và gửi tới owner; DATA, END, APPLY thì bỏ gói, client gửi lại. Trường hợp cuối chỉ xảy ra khi phiên vừa mở giữa lúc handler đọc `owner()` và lúc command chạy.

**`FwQueryCommand::onMessage`:** chỉ xảy ra khi nó là owner, tức là đang `discard` cho một ABORT. Nó gọi hàm module như `onStart` nhưng `mayOpen = false`, trả lời rồi `CMD_CONTINUE`, nên START, DATA của client khác vẫn được trả lời và `discard` không bị bỏ giữa chừng.

**`FwReplyUtil`:** dựng sáu loại reply từ `FwVerdict`/`FwOpResult`, gửi và ghi log lỗi gửi. Các hàm này **không bao giờ ném exception** (như `replyPending` hiện nay): sau khi `apply` xong, reply lỗi vẫn phải đặt được timer khởi động lại. Bộ giới hạn tần suất log phải **dùng chung cho cả tiến trình** (có khóa), vì bộ đếm nằm trong command ngắn thì mỗi gói lại được ghi một dòng. Dòng "request refused" do module ghi, cùng lý do.

### 4.8 Định tuyến và trần cấp phát — `FwUpdateMessages`

```cpp
void registerFwMessages();                    // unchanged
// Commands alive at the same time that are not running a session; over the limit: packet dropped.
struct FwRouteLimits { int startCandidates = 4; int queries = 32; };
// Server side only. Routes the 6 requests. Call after WorkerManagement::Init, MessageRouter::Init
// and FirmwareMgmt::Init, before opening an endpoint. false: a handler was not registered.
bool registerFwSession(CCCommand::FwSessionTiming timing = {}, FwRouteLimits limits = {});

// min(configured, fwDataCapacity(maxMsgSize)); 0 if below FirmwareMgmt::kMinChunkSize.
uint16_t fwChunkMax(uint16_t configured, int maxMsgSize);
```

Handler chạy trên thread nhận, có thể nhiều thread cùng lúc:

```text
nếu không phải STATUS và FirmwareMgmt::owner() hợp lệ:
	sendMessage(owner, msg, from); thất bại → DropLog; xong
START: lấy slot START;    hết → bỏ gói, DropLog; create<FwSessionCommand>(msg, from, timing, slot)
còn lại: lấy slot query; hết → bỏ gói, DropLog; create<FwQueryCommand>(msg, from, timing.discardTimeoutMs, slot)
```

- `WorkerManagement::create` gọi được từ mọi thread (`worker.h:167`), `registerCommand` đang làm đúng như vậy.
- **Hai trần riêng: 4 START ứng viên, 32 query `[GIẢ ĐỊNH]`, Lang chốt số.** Tách ra để START dồn dập không làm mất STATUS của client đang nâng cấp. Slot là `shared_ptr<void>` có deleter giảm bộ đếm. Nó nằm trong tham số của `create` nên tự trả lại ở mọi đường: command hủy, hàng đợi worker đầy, dừng hệ thống. Bộ nhớ tối đa khoảng 36 lần (command + bản tin dưới 2 KB). Vượt trần thì bỏ gói, client gửi lại; `DropLog` có sẵn giới hạn một dòng mỗi 5 s.
- Phiên đang chạy không tính vào trần: module bảo đảm tối đa một.

**Hai START sát nhau.** START thứ hai có thể đến khi `owner()` còn rỗng, nên cũng tạo ứng viên. `open()` đặt owner trong cùng khóa với trạng thái, nên đúng một ứng viên thắng; ứng viên kia nhận `kForward` (cùng file) hoặc `BUSY` (khác file).

**Command cũ đang kết thúc, START mới đến.** Reply báo phiên chết luôn gửi sau khi module đã xóa owner, nên START mà client gửi sau reply đó tới ứng viên mới. Gói đã nằm sẵn trong hàng đợi của command vừa hủy thì worker bỏ, client gửi lại theo thời hạn của nó.

### 4.9 `server.cpp` và thứ tự dừng

```mermaid
flowchart LR
  A["MessageRouter::Stop<br/>hết gói mới"] --> B["FirmwareMgmt::Stop<br/>cờ hủy, join thread dọn"]
  B --> C["WorkerManagement::Shutdown<br/>pool, worker, command"]
  C --> D["MessageRouter::Close"]
  D --> E["FirmwareMgmt::Reset<br/>trả kho"]
  E --> F["LogClose"]
```

`FirmwareMgmt::Stop()` thay đúng chỗ `fwControl->cancel.store(true)` (`server.cpp:113` và `:126`), kể cả nhánh thoát sớm khi không mở được cổng. Tính năng tắt thì `Stop()`, `Reset()` không làm gì. `startFwUpdate()` thành:

```cpp
CCFirmware::FwMgmtConfig m;
m.store = store;
m.random32 = CCWorker::secureRandom32;
m.maxImageSize = fw.store.maxImageSize;
m.chunkMax = CCMessaging::fwChunkMax(fw.chunkMax, MessageRouter::maxMsgSize());
if (m.chunkMax == 0) return false;      // logs both numbers; Init would refuse it too
m.requestRestart = /* as today */;
if (!FirmwareMgmt::Init(std::move(m))) return false;
if (!CCMessaging::registerFwSession()) { FirmwareMgmt::Reset(); return false; }
```

`FileFirmwareStore` chỉ đổi đường include và namespace, không đổi logic.

## 5. Ảnh hưởng

### 5.1 Hành vi nhìn từ client

Mã lỗi, trạng thái, thời hạn và định dạng giữ nguyên. Các khác biệt, đều rơi vào cách client đang xử lý sẵn (thử lại khi `BUSY`, gửi lại khi mất gói):

| # | Khác biệt | Khi nào |
|---|---|---|
| 1 | START nhận `BUSY` | Trúng lúc thread dọn đang xóa rác |
| 2 | Gói không được trả lời | Đã xếp hàng cho command đúng lúc nó kết thúc; hoặc vượt trần (4 START, 32 gói khác) |
| 3 | Phiên đi tiếp thay vì `STORE_TIMEOUT` | Kho đã làm xong nhưng `JobResult` bị mất vì hàng đợi worker đầy |
| 4 | Sau ABORT, về IDLE sớm hơn | Job của phiên còn xếp hàng trong pool thì không chạm kho nữa. Vân gặp ở ca `fwsess_abort_silence_and_verified_expiry` |
| 5 | Gói đang chờ job không được trả lời | Server đang dừng (sau `FirmwareMgmt::Stop()`) và job chưa kịp chạm kho |
| 6 | START gửi lại lúc đang mở phiên: cả TID cũ lẫn TID mới được trả lời, thay vì chỉ TID mới nhất | START gửi lại tới command chủ phiên khi kho đã xong `begin` nhưng command chưa xử lý kết quả: module đã ở RECEIVING nên trả lời ngay. Dễ gặp hơn khi gói đi vòng qua command ứng viên, vì tới muộn hơn. Hai reply mang cùng `session`; TID cũ đã hết hạn ở client nên bị bỏ |

Ngoài ra, STATUS có thể chạy trên worker khác phiên nên không còn thứ tự với DATA đang trên đường; luật 3 ở mục 4.4 giữ thứ tự với những gì client đã được trả lời.

### 5.2 Chỗ cần Lang biết

- **START bị từ chối vẫn có một `FwSessionCommand` sống trong một callback.** QĐ-058 điểm 5 ghi "tạo khi START được chấp nhận". Ở đây command được tạo để *hỏi* module; bị từ chối thì trả lời rồi hủy ngay. Lý do: chỉ command mới gửi được reply, và để module đặt chủ phiên cùng lúc với nhận phiên. Lúc rảnh vẫn không có command nào.
- Ảnh dở của phiên FAILED chiếm chỗ tới 5 phút, hoặc tới START hay ABORT kế tiếp. Trước đây là tới START hay ABORT kế tiếp, không có hạn.

Hai điểm Tú nêu, **Lang tự quyết**:

- **Handler hỏi thẳng module "phiên thuộc command nào"** (`owner()`). Layer bản tin chỉ hỏi địa chỉ để chuyển gói, không áp luật. Dũng đề nghị giữ; cách khác là bảng riêng trong `messaging`, có khoảng hở (mục 3).
- **File `platform/command/IFirmwareStore.h`:** Lang chốt xóa hẳn (QĐ-060), ở commit 3.

### 5.3 Phần khác

- **API app dùng:** `FwSessionConfig`, `FwControl`, chữ ký `registerFwSession` đổi, không tương thích ngược. Chỉ `server/server.cpp` và test dùng; nằm trong QĐ-058.
- **Mô hình luồng:** thêm một thread, gần như luôn ngủ. Chỉ có khi `FirmwareMgmt::Init` được gọi, nên client không có.
- **Build:** `platform/Makefile` thêm `firmwaremgmt` vào `SUBDIRS` (sau `state`); Makefile module chép từ `platform/state/Makefile`, bỏ dòng `-I…/platform/ini`; `tests/Makefile` thêm vào `PLATFORM_DIRS`. Tên `.o` không trùng file nào trong `platform/build/obj`.
- **Tài liệu (commit 4):** `ARCHITECTURE.md` §4.7, §4.9 và bảng app; `DESIGN-worker-event.md` §5.5, §6, §7; ghi chú "đã thay" ở đầu `LLD-fw-update-step2.md`.
- **Bảo mật:** không đổi mô hình tin cậy; G5 (chưa xác thực) vẫn mở. START dồn dập không còn làm mất STATUS, nhưng một nguồn gửi dồn dập STATUS hoặc DATA không phiên vẫn chiếm được 32 chỗ query. Chỉ xác thực (G5) mới chặn hẳn.

### 5.4 Test

**Kết quả trên `825b3a1`** (theo thân commit): 63 ca firmware đạt ở plain, asan và tsan (5 lượt); đủ bộ `test`, `asan`, `tsan` mỗi cấu hình 315 đạt, 0 lỗi; `apps-check` và `demo` build được. Sau X23 (`4bf4baf`, thêm 5 ca `router_exc_*`, không thuộc firmware) đủ bộ là 320 đạt, 0 lỗi. Bốn lần tạm phá luật trong code, lần nào cũng có một ca đỏ.

63 ca gồm 21 ca mới (13 `fwmgmt_*`, 8 `fwsess_*`) và 42 ca có sẵn.

**Ca mới: 21.** Mười ba ca đầu gọi thẳng module với `MemFirmwareStore`: không worker, không router; hàm chặn chạy trên `std::thread` khi cần giữ ở cổng.

| Ca | Kiểm |
|---|---|
| `fwmgmt_init_rejects_bad_config` | thiếu kho, thiếu `random32`, `chunkMax` nhỏ; gọi trước `Init` nhận `BUSY`/stale; `Init` lại sau `Reset` |
| `fwmgmt_full_flow` | từng trạng thái và `FwInfo` từ IDLE tới APPLYING; hook gọi đúng một lần |
| `fwmgmt_open_rules` | version, kích thước, `minOpenIntervalMs`, bảng START; owner khác nhận `kForward`; `mayOpen = false` không mở được phiên |
| `fwmgmt_block_rules` | biên, lặp, nhảy cóc, `kWait` khi đang ghi, `0xFFFFFFF0` không tràn |
| `fwmgmt_end_apply_abort_rules` | bảng 4.5 ở mọi trạng thái, gồm END khi FAILED |
| `fwmgmt_store_errors` | từng mã kho trả về → đúng `FwErr`; kho ném exception |
| `fwmgmt_late_write_ignored` | `jobOverdue` khi đang ghi: FAILED, START `BUSY`; ghi trả về thì `next` không đổi, START được nhận. `jobOverdue` khi đã ghi xong: trả OK, phiên vẫn RECEIVING. `fail` khi CLOSING không có tác dụng |
| `fwmgmt_queued_job_never_touches_store` | `begin` và `write` quá hạn khi còn xếp hàng: START `BUSY` tới khi job ra khỏi hàng đợi, kho không bị gọi; phiên mới ghi khối 0 nhận `kRun`, không phải `kWait` (F2) |
| `fwmgmt_abort_while_busy_settles` | FAILED, kho bận, ABORT → CLOSING; job về → IDLE |
| `fwmgmt_release_active_fails` | `release` giữa phiên → FAILED, không kẹt; `close` sai `expected` không có tác dụng |
| `fwmgmt_clean_removes_leftover` | chu kỳ 20 ms: rác lúc khởi động và rác của phiên FAILED bị xóa; `discard` lỗi thì kỳ sau thử lại |
| `fwmgmt_clean_keeps_verified_and_applied` | nhiều chu kỳ ở RECEIVING, VERIFIED, APPLYING và sau apply: `discard` không được gọi |
| `fwmgmt_clean_vs_open_and_stop` | giữ `discard` ở cổng: START `BUSY`, thả ra thì được nhận; chu kỳ 5 phút mà `Stop()` xong dưới 1 s |
| `fwsess_no_command_when_idle` | `liveCommands` bằng 0 lúc rảnh, sau STATUS, sau START bị từ chối, sau phiên FAILED |
| `fwsess_no_session_requests` | không có phiên: DATA, END, APPLY, ABORT nhận đúng mã; DATA, END sau FAILED nhận `lastErr` |
| `fwsess_two_starts_one_session` | 4 worker, 4 thread gửi START cùng file: `begin` đúng một lần, một `session` |
| `fwsess_short_command_cap` | worker bị giữ, trần START và query đặt nhỏ: gói vượt trần bị bỏ; hết trần START thì STATUS vẫn được trả lời sau khi thả; bộ đếm về 0 |
| `fwsess_overdue_command_gone` | ghi quá hạn: command đã hủy khi kho còn bận; STATUS vẫn trả FAILED |
| `fwsess_lost_job_result` | hàng đợi worker nhỏ, làm mất `JobResult` của `write` rồi của `apply`: phiên đi tiếp, hook khởi động lại vẫn chạy (F1). `write` lỗi `NO_SPACE` rồi mất `JobResult`: client nhận `NO_SPACE`, không phải `STORE_TIMEOUT` (R1) |
| `fwsess_requests_during_query_discard` | ABORT lúc FAILED, giữ `discard` ở cổng: START nhận `BUSY`, DATA nhận `NO_SESSION`; thả ra thì IDLE (F3) |
| `fwsess_no_reply_for_job_skipped_by_stop` | job bị bỏ qua vì module đã `Stop()`: client không nhận lỗi cuối nào (K1) |

**Ca có sẵn (42):**

| Nhóm | Xử lý |
|---|---|
| 11 ca `fwsess_*` (bước 2) | **Giữ kịch bản và phép kiểm.** Chỉ sửa bộ dựng `FwServer` (cấu hình, `FirmwareMgmt::Stop/Reset`) và chỗ gọi `chunkMaxFor` (nay là `fwChunkMax`). Đây là bằng chứng chính rằng client không thấy khác |
| 10 ca `fw_msg_*` (bước 1), 11 ca `fw_client_*` (bước 3) | Không đổi |
| 7 ca `fw_file_*`, 3 ca `fw_app_*` (bước 4) | `fw_file_*` không đổi logic; `fw_app_*` sửa `AppRig` |

Không giá trị mong đợi nào của ca cũ phải đổi. Riêng `fwsess_abort_silence_and_verified_expiry` thêm ba chỗ chờ kho nhận job trước khi gửi ABORT (mục 5.1, dòng 4). Ca mới dùng API mới nên không chạy được trên code cũ; thay vào đó kiểm bằng cách tạm phá luật. Chưa có ca cho D1 (mục 7).

## 6. Các commit

Làm trên `main`, mỗi commit build được:

| # | Nội dung | Ai | Commit |
|---|---|---|---|
| 1 | Module, `IFirmwareStore.h` mới và file chuyển tiếp, Makefile; 13 ca `fwmgmt_*`. Command cũ chưa đổi, chưa ai gọi module | Hưng, Vân | `15fc295` |
| 2 | `FwReplyUtil`, `FwQueryCommand` (chưa nối) | Hưng | `10f4bbd` |
| 3 | Chuyển hẳn: `FwSessionCommand`, `FwUpdateMessages`, `server.cpp`, `FileFirmwareStore` (include), bộ dựng test, 8 ca `fwsess_*` mới; `git rm platform/command/IFirmwareStore.h` | Hưng (command), Long (messaging, server), Vân (test) | `825b3a1` |
| 4 | Tài liệu này, `ARCHITECTURE.md`, `DESIGN-worker-event.md`, ghi chú ở `LLD-fw-update-step2.md` | Dũng | commit chứa bản này |

Commit 3 không tách nhỏ hơn được vì `FwSessionConfig` nối cả ba phần. Quay lui: `git revert` commit 3 là về hành vi cũ; module nằm im.

### Rủi ro đã soi khi review code

1. **`mBusy` là hàng rào duy nhất trước kho.** Bốn nguồn tranh nhau: job của phiên, job về muộn, `discard` của ABORT, thread dọn. Soi mọi đường ra của `enterStore`/`leaveStore`, kể cả exception.
2. **`settle()`** có phủ hết cặp (job về trước, command hủy trước) không; có đường nào kẹt ở CLOSING không.
3. **Vòng đời `Core`:** thao tác kho còn chạy khi `Reset()`; thread dọn giữ con trỏ thô tới `Core`, dựa vào `join` trong `Stop()` hoặc `~Core`; `~FwJob` lấy khóa nên không được hủy job khi đang giữ khóa.
4. **Module đi trước command** (trạng thái đổi trên pool, `onJobResult` đến sau): `mayOpen`, `mJobs`, `close(expected)`, `jobOverdue` ở 4.4, 4.5 và 4.7 có được dùng đúng ở mọi nhánh không.
5. **Khóa trong callback worker:** có chỗ nào ghi log, gọi hook hoặc cấp phát lớn khi giữ khóa không.
6. **Slot:** bộ đếm có về 0 ở mọi đường không (hàng đợi đầy, `bad_alloc`, dừng hệ thống).
7. **`kForward`:** một gói có thể bị chuyển qua lại không. Thiết kế chỉ cho một bước: owner nhận gói thì không bao giờ nhận lại `kForward`, vì `caller` chính là owner; owner đã kết thúc thì gói bị bỏ.

## 7. Review

### 7.1 Thiết kế (Tú)

**Đạt có điều kiện, 25/12/2026, F1–F11, không có mức Cao.** Đã kiểm và đúng: một thao tác kho mỗi lúc, kết quả muộn không ghi đè phiên mới, thread dọn không xóa ảnh chờ APPLY, khóa module là khóa lá.

| F# | Mức | Đã xử lý |
|---|---|---|
| F1 | TB | Sửa: `jobOverdue()` phân biệt chưa xong và mất kết quả; `fail()` không tác dụng khi CLOSING (4.3, 4.4, 4.7) |
| F2 | TB | Sửa: `open()` đặt lại các dấu, `leaveStore(write)` xóa `mWriteLen`, `kWait` không có job là lỗi (4.4, 4.5, 4.7) |
| F3 | TB | Sửa: thiết kế `FwQueryCommand::onMessage`; CLOSING chỉ trả `kReply` (4.5, 4.7) |
| F4 | TB | Sửa: hai trần riêng, 4 và 32 `[GIẢ ĐỊNH]` (4.8) |
| F5 | Thấp | Sửa: sinh số ngẫu nhiên sau khi qua kiểm sơ bộ, rồi kiểm lại (4.5) |
| F6 | Thấp | Sửa: `boot_id` lùi về đồng hồ kèm WARN (4.3) |
| F7 | Thấp | Sửa: `~Core` tự dừng và `join`; thread dọn có try/catch, dùng chung `enterStore`/`leaveStore`, `join` ngoài khóa (4.3, 4.6) |
| F8 | Thấp | Sửa: bỏ `mLastOwner`, thay bằng tham số `mayOpen` (4.5) |
| F9 | Thấp | Sửa theo Quân: job còn xếp hàng tính là kho bận, giữ hành vi cũ (`FwJob`, 4.3) |
| F10 | Thấp | Sửa: `chunkMaxFor` thành `fwChunkMax` trong `messaging`; sửa câu ở bảng layer |
| F11 | Thấp | Sửa: thêm cột "FwSessionCommand mới" (1.4) |
| R1 | Thấp | Đọc lại; sửa: thứ tự xét của `jobOverdue`, không ghi đè `lastErr` (4.4) |
| R2 | Thấp | Đọc lại; sửa: `FwReplyUtil` không bao giờ ném exception (4.7) |
| R3 | Thấp | Đọc lại; sửa: `queueJob` ngoài vòng đời trả job rỗng; thứ tự tăng `mQueued` (4.3) |

### 7.2 Code (Tú, Dũng)

Không có phát hiện mức Cao.

| # | Ai | Mức | Nội dung | Trạng thái |
|---|---|---|---|---|
| C1–C5 | Tú (commit 1) | Thấp | Ticket đếm chung cả tiến trình; chép thông tin cho kho trong khóa của `enterStore`; `Init` bắt mọi exception; thread dọn ghi log khi xóa; comment của `Stop()` | Đã sửa |
| D1 = K3 | Tú, Dũng | Thấp | Exception ngay sau khi áp dụng, trước khi đặt được timer: mất lần khởi động lại | Đã sửa (4.7). **Chưa có ca test** |
| D2 | Tú | Thấp | `release()` khi đã áp dụng: không còn ai xin khởi động lại | Đã sửa (4.3) |
| D3 | Tú | Thấp | `bad_alloc` trong `create` trên thread nhận làm tiến trình kết thúc | Đã sửa `4bf4baf` (X23): router bắt exception, bỏ gói. Còn hở ở `FifoEndpoint`, cấp phát trước khi vào router (backlog X26) |
| D4 | Tú | Thấp | Nên tách `FwMgmtConfig` ra header riêng | Đã sửa `ffdb77c` (X24) |
| D5 | Tú | Thấp | `release()` giữ APPLYING khi ảnh đã áp dụng, khác chữ của thiết kế ở 4.3 và 4.7 | Sửa tài liệu: đã ghi ngoại lệ vào 4.3 |
| K1 | Dũng | TB | Sau `Stop()`, job bị bỏ qua làm client nhận `STORE_TIMEOUT` và bỏ cuộc | Đã sửa (4.7) |
| K2 | Dũng | Thấp | Command tự suy mã lỗi từ trạng thái, việc của module | Đã sửa: module điền `err` (4.4) |
| K4 | Dũng | Thấp | Câu log của thread dọn sai khi không có file | Đã sửa |
| K5 | Dũng | Thấp | Comment ở `tests/fw_mem_store.h` và `tests/fw_session_test.cpp` còn dẫn LLD bước 2 | Đã sửa `ecc16d2` |

## 8. Quyết định của Lang (PO)

**Duyệt, 25/12/2026 (QĐ-060, Q-010).** Lang duyệt thiết kế này và cho bắt đầu code. Bốn điểm đã chốt: (1) trần command ngắn 4 cho START, 32 cho các gói khác; (2) START bị từ chối vẫn tạo một command sống một callback để gửi reply; (3) handler của router hỏi module `owner()`; (4) xóa hẳn `platform/command/IFirmwareStore.h`.
