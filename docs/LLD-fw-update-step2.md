# LLD — Nâng cấp firmware, bước 2: phiên phía server với kho lưu giả trong RAM

> **Phần phiên phía server đã được thay bởi [DE-XUAT-KT-firmwaremgmt.md](DE-XUAT-KT-firmwaremgmt.md) (QĐ-058, 25/12/2026; code `825b3a1`):** `FwSessionCommand` sống suốt, `FwSessionConfig`, `FwControl`, `chunkMaxFor` và `platform/command/IFirmwareStore.h` không còn. Tài liệu này giữ làm lịch sử, không cập nhật nữa.

| | |
|---|---|
| Phiên bản | 1.2 (24/12/2026), Lan soạn; Dũng duyệt **Đạt có sửa** bản 1.1 (mục 8) |
| Lịch sử | 1.2 (24/12/2026), sau review code của Tú, 24/12/2026: exception ở APPLYING khi đang chờ khởi động lại thì giữ trạng thái (mục 4.3, 4.9) |
| Đề xuất / HLD | `docs/DE-XUAT-KT-fw-update.md` bản 5: mục 4.1, 4.2, 4.4, 4.5, 4.7, 5.1, 5.4, 5.5, 6 (bước 2), 7. Duyệt: Lang, QĐ-045. Chốt liên quan: QĐ-041 đến QĐ-046 |
| Code nền | `main` tại `1c16595` |
| Nhánh thực hiện | `main` (QĐ-030) |
| Mẫu | `docs/LLD-fw-update-step1.md` |
| Chạm kiến trúc hệ thống | Có (giao thức phiên, `IFirmwareStore`, command phiên), **đã duyệt ở QĐ-045**. LLD không thêm gì ngoài: không đổi layering, mô hình thread, API platform sẵn có, `Makefile`/`SUBDIRS` |
| Tương thích | Tương thích ngược: chỉ thêm file. Không đổi API công khai, không đổi định dạng bản tin của bước 1 |

## 1. Bối cảnh cần biết

- Bản tin `FW_*` và `FwErr`/`FwState` đã có (`platform/message/Fw*.h`, `FwMsgIds.h`). `decode` chỉ kiểm cấu trúc; miền giá trị do `isValid()`. `FwStartReply` tự ghi `session = 0` khi `status != OK`.
- Handler của `registerHandler` chạy trên **thread nhận**, được đưa `unique_ptr<IMessage>` và `Peer` (`MessageRouter.cpp:299-303`). `WorkerManagement::sendMessage(ref, msg, from)` đưa nguyên hai thứ đó vào `onMessage` (`worker.cpp:767-775`). TID nằm trong bản tin (`getTID()`), địa chỉ là `from`, nên command trả lời sau được bằng `ctx.sendReply(rsp, from, tid)`. **Không cần đổi API nào.**
- `sendMessage` trả `true` không có nghĩa command còn sống (`worker.h`), nên command phiên không bao giờ được dừng.
- Callback ném exception thì command bị dừng (`worker.cpp:300-307`).
- `runBlocking` trả 0 khi không có pool, pool đầy hoặc đang tắt; khác 0 thì đúng một trong `onJobResult` / `onJobTimeout`. Job quá hạn vẫn chạy tiếp, kết quả bị bỏ (`Context.h:44-49`).
- Kết quả được gửi về worker **trước khi** pool hủy lambda (`worker.cpp:523`, `BlockingPool.cpp`), nên destructor của biến capture không phải chỗ hạ cờ "đang chạy" (T1).
- `Shutdown()` bỏ job đang xếp hàng, **chờ** job đang chạy, rồi mới `onShutdown` (`worker.cpp:681-691`).

```mermaid
flowchart LR
  subgraph MS["platform/messaging (Long)"]
    REG["registerFwMessages()<br/>registerFwSession(config)"]
    H["6 handler trên thread nhận"]
  end
  subgraph CM["platform/command (Hưng)"]
    S["FwSessionCommand<br/>ICommand, sống suốt"]
    CTL["FwControl<br/>cancel, jobRunning"]
    IF["IFirmwareStore<br/>(giao diện)"]
  end
  subgraph PL["BlockingPool (có sẵn)"]
    J["tối đa 1 job FW"]
  end
  subgraph TS["tests (Vân)"]
    MEM["MemFirmwareStore"]
    APP["fixture test (đóng vai main)"]
  end
  REG -- "create một lần" --> S
  H -- "sendMessage(ref, msg, from)" --> S
  S -- "runBlocking" --> J
  J --> IF
  MEM -. "hiện thực" .-> IF
  S --> CTL
  J --> CTL
  APP -- "đặt cancel" --> CTL
  S -- "requestRestart()" --> APP
```

## 2. Phạm vi

### 2.1 Trong phạm vi

| File | Mới/sửa | Người làm | Nội dung |
|---|---|---|---|
| `platform/command/IFirmwareStore.h` | mới | Hưng | giao diện, `FwStoreResult` |
| `platform/command/FwSessionCommand.h`, `.cpp` | mới | Hưng | command phiên, `FwSessionConfig`, `FwControl` |
| `platform/messaging/FwUpdateMessages.h`, `.cpp` | mới | Long | đăng ký factory, tạo command, handler |
| `tests/fw_mem_store.h`, `tests/fw_session_test.cpp` | mới | Vân | store giả, 11 ca |

Không sửa file có sẵn nào. Không chạm Makefile (`platform` và `tests` gom bằng `wildcard`; tên `.cpp` mới không trùng). Không có việc ở `worker`, `utils`, `message`.

Thứ tự: Hưng → Long → Vân (test cần `registerFwSession`). `platform/command/FwUpdate*` và `IFwImageSource.h` là của bước 3 (Long), Hưng không đụng.

### 2.2 Ngoài phạm vi

`server/server.cpp`, `FileFirmwareStore`, ini, `execv` (bước 4); `FwUpdateCommand` và mọi việc phía client (bước 3); `ARCHITECTURE.md`/`DESIGN-*`; xác thực, chữ ký (G5, đã hoãn theo QĐ-041).

### 2.3 Chỗ khác đề xuất và chỗ LLD chốt thêm

| Đề xuất | LLD | Lý do |
|---|---|---|
| 4.2: APPLY lặp khi APPLYING "trả OK" | Job apply **chưa** xong: thay TID chờ, trả lời một lần khi job xong. Đã xong: trả OK ngay | Trả OK trước khi biết kết quả có thể sai; cùng cách với DATA và START (4.1 cũng vẽ OK sau khi `apply` xong) |
| 4.2: không nói request đang chờ trả lời khi phiên bị hủy | DATA: `FAIL/NO_SESSION`. START (đang OPENING): `FAIL/WRONG_STATE` (Dũng chốt) | Trả BUSY thì client vừa bị ABORT sẽ tự thử lại và giành phiên. Bước 3 (bản 1.1) ánh xạ thành `SessionCancelled`. Reply này mất thì client gửi lại START, gặp BUSY rồi có thể mở phiên mới: chấp nhận |
| 4.4: app lấy `maxMsgSize()` truyền vào command | `registerFwSession` (messaging) làm việc đó | App chỉ gọi một hàm; `command` vẫn không include `messaging` |
| 5.5: sàn `chunk_max`, chưa có số | 64 byte (`kMinChunkSize`), Dũng chốt | Trần bản tin phải ≥ 90 byte, đủ cho mọi reply (lớn nhất 41) |
| 5.5: APPLYING có hạn, chưa có số | 150 s sau khi apply xong, Dũng chốt | Phải dài hơn khoảng 136 s client có thể chờ kể từ APPLY đầu (120 + 10 s, cộng hai nhịp mất), và ngắn hơn 180 s client khác chờ BUSY |
| 4.6: `boot_id` sinh khi tiến trình khởi động | `config.bootId`; bằng 0 thì command tự sinh trong `onStart` | Command tạo một lần lúc khởi động; test cần giá trị cố định |

## 3. Ràng buộc

- **C1** `FwSessionCommand.*`, `IFirmwareStore.h` không include `messaging`, `transport`; không dùng `std::thread`, `std::mutex`.
- **C2** Mọi trạng thái phiên là thành viên thường, chỉ chạm trên worker sở hữu. Thread khác chỉ chạm `FwControl` (atomic).
- **C3** Không bao giờ có hai lời gọi `IFirmwareStore` cùng lúc: chỉ phóng job khi `mJobId == 0 && !control->jobRunning`.
- **C4** Lambda job chỉ giữ giá trị và `shared_ptr` (store, control, token); không giữ `this`, `Context`, `CommandRef`.
- **C5** Không callback nào trả `CMD_STOP` hay để exception lọt ra.
- **C6** `next_offset` chỉ tăng trong `onJobResult` của job write thành công; không vượt `size`.
- **C7** Không dùng `offset`/`len` từ mạng trước khi qua kiểm biên viết theo dạng không tràn số.
- **C8** Không log theo từng khối; log do bản tin ngoài kích ra phải qua `CCLog::LogRateLimit`.
- **C9** Callback không chặn: mọi việc chạm store đi qua `runBlocking`.

## 4. Thiết kế chi tiết

### 4.1 `IFirmwareStore` — `platform/command/IFirmwareStore.h`

Guard `IFIRMWARE_STORE_H_CCPLATFORM`; chỉ include `<atomic>`, `<stddef.h>`, `<stdint.h>`.

```cpp
namespace CCCommand {
	enum class FwStoreResult : uint8_t { kOk = 0, kNoSpace, kIoError, kCrcMismatch, kCancelled };

	// Storage behind a firmware update. No method throws; each one reports a result.
	// begin/write/verify/apply/discard run on blocking-pool threads, never two at the same time;
	// consecutive calls may be on different threads. Every blocking call inside needs its own timeout.
	class IFirmwareStore {
		public:
			virtual ~IFirmwareStore() = default;
			// Prepare room for an image of size bytes (size > 0), dropping any previous staged image.
			virtual FwStoreResult begin(uint32_t size) = 0;
			// offset + len <= size of the last begin(), len > 0. data is valid during the call only.
			virtual FwStoreResult write(uint32_t offset, const uint8_t* data, size_t len) = 0;
			// Flush, read back the first size bytes and compare their CRC-32. Read in pieces of at most
			// 64 KiB and return kCancelled soon after cancel becomes true.
			virtual FwStoreResult verify(uint32_t size, uint32_t crc32, const std::atomic<bool>& cancel) = 0;
			// Make the verified image the one to boot, recording ver. All or nothing: any result other
			// than kOk means the old image is still the one to boot. Must bound its own run time below
			// the command's apply timeout (10 s): a late kOk is not seen by the command.
			virtual FwStoreResult apply(uint32_t ver) = 0;
			// Drop the staged image. Valid even if nothing is staged. Never touches an applied image.
			virtual FwStoreResult discard() = 0;
			// Called by the app on the main thread before the workers use the store.
			virtual uint32_t runningVersion() = 0;
	};
}
```

| Phương thức | Kết quả được phép | Ghi chú |
|---|---|---|
| `begin` | `kOk`, `kNoSpace`, `kIoError` | store eMMC thật có thể phải xóa lâu `[CẦN XÁC NHẬN: thời gian xóa; hạn 10 s có đủ không]` |
| `write` | `kOk`, `kNoSpace`, `kIoError` | |
| `verify` | `kOk`, `kCrcMismatch`, `kIoError`, `kCancelled` | phương thức duy nhất nhận cờ hủy |
| `apply`, `discard` | `kOk`, `kIoError` | |

`begin`, `write`, `apply`, `discard` không hủy được; `Shutdown()` chờ chúng xong. Command không gọi `runningVersion()`: app đọc một lần rồi đặt vào `config.runningVersion`.

### 4.2 `FwSessionCommand` — khai báo

Guard `FW_SESSION_COMMAND_H_CCPLATFORM`.

```cpp
namespace CCCommand {
	// Shared by the app, the session command and its store jobs.
	struct FwControl {
		std::atomic<bool> cancel{false};       // app sets it between MessageRouter::Stop() and Shutdown()
		std::atomic<bool> jobRunning{false};   // a store job is touching the store (or is queued)
	};

	struct FwSessionConfig {
		std::shared_ptr<IFirmwareStore> store;          // required
		std::shared_ptr<FwControl>      control;        // null: the command makes its own (no cancel)
		std::function<void()>           requestRestart; // on the worker; must only set a flag
		uint32_t runningVersion = 0;
		uint32_t bootId         = 0;                    // 0: random
		uint32_t maxImageSize   = 128u * 1024u * 1024u;
		uint16_t chunkMax       = CCMessage::kFwDefaultChunkSize;
		// Milliseconds. The defaults are the protocol values; only tests shorten them.
		uint64_t beginTimeoutMs = 10000, writeTimeoutMs = 5000, verifyTimeoutMs = 60000;
		uint64_t applyTimeoutMs = 10000, discardTimeoutMs = 5000;
		uint64_t silenceMs = 60000, verifiedWaitMs = 120000;
		uint64_t restartDelayMs = 500, applyingDeadlineMs = 150000;
		uint64_t closingPollMs = 1000, minOpenIntervalMs = 5000;
	};

	class FwSessionCommand : public ICommand {
		public:
			static constexpr uint16_t kMinChunkSize = 64;
			// min(configured, fwDataCapacity(maxMsgSize)); 0 if that is below kMinChunkSize.
			static uint16_t chunkMaxFor(uint16_t configured, int maxMsgSize);

			explicit FwSessionCommand(FwSessionConfig cfg);   // cfg.chunkMax already from chunkMaxFor
			int onStart(CCWorker::Context& ctx, const CCMessage::IMessage* initial) override;
			int onMessage(CCWorker::Context& ctx, const CCMessage::IMessage& msg, const Peer& from) override;
			int onTimeout(CCWorker::Context& ctx, uint64_t timerId) override;
			int onJobResult(CCWorker::Context& ctx, uint64_t jobId,
			                std::unique_ptr<CCWorker::JobResult> result) override;
			int onJobTimeout(CCWorker::Context& ctx, uint64_t jobId) override;
	};
}
```

Đợi APPLY 2 phút là **cố định** (QĐ-042, QĐ-043): `verifiedWaitMs` và các hạn khác chỉ để test rút ngắn; bước 4 không đưa chúng vào ini. `onReplyTimeout` không override (command không gửi request).

**Trường trạng thái** (private, khởi tạo khi IDLE)

| Trường | Kiểu | Ý nghĩa |
|---|---|---|
| `mState` | `FwState` | `kIdle` … `kFailed` |
| `mErr` | `FwErr` | lý do hỏng, chỉ có nghĩa ở FAILED |
| `mSession` | `uint64_t` | 0 = không có số phiên hợp lệ |
| `mVer`, `mSize`, `mCrc`, `mNext` | `uint32_t` | file đang giữ và số byte đã ghi |
| `mJobKind`, `mJobId` | enum, `uint64_t` | job **đang đợi kết quả**: None, Begin, Write, Verify, Apply, Discard |
| `mWriteLen` | `uint32_t` | độ dài khối đang ghi |
| `mPending` | `{bool has; uint64_t tid; Peer peer;}` | request chờ job xong mới trả lời (START, DATA, APPLY) |
| `mDiscardStarted` | `bool` | CLOSING đã phóng `discard` |
| `mSilenceTimer`, `mVerifiedTimer`, `mRestartTimer`, `mApplyTimer`, `mPollTimer` | `uint64_t` | 0 = chưa đặt |
| `mLastRx`, `mLastOpen`, `mHasOpened` | `steady_clock::time_point`, `bool` | hạn im lặng, khoảng cách mở phiên |
| `mRejectLog`, `mErrorLog` | `LogRateLimit` | chỉ trên worker |

**`onStart`:** nếu `control` null thì tạo mới; nếu `bootId == 0` thì lặp `secureRandom32()` tới khi khác 0. `secureRandom32` ném: bắt, lấy 32 bit thấp của `steady_clock` (ép khác 0), log WARN. Trả `CMD_CONTINUE`.

**Sinh `session`:** hai lần `secureRandom32()` ghép thành u64, lặp nếu ra 0. Ném exception: không mở phiên, trả `FAIL/BUSY`, log giới hạn. `session` không thay cho xác thực.

### 4.3 Trạng thái

```mermaid
stateDiagram-v2
  [*] --> IDLE
  IDLE --> OPENING: START hợp lệ
  FAILED --> OPENING: START hợp lệ, job cũ đã trả về
  OPENING --> RECEIVING: begin xong
  OPENING --> FAILED: begin lỗi, quá hạn, không xếp được
  RECEIVING --> VERIFYING: END và next = size
  RECEIVING --> FAILED: write lỗi, quá hạn
  VERIFYING --> VERIFIED: CRC khớp
  VERIFYING --> FAILED: CRC sai, đọc lỗi, quá hạn
  VERIFIED --> APPLYING: APPLY khớp
  APPLYING --> FAILED: apply lỗi, quá hạn, hết hạn khởi động lại, hoặc exception trước khi apply xong
  APPLYING --> APPLYING: exception khi đang chờ khởi động lại (chỉ ghi log)
  APPLYING --> [*]: app khởi động lại
  OPENING --> CLOSING: ABORT
  RECEIVING --> CLOSING: ABORT, im lặng 60 s
  VERIFYING --> CLOSING: ABORT
  VERIFIED --> CLOSING: ABORT, 2 phút không APPLY
  FAILED --> CLOSING: ABORT
  CLOSING --> IDLE: job cũ trả về, discard xong hoặc lỗi
```

### 4.4 Chuyển trạng thái theo bản tin

Ký hiệu: `OK` = `status OK, err NONE`; `F/X` = `status FAIL, err X`. "Chờ" = chưa trả lời, lưu TID và `from` vào `mPending` (ghi đè cái cũ).

**Điền trường reply:**
- START: `state`, `held_ver`, `held_crc` ở mọi reply (`held_*` = 0 khi IDLE); `session`, `chunk_max`, `next_offset` chỉ khi OK, khi lỗi để 0.
- DATA: `next_offset = mNext`. END: `next_offset`, `state`. APPLY, ABORT: `state`.
- STATUS: `OK` (riêng FAILED: `status OK, err = mErr`), `ver = runningVersion`, `boot_id`, `state`, `next_offset`, `size`, `held_ver`, `held_crc`. Không bao giờ có `session`. Không đổi trạng thái, không làm mới hạn nào.

**START** — trước hết `!isValid()` (`size == 0`) → `F/BAD_VALUE` ở mọi trạng thái. "Cùng file" là cùng `ver`, `size`, `crc32`.

| Trạng thái | Cùng file | File khác |
|---|---|---|
| IDLE, FAILED | xét "mở phiên" bên dưới | như bên trái |
| OPENING | chờ (thay TID và địa chỉ), không `begin` lần hai | `F/BUSY` |
| RECEIVING | OK + `session`, `chunk_max`, `next`; làm mới hạn im lặng | `F/BUSY`, không làm mới hạn |
| VERIFYING | OK + `session`, `chunk_max`, `next`, `state` | `F/BUSY` |
| VERIFIED | `F/WAIT_APPLY` + `state`, `held_ver`, `held_crc`; không có `session` | như bên trái |
| APPLYING, CLOSING | `F/BUSY` | `F/BUSY` |

Mở phiên (IDLE, FAILED), kiểm theo đúng thứ tự, sai thì giữ nguyên trạng thái:

1. `ver < runningVersion` → `F/OLD_VERSION`
2. `ver == runningVersion` → `F/SAME_VERSION` (QĐ-046)
3. `size > maxImageSize` → `F/TOO_LARGE`
4. `mJobId != 0` hoặc `jobRunning` → `F/BUSY`
5. `mHasOpened` và chưa đủ `minOpenIntervalMs` kể từ `mLastOpen` → `F/BUSY`

Đạt: đặt `mVer/mSize/mCrc`, `mNext = 0`, `mErr = NONE`, `mSession` mới, `mLastOpen`; sang OPENING; chờ; phóng `begin`. Trả lại phiên cũ không bị giới hạn 5 s.

**DATA**

| Trạng thái | `session` sai, hoặc `mSession == 0` | `session` đúng |
|---|---|---|
| IDLE, CLOSING | `F/NO_SESSION` | — (`mSession` đã là 0) |
| OPENING | `F/NO_SESSION` | — (chưa ai được biết số phiên) |
| RECEIVING | `F/NO_SESSION` | xem giả mã dưới |
| VERIFYING, VERIFIED, APPLYING | `F/NO_SESSION` | `offset < next`: OK; còn lại `F/BAD_LENGTH` hoặc `F/WRONG_STATE` theo giả mã |
| FAILED | `F/NO_SESSION` | `F/mErr`, `next` |

```text
onData(req):
  nếu mSession == 0 hoặc req.session != mSession        -> F/NO_SESSION
  nếu FAILED                                             -> F/mErr
  nếu RECEIVING: mLastRx = now
  len = data.size(); off = req.offset
  nếu KHÔNG (len > 0 && len <= chunkMax && off <= mSize && len <= mSize - off) -> F/BAD_LENGTH
  nếu off <  mNext                                       -> OK            (khối lặp, không ghi)
  nếu state != RECEIVING                                 -> F/WRONG_STATE
  nếu off >  mNext                                       -> F/BAD_OFFSET  (khối vượt trước)
  nếu mJobKind == Write                                  -> chờ (thay TID), không ghi lần hai
  mWriteLen = len; chờ
  launch Write(off, bản sao data); không phóng được      -> FAILED(STORE_FAIL), trả F/STORE_FAIL
```

**END**

| Trạng thái | `session` đúng |
|---|---|
| RECEIVING, `next < size` | `F/INCOMPLETE`, `next`, `state`; làm mới hạn im lặng |
| RECEIVING, `next == size` | sang VERIFYING, phóng `verify`; phóng được: OK `state=VERIFYING` ngay; không: FAILED, `F/STORE_FAIL` |
| VERIFYING, VERIFIED, APPLYING | OK + trạng thái hiện tại; không kiểm lần hai |
| FAILED | `status OK, err = mErr, state = FAILED` |
| IDLE, OPENING, CLOSING, hoặc `session` sai | `F/NO_SESSION` |

**APPLY** (không có `session`)

| Trạng thái | Xử lý |
|---|---|
| VERIFIED, `ver` và `crc32` khớp | hủy timer 2 phút, sang APPLYING, chờ, phóng `apply`; không phóng được: FAILED, `F/STORE_FAIL` |
| VERIFIED, không khớp | `F/APPLY_MISMATCH`; giữ file, không làm mới hạn |
| APPLYING, khớp | job apply chưa xong: chờ (thay TID); đã xong: OK `state=APPLYING`. Không áp dụng lần hai |
| APPLYING, không khớp | `F/APPLY_MISMATCH` |
| trạng thái khác | `F/WRONG_STATE` |

**ABORT**

| Trạng thái | Xử lý |
|---|---|
| IDLE | OK `state=IDLE` |
| OPENING, RECEIVING, VERIFYING, VERIFIED, FAILED | `enterClosing()`; OK `state=CLOSING` ngay |
| CLOSING | OK `state=CLOSING` |
| APPLYING (kể cả job apply chưa xong) | `F/WRONG_STATE` (QĐ-044) |

### 4.5 Job, token `jobRunning`, kết quả (đóng T1)

```cpp
// FwSessionCommand.cpp, inside an anonymous namespace: step 3 has its own JobResult types in the
// same CCCommand namespace, and two different types with one name would break the ODR.
struct FwJobToken {                       // held through shared_ptr: BlockingFn is copyable
	std::shared_ptr<FwControl> control;
	std::atomic<bool> released{false};
	explicit FwJobToken(std::shared_ptr<FwControl> c) : control(std::move(c)) { control->jobRunning.store(true); }
	void release() { if (!released.exchange(true)) control->jobRunning.store(false); }
	~FwJobToken() { release(); }          // only for a job dropped from the queue
};
struct FwJobResult : CCWorker::JobResult { FwStoreResult code; };
```

```text
launch(ctx, kind, op, timeoutMs) -> bool:        (đòi mJobId == 0 && !jobRunning)
  token = make_shared<FwJobToken>(control)
  fn = [token, store, control, op]:
         code = kIoError
         try { code = op(*store, *control) } catch (...) {}
         token->release()                        // TRƯỚC khi trả kết quả
         return FwJobResult{code}
  id = ctx.runBlocking(fn, timeoutMs)
  nếu id == 0: token->release(); return false
  mJobKind = kind; mJobId = id; return true
```

`released` bảo đảm destructor của lambda cũ (chạy **sau** khi kết quả đã về worker) không hạ cờ của job mới.

`onJobResult(id, r)`: `id != mJobId` thì bỏ qua. Lấy `kind`, đặt `mJobId = 0`, `mJobKind = None`; `r` không phải `FwJobResult` thì coi là `kIoError`. Ở CLOSING: bỏ kết quả, gọi `pumpClosing()`. Còn lại:

| Job | `kOk` | Lỗi |
|---|---|---|
| Begin | sang RECEIVING, đặt `mLastRx`, đặt timer im lặng, trả START đang chờ: OK | `kNoSpace` → FAILED(NO_SPACE); khác → FAILED(STORE_FAIL); trả `F/err` |
| Write | `mNext += mWriteLen`, `mLastRx = now`, log nếu qua mốc 10 %, trả DATA đang chờ: OK | như trên |
| Verify | sang VERIFIED, đặt timer 2 phút (không ai gia hạn) | `kCrcMismatch` → FAILED(CRC_MISMATCH); khác → FAILED(STORE_FAIL) |
| Apply | trả APPLY đang chờ: OK `state=APPLYING`, **rồi** đặt timer khởi động lại và hạn APPLYING (4.8) | FAILED(STORE_FAIL); trả `F/STORE_FAIL` |

`onJobTimeout(id)`: cùng bước đầu; ở CLOSING gọi `pumpClosing()`; còn lại FAILED(STORE_TIMEOUT) và trả `F/STORE_TIMEOUT` cho request đang chờ (nếu có). Job vẫn chạy, `jobRunning` còn bật, nên START bị BUSY tới khi nó trả về.

`enterFailed(err)`: hủy mọi timer trạng thái, `mState = kFailed`, `mErr = err`; giữ `mSession`, `mVer/mSize/mCrc`, `mNext`. Không tự `discard` (`begin` sau đó ghi đè; ABORT thì xóa). Trả request chờ (nếu có) do nơi gọi làm sau khi đổi trạng thái.

### 4.6 CLOSING (đóng T2, N1)

```text
enterClosing(ctx):
  nếu có mPending: DATA -> F/NO_SESSION ; START -> F/WRONG_STATE ; xóa mPending
  hủy timer trạng thái; mSession = 0; mState = CLOSING; mDiscardStarted = false
  pumpClosing(ctx)

pumpClosing(ctx):
  nếu mJobId != 0: return                                  // đợi onJobResult / onJobTimeout
  nếu control.jobRunning:                                  // job quá hạn, không còn sự kiện báo về
      nếu mPollTimer == 0: mPollTimer = startTimer(closingPollMs)
      return
  nếu !mDiscardStarted:
      mDiscardStarted = true
      nếu launch(Discard): return
      log giới hạn                                         // pool đầy/đã dừng: bỏ qua, về IDLE
  toIdle()
```

- `discard` không bao giờ chạy song song `write`/`verify`/`begin` (T2): chỉ phóng khi không còn job đợi **và** `jobRunning` đã hạ.
- `discard` lỗi, quá hạn hay không xếp được đều kết thúc ở IDLE (N1). Quá hạn: `jobRunning` còn bật nên poll tiếp; hạ rồi thì `toIdle`, không `discard` lần nữa.
- Vào CLOSING từ FAILED sau một job quá hạn đi đúng đường poll.
- `toIdle()`: xóa `mSession`, file đang giữ, `mNext`, `mErr`, `mPending`, mọi timer; **giữ** `mLastOpen`, `mHasOpened`.
- ABORT lúc VERIFYING không đặt `cancel` (cờ đó chỉ dành cho tắt hệ thống); phiên ở CLOSING tới khi `verify` xong, tối đa theo thời gian đọc file.

```mermaid
sequenceDiagram
  participant C as Client
  participant S as FwSessionCommand
  participant J as Pool + store
  C->>S: FW_DATA offset = next (TID 1)
  S->>J: write (jobRunning = true)
  C->>S: FW_DATA gửi lại (TID 2)
  Note over S: thay TID chờ, không ghi lần hai
  C->>S: FW_ABORT
  S-->>C: DATA TID 2: NO_SESSION
  S-->>C: ABORT: OK, CLOSING
  J-->>S: write xong (token đã hạ cờ)
  S->>J: discard
  J-->>S: xong
  Note over S: IDLE
```

### 4.7 Timer và hạn

| Timer | Đặt lúc | Hết hạn |
|---|---|---|
| Im lặng 60 s | vào RECEIVING | `idle = now - mLastRx`; `idle >= silenceMs` → `enterClosing`; chưa thì đặt lại phần còn lại |
| Đợi APPLY 2 phút | vào VERIFIED | `enterClosing` |
| Khởi động lại 500 ms | apply `kOk` | gọi hook (4.8) |
| Hạn APPLYING 150 s | apply `kOk` | `enterFailed(STORE_TIMEOUT)`, log ERROR |
| Poll CLOSING 1 s | `pumpClosing` | `mPollTimer = 0`, `pumpClosing` |

Hạn im lặng làm mới bởi: DATA đúng `session` ở RECEIVING, END đúng `session`, START cùng file, write xong. Không đặt lại timer cho từng khối (chỉ ghi `mLastRx`) để không dồn mục đã hủy trong heap. Mọi lần đổi trạng thái hủy timer của trạng thái cũ; `onTimeout` so id, không khớp thì bỏ qua.

Hạn job: begin 10 s, write 5 s, verify 60 s, apply 10 s, discard 5 s.

### 4.8 Khởi động lại: reply trước, hook sau

1. `onJobResult` của apply gọi `sendReply` (OK, APPLYING), sau đó mới `startTimer(restartDelayMs)` và `startTimer(applyingDeadlineMs)`.
2. Timer 500 ms: gọi `requestRestart()` trong `try/catch`; rỗng thì bỏ qua và log WARN. Hook chỉ được đặt cờ atomic; `main` (bước 4) dừng và `execv`.
3. Không khởi động lại: hết hạn APPLYING thì FAILED; lúc đó ABORT hoặc START mới được nhận.

Giới hạn đã biết (chấp nhận cho bản stub): apply quá hạn rồi về sau vẫn thành công thì server báo FAILED với `STORE_TIMEOUT`, không gọi hook, nhưng bản mới có thể được nạp ở lần khởi động sau. Vì vậy `STORE_TIMEOUT` sau APPLY nghĩa là "chưa rõ kết quả", không phải "chắc chắn còn bản cũ"; người vận hành hỏi lại version sau lần khởi động kế. Stub chỉ đổi tên và ghi một file nhỏ nên khó gặp. Store eMMC thật phải giữ hợp đồng của `apply` ở 4.1 (tự giới hạn thời gian, được hết hoặc không gì) thì mới hết giới hạn này; đưa vào đề xuất eMMC/U-Boot.

### 4.9 Exception và log

- Thân `onMessage`, `onTimeout`, `onJobResult`, `onJobTimeout` nằm trong `try { ... } catch (const std::exception&) / catch (...)`; luôn trả `CMD_CONTINUE`.
- Mọi reply đi qua một hàm `reply()` tự bắt exception của `sendReply` và coi như gửi hỏng. Nhờ vậy lỗi gửi reply sau khi `apply` đã xong không đẩy phiên sang FAILED và không làm mất bước đặt timer khởi động lại.
- Sau khi bắt: log giới hạn; nếu `mState` là OPENING, RECEIVING hoặc VERIFYING thì `enterFailed(STORE_FAIL)` và bỏ `mPending` (không gửi); nếu APPLYING thì theo dòng dưới; nếu VERIFIED mà `mVerifiedTimer == 0` (đặt timer hỏng) cũng `enterFailed(STORE_FAIL)`, để không giữ file vô hạn; nếu CLOSING thì bảo đảm có `mPollTimer`. Phần xử lý này cũng nằm trong `try` riêng. Nhờ vậy không kẹt ở trạng thái chờ một job chưa phóng. `mJobId` khác 0 được giữ; kết quả của nó tới sau bị bỏ qua về nội dung, chỉ xóa `mJobId`.
- APPLYING: nếu `mRestartTimer` hoặc `mApplyTimer` khác 0, tức apply đã xong và đang chờ khởi động lại, thì chỉ ghi log (giới hạn tần suất, `logError`) và **giữ trạng thái**: ảnh đã áp dụng thì server vẫn phải khởi động lại, chuyển FAILED sẽ hủy timer khởi động lại. Cả hai bằng 0 thì `enterFailed(STORE_FAIL)` và bỏ `mPending`. Hạn APPLYING còn đặt vẫn xử lý trường hợp không khởi động lại (4.8).
- Vì vậy `onJobResult`/`onJobTimeout` ở FAILED với `id == mJobId`: chỉ đặt `mJobId = 0`, không đổi gì.
- `sendReply` trả `false`: log giới hạn, không gửi lại (client sẽ gửi lại request).
- Log INFO khi đổi trạng thái và mỗi 10 % (`(uint64_t)mNext * 10 / mSize` đổi). Request bị từ chối: `mRejectLog`.

### 4.10 Đăng ký và chuyển bản tin — `platform/messaging/FwUpdateMessages.{h,cpp}`

Guard `FW_UPDATE_MESSAGES_H_CCPLATFORM`.

```cpp
namespace CCMessaging {
	// Factories of the 6 FW requests and 6 FW replies (both sides need them).
	void registerFwMessages();
	// Server side: creates the one FwSessionCommand and routes the 6 requests to it.
	// cfg.chunkMax is reduced to fit MessageRouter::maxMsgSize(). Returns an invalid ref and
	// registers no handler if store is null, the ceiling is below the floor, or create() fails.
	// Call once, after WorkerManagement::Init, MessageRouter::Init and setMaxMsgSize,
	// before opening an endpoint.
	CCCommand::CommandRef registerFwSession(CCCommand::FwSessionConfig cfg);
}
```

```text
registerFwSession(cfg):
  registerFwMessages()
  store null                                   -> LogPrint(ERROR), trả ref rỗng
  chunk = FwSessionCommand::chunkMaxFor(cfg.chunkMax, MessageRouter::maxMsgSize())
  chunk == 0                                   -> LogPrint(ERROR, "firmware update disabled ..."), ref rỗng
  cfg.chunkMax = chunk
  ref = WorkerManagement::create<FwSessionCommand>(nullptr, cfg); ref rỗng -> trả luôn
  với mỗi MsgID request FW: MessageRouter::registerHandler(id, [ref](msg, from) {
        if (!WorkerManagement::sendMessage(ref, std::move(msg), from)) log giới hạn })
  trả ref
```

- Phải đăng ký factory, nếu không router giải mã thành `IIPBaseMessage` và mất các trường.
- Handler không kiểm trường, không đọc trạng thái. Log trong handler dùng một `LogRateLimit` có `ILock` bảo vệ (nhiều thread nhận).
- Hàng đợi worker đầy thì `sendMessage` trả `false`, bản tin bị bỏ, client gửi lại.
- `onMessage` phân loại bằng `dynamic_cast` sang sáu lớp request; loại khác thì bỏ.
- Server không đăng ký tính năng thì `FW_*` bị bỏ ở `droppedNoHandler`.

### 4.11 Cờ hủy khi dừng hệ thống

| Câu hỏi | Trả lời |
|---|---|
| Ai giữ | app, qua `std::shared_ptr<FwControl>` đặt vào `config.control`; command và job giữ bản sao `shared_ptr` |
| Ai đặt | chỉ app (bước 2: test; bước 4: `main`) |
| Lúc nào | `MessageRouter::Stop()` → `control->cancel.store(true)` → `WorkerManagement::Shutdown()` → `MessageRouter::Close()` |
| Ai đọc | `verify` giữa các đoạn 64 KiB |
| Có đặt lại không | không; khởi động lại là tiến trình mới |

Không đặt cờ trong `onShutdown`: lúc đó `Shutdown()` đã chờ xong job. App quên đặt thì vẫn tắt đúng, chỉ chậm (chờ `verify` chạy hết). Command không override `onShutdown`: không gửi gì khi tắt, file tạm để `begin` lần sau ghi đè.

## 5. Kế hoạch test

### 5.1 Cách dựng

- `tests/fw_session_test.cpp` dùng `WorkerManagement` và `MessageRouter` **thật**, không mở socket: `MessageRouter::addChannel` một `IChannel` giả lưu mọi gói gửi ra (có lock). Request được `setTID`, `encode`, `stampWireLengthAndSeq` rồi đưa vào `MessageRouter::onReceive(channel, ...)`; reply được `decode` và tìm theo MsgID + TID (`waitUntil`). Đi qua đúng handler của Long.
- Fixture RAII: `WorkerConfig{numberWorker=1, blockingThreads=2}`; mặc định `runningVersion = fwVersion(1,0,0)`, `bootId = 7`, `minOpenIntervalMs = 0`, `chunkMax = 256`; dọn: `Stop`, đặt `cancel`, mở mọi cổng chặn của store, `Shutdown`, `Reset`.
- `IChannel` giả và các kiểu phụ của test nằm trong anonymous namespace (`router_test.cpp` đã có `FakeChannel`, `CaptureChannel`).
- `tests/fw_mem_store.h`, `MemFirmwareStore`: `std::vector<uint8_t>` trong RAM; `verify` tính `CCUtils::crc32`; đếm số lần gọi mỗi phương thức, ghi nhật ký thứ tự, `maxConcurrent`; cấu hình được kết quả trả về; cổng chặn cho `begin`/`write`/`verify`/`apply` (mutex + condition variable, tự mở sau 5 s để test không treo). Test được dùng `std::mutex`.
- Mọi ca đều `CHECK(store->maxConcurrent() <= 1)` (C3).

### 5.2 11 ca

| # | Tên | Kịch bản | Mong đợi |
|---|---|---|---|
| 1 | `fwsess_full_flow_to_verified` | START, các DATA, END, STATUS tới khi hết VERIFYING | `next` tăng đúng; VERIFIED; nội dung store bằng file; `held_*` đúng; `boot_id = 7` |
| 2 | `fwsess_duplicate_block_not_written_twice` | chặn write; gửi một khối hai lần (TID khác); mở; gửi lại lần ba | một lần `write`; chỉ TID mới nhất nhận reply; lần ba: OK, `next` không đổi |
| 3 | `fwsess_future_block_bad_offset` | gửi khối `offset > next` | `F/BAD_OFFSET`, `next` đúng, không `write` |
| 4 | `fwsess_data_bounds_rejected` | START `size=0`, `size > max`; DATA rỗng, `len = chunkMax+1`, `offset+len > size`, `offset = 0xFFFFFFF0` | `BAD_VALUE`, `TOO_LARGE`, bốn lần `BAD_LENGTH`; không `write`. Kèm `chunkMaxFor`: (1024, 2048) = 1024; (1024, 90) = 64; (1024, 89) = 0 |
| 5 | `fwsess_old_and_same_version_rejected` | START `ver` nhỏ hơn, rồi bằng bản đang chạy | `OLD_VERSION`, `SAME_VERSION`; `session = 0`; không `begin` |
| 6 | `fwsess_start_table` | cùng file / khác file ở OPENING (chặn begin), RECEIVING, VERIFYING (chặn verify), VERIFIED; thêm một fixture `minOpenIntervalMs` lớn: ABORT rồi START | OPENING: một `begin`, TID mới nhất được trả; RECEIVING, VERIFYING: cùng `session`; khác file `BUSY`; VERIFIED: `WAIT_APPLY` + `held_*`, `session = 0`; mở lại quá sớm `BUSY` |
| 7 | `fwsess_bad_crc_fails_and_apply_refused` | START với CRC sai, truyền đủ, END | STATUS: FAILED, `err = CRC_MISMATCH`; APPLY: `WRONG_STATE`; `apply` không được gọi |
| 8 | `fwsess_write_timeout_busy_until_job_returns` | `writeTimeoutMs=50`, chặn write; DATA; START cùng file; mở chặn; lặp START tới khi OK | DATA: `STORE_TIMEOUT`; STATUS FAILED; START: `BUSY` khi còn chặn; sau khi mở: OK, `begin` lần hai sau khi `write` đã về |
| 9 | `fwsess_abort_silence_and_verified_expiry` | ABORT ở IDLE, OPENING, RECEIVING, đang ghi, VERIFYING, VERIFIED, FAILED, APPLYING; `discard` trả lỗi một lần. Các nhánh ABORT dùng hạn mặc định; hai nhánh hết hạn dùng fixture riêng, `silenceMs=200`, `verifiedWaitMs=200` | OK rồi về IDLE (APPLYING: `WRONG_STATE`); request đang chờ nhận đúng mã ở 4.6; `discard` đứng sau `write` trong nhật ký; lỗi `discard` vẫn về IDLE; hết hạn thì về IDLE và `discard` được gọi (chỉ xét kết cục, không đòi bắt gặp trạng thái trung gian) |
| 10 | `fwsess_apply_once_reply_before_hook` | ở VERIFIED: APPLY sai `ver`, sai `crc`; chặn apply; APPLY đúng hai lần; mở; APPLY lần ba; `restartDelayMs=50`, `applyingDeadlineMs=1000` | hai lần `APPLY_MISMATCH`, vẫn VERIFIED; một lần `apply`; reply đứng trước hook trong nhật ký chung; lần ba: OK; hook đúng một lần; sau hạn: FAILED |
| 11 | `fwsess_shutdown_during_verify_is_fast` | `verify` giả lặp đợi `cancel` (trần 5 s); END; `Stop`, đặt `cancel`, `Shutdown` | `Shutdown` xong dưới 1 s; `verify` trả `kCancelled` |

Ca 8 và 11 không phụ thuộc thời gian dài: job bị chặn bằng cổng do test mở; chỉ cần `writeTimeoutMs` ngắn và mốc trên rộng.

Test fail trên code cũ theo nghĩa không biên dịch được (chức năng mới).

### 5.3 Lệnh chạy riêng 11 ca (trong WSL)

`test_main` chỉ nhận một tên mỗi lần:

```bash
cd /mnt/c/Works/ccplatform && make -C tests build/run_tests_plain && cd tests && \
for t in full_flow_to_verified duplicate_block_not_written_twice future_block_bad_offset \
         data_bounds_rejected old_and_same_version_rejected start_table \
         bad_crc_fails_and_apply_refused write_timeout_busy_until_job_returns \
         abort_silence_and_verified_expiry apply_once_reply_before_hook \
         shutdown_during_verify_is_fast; do ./build/run_tests_plain fwsess_$t || exit 1; done
```

Với ASan/TSan: thay `plain` bằng `asan`, `tsan`; không chạy song song. Mức chạy theo Lang cho phép.

### 5.4 Kiểm layering (không được có kết quả)

```bash
grep -nE '#include .*(messaging|transport)/' platform/command/FwSessionCommand.* platform/command/IFirmwareStore.h
grep -nE 'std::(thread|mutex|condition_variable)' platform/command/FwSessionCommand.* platform/messaging/FwUpdateMessages.*
grep -rn 'FwSessionCommand\|IFirmwareStore' platform/worker platform/transport platform/message
```

## 6. Thứ tự commit dự kiến

Mỗi commit theo `AGENTS.md` §4 (`Task:`, `Status:`, `Verify:`, `Agent:`).

1. `Docs: LLD fw-update step 2`
2. `Command: firmware store interface and session command` (Hưng)
3. `Messaging: register FW messages and route them to the session` (Long)
4. `Tests: firmware session tests with in-memory store` (Vân; có thể gộp với 2–3 nếu Quân muốn mỗi commit có test)

## 7. Điểm mở

- `[CẦN XÁC NHẬN: thời gian begin/write trên eMMC thật; hạn 10 s / 5 s có đủ không]` — không chặn bước 2.
- `[CẦN XÁC NHẬN: thời gian board khởi động]` — liên quan hạn APPLYING và hạn hỏi của client.
- Phối hợp với bước 3: `FwUpdateMessages.{h,cpp}` do bước này tạo, client dùng lại `registerFwMessages()`; bước 3 không tạo file trùng tên. Client coi `WRONG_STATE` của START là "phiên bị hủy" (đã có ở LLD bước 3 bản 1.1).
- Rủi ro G5 ở mục 5.4 của đề xuất giữ nguyên, không có gì thêm.

## 8. Duyệt

**Đạt có sửa** — Dũng, 24/12/2026, bản 1.1. Đọc đối chiếu với đề xuất bản 5 và code; chưa build, chưa chạy gì.

- **Kiến trúc:** nằm trong phần Lang đã duyệt (QĐ-045). Không đổi layering, mô hình thread, API công khai, định dạng bản tin hay build.
- **Hiện thực được với API hiện có:** `sendMessage` giữ bản tin và `Peer` (`worker.cpp:767-775`); reply trễ theo TID (`Context.h:41`); một kết quả cho mỗi job (`worker.cpp:360-369`, `:406-411`); kết quả về trước khi lambda bị hủy (`worker.cpp:523`, `BlockingPool.cpp:96-102`) nên token `released` là cần; `Shutdown` chờ pool rồi mới `onShutdown` (`worker.cpp:689-691`).
- **Phát hiện của Tú:** phần phía server (T1, T2, T3, T7, T8, T9, N1, N4) giữ đúng.

| Điểm | Phán quyết |
|---|---|
| (a) START chờ `begin` bị ABORT: `WRONG_STATE`; DATA đang chờ: `NO_SESSION` | Đồng ý. DATA đi theo luật "tự START lại một lần" đã duyệt |
| (b) Sàn `chunk_max` 64 byte | Đồng ý |
| (c) Hạn APPLYING 150 s | Đồng ý; nằm giữa 136 s và 180 s của client |
| (d) APPLY lặp khi job chưa xong: thay TID, trả lời một lần | Đồng ý. Khớp hình 4.1 của đề xuất (OK sau `apply`). Client gửi 3 lần × 5 s, dài hơn hạn job 10 s |
| (e) `registerFwSession` tự lấy `maxMsgSize()` | Đồng ý; `command` vẫn không include `messaging` |
| (f) `boot_id` từ cấu hình, 0 thì tự sinh | Đồng ý. App thật luôn để 0; giá trị cố định chỉ dùng cho test |
| (g) `apply` quá hạn rồi vẫn thành công | Chấp nhận cho stub; ghi ở 4.8 và thành hợp đồng của `apply` ở 4.1 |
| (h) `FwSessionCommand`, `IFirmwareStore.h`: Hưng; `FwUpdateMessages`: Long | Đồng ý, đúng đề xuất 5.1 |

Sửa ở bản 1.1: hợp đồng `apply`/`discard`; anonymous namespace; hàm `reply()` bọc exception; VERIFIED thiếu timer; ca 4 thêm `chunkMaxFor`; ca 9 tách fixture hết hạn; ca 10 nới hạn lên 1000 ms.
