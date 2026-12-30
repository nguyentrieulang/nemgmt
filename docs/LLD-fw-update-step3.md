# LLD — Nâng cấp firmware, bước 3: command phía client

| | |
|---|---|
| Phiên bản | 1.2 (24/12/2026), Lan soạn; Dũng duyệt **Đạt có sửa** bản 1.1 (mục 8) |
| Lịch sử | 1.2 (24/12/2026), sau review code của Tú, 24/12/2026: mốc tiến độ sau lần START lại, giới hạn START lại sau HeldProbe, "chờ nốt" mà `ver`/`boot_id` đổi, và các điểm chốt khi hiện thực (mục 4.3–4.5, 5.2) |
| Đề xuất / HLD | `docs/DE-XUAT-KT-fw-update.md` bản 5: mục 4.1–4.6, 5.5, 6 (bước 3). Duyệt: Lang, QĐ-045. Chốt liên quan: QĐ-041 đến QĐ-046 |
| Code nền | `main` tại `1c16595` (đã có bước 1: `crc32`, `Fw*Request`, `Fw*Reply`) |
| Nhánh thực hiện | `main` (QĐ-030) |
| Mẫu | `docs/LLD-fw-update-step1.md`; `platform/command/SetGpioCommand.*` |
| Chạm kiến trúc hệ thống | Có (command phía client, đã duyệt ở QĐ-045). LLD không thêm thread, không đổi layering, API platform, định dạng bản tin, `Makefile`/`SUBDIRS` |
| Tương thích | Tương thích ngược: chỉ thêm file |

## 1. Bối cảnh cần biết

- Command chỉ chạy trên worker sở hữu nó. Callback dùng ở đây: `onStart`, `onMessage` (reply), `onReplyTimeout`, `onTimeout` (timer), `onJobResult`, `onJobTimeout`. Không có `onReply`/`onTimer`.
- `ctx.sendRequest` cấp TID mới cho **mỗi** lần gửi; đúng một trong `onMessage` hoặc `onReplyTimeout` chạy. Reply đến trễ bị bỏ trước khi tới command (`MessageRouter.cpp:291`, `TxLedger::matchReply`). Trả 0 nếu gửi hỏng.
- `ctx.runBlocking` trả 0 khi không có pool hoặc hàng đầy; lambda chỉ giữ bản sao giá trị, không giữ `this`. Job quá hạn không bị hủy.
- Router chỉ giải mã đúng lớp reply khi MsgID đã `registerMessage`; chưa đăng ký thì ra `IIPBaseMessage` trần. Bước 3 không đi qua router (kênh giả), việc đăng ký thuộc bước 4 (mục 2.3).
- `CCWorker::ISender`, `TidTable::find`, `WorkerManagement::deliverReply` đều công khai: test dựng được kênh giả không cần socket.
- Reply lỗi `FW_*` vẫn đủ trường; `err`/`state` lạ được giữ nguyên khi giải mã.

## 2. Phạm vi

### 2.1 Trong phạm vi
`FwUpdateCommand` (máy trạng thái START → DATA → END → STATUS → APPLY → STATUS), giao diện nguồn ảnh `IFwImageSource`, kiểu cấu hình và kết luận, 11 ca test với server giả.

### 2.2 Ngoài phạm vi
`client/client.cpp`, đọc file thật, đăng ký reply vào router, mọi thứ phía server (bước 2), `FW_ABORT` từ client (client không tự ABORT, QĐ-042).

### 2.3 Chỗ khác đề xuất và chỗ LLD chốt thêm

| Đề xuất | LLD | Lý do |
|---|---|---|
| 5.1: `FwUpdateCommand.{h,cpp}` | Thêm `FwUpdateTypes.h` và `IFwImageSource.h` | Theo khuôn `DeviceCommandTypes.h`; app và test dùng chung |
| 4.6: ở `boot_id = b0`, mọi `state` "còn lại" là CHƯA ÁP DỤNG | `state` lạ (ngoài 0–7) thì hỏi tiếp | `state` lạ không phải lỗi giao thức (luật bước 1). Hết hạn vẫn ra `NotRebooted` |
| 5.5: xét `ver = v1` trước `boot_id` | `ver = v1` đi nhánh cửa sổ ổn định kể cả khi `boot_id = b0` | `b0` có thể được lấy sau khi client khác đã áp dụng |
| 4.5 không nêu số lần gửi lại START/END/STATUS, hạn chờ kiểm, số lần START lại khi server khởi động lại | `controlTries = 5`, `statusMisses = 10`, `verifyDeadline = 120 s`, `maxRebootRestarts = 3` (Dũng chốt) | Không để client lặp vô hạn. START phải chờ được lâu hơn job `begin` 10 s của server: 5 × 3 s = 15 s |
| 4.6: đang chờ nốt mà mất reply là "không liên lạc được" | Cho mất tối đa 2 nhịp liền (`graceMisses = 2`), nhịp thứ ba mới là `Unreachable` | UDP mất một gói là chuyện thường; server khởi động lại vẫn lộ qua `boot_id` nên không có nguy cơ báo nhầm đã nâng cấp. Đặt 0 là đúng nguyên văn đề xuất |
| 4.1 không nói `END` mất hẳn | Hết lượt `END` thì hỏi `STATUS`; `state = RECEIVING` thì gửi `END` lại | `STATUS` là nguồn trả lời cuối |
| Không nói đọc file ở đâu | Luôn đọc và tính CRC trong `runBlocking` | Một đường duy nhất cho nguồn RAM và file; thêm một lượt qua pool mỗi khối (ước tính nhỏ so với 7,3 ms, đo ở bước 4) |

Version bằng bản đang chạy bị từ chối với `SAME_VERSION` (đã chốt, QĐ-046); LLD chỉ ánh xạ nó sang `AlreadyAtVersion`.

## 3. Ràng buộc

- **C1** Các file mới không include `transport`, `messaging`.
- **C2** Mỗi lúc đúng **một** việc đang chờ: một request, hoặc một timer, hoặc một job. Vì vậy không bao giờ có hai `FW_DATA` cùng đang bay và không cần `cancelTimer`.
- **C3** Callback không đọc nguồn ảnh, không tính CRC, không chặn.
- **C4** `done` được gọi đúng một lần rồi trả `CMD_STOP`; hệ thống `Shutdown` trước đó thì không gọi.
- **C5** Mọi thời hạn và số lần thử là tham số cấu hình; không hằng số thời gian nào trong `.cpp`.
- **C6** Không ghi log từng khối; chỉ khi đổi pha, mỗi 10 %, và khi kết luận.
- **C7** Không tự gửi `FW_ABORT`.
- **C8** Thân mọi callback nằm trong `try/catch`; có exception thì `finish(LocalError)`. Nếu để lọt ra, worker dừng command (`worker.cpp:300-307`) mà `done` không bao giờ được gọi, trái C4. Exception từ `done` cũng bị bắt và ghi log.
- **C9** Kiểu phụ trong `.cpp` (các `JobResult`) nằm trong anonymous namespace, tránh trùng tên với `FwSessionCommand.cpp`.

## 4. Thiết kế chi tiết

### 4.1 File, người làm

| File | Loại | Người làm |
|---|---|---|
| `platform/command/IFwImageSource.h` | mới | Long |
| `platform/command/FwUpdateTypes.h` | mới | Long |
| `platform/command/FwUpdateCommand.h`, `.cpp` | mới | Long |
| `tests/fw_client_sim.h` | mới | Vân |
| `tests/fw_client_test.cpp` | mới | Vân |

Không sửa `Makefile` nào (`platform/command` và `tests/` gom bằng `wildcard`).

Đề xuất 5.1 (đã duyệt) giao `FwUpdateCommand` cho Long; `00_quan-ly/phan-cong.md` xếp `platform/command` cho Hưng. Dũng xác nhận ngoại lệ: Long sở hữu đúng bốn file `platform/command` ở bảng trên; `FwSessionCommand.*` và `IFirmwareStore.h` (bước 2) là của Hưng.

```mermaid
classDiagram
  class ICommand
  class FwUpdateCommand {
    mã nằm ở platform/command
    máy trạng thái client
  }
  class FwUpdateConfig {
    ver, nguồn ảnh, trần khối
    FwUpdateTiming
  }
  class IFwImageSource {
    <<giao diện>>
    size()
    read(offset, out, n)
  }
  class FwReport {
    FwOutcome và thông tin kèm
  }
  class BanTin["Fw*Request / Fw*Reply (bước 1)"]
  class RamImageSource {
    trong tests
  }
  class FakeFwChannel {
    trong tests, là ISender và server giả
  }
  ICommand <|-- FwUpdateCommand
  FwUpdateCommand --> FwUpdateConfig
  FwUpdateConfig --> IFwImageSource
  FwUpdateCommand ..> FwReport : báo qua done
  FwUpdateCommand ..> BanTin
  IFwImageSource <|.. RamImageSource
  FakeFwChannel ..> BanTin
```

### 4.2 Khai báo

```cpp
// IFwImageSource.h
#ifndef IFW_IMAGE_SOURCE_H_CCPLATFORM
#define IFW_IMAGE_SOURCE_H_CCPLATFORM
#include <stddef.h>
#include <stdint.h>

namespace CCCommand {
	// Firmware image bytes. size() is constant and read() may block. Both are called on
	// blocking-pool threads, never two at a time by one command.
	class IFwImageSource {
		public:
			virtual ~IFwImageSource() = default;
			virtual uint32_t size() = 0;
			// Reads exactly n bytes at offset into out; false on any error.
			virtual bool read(uint32_t offset, uint8_t* out, size_t n) = 0;
	};
}
#endif
```

```cpp
// FwUpdateTypes.h  (include <atomic>, <functional>, <memory>, IFwImageSource.h, ../message/FwMsgIds.h)
namespace CCCommand {
	struct FwUpdateTiming {                 // milliseconds unless noted
		uint64_t startTimeoutMs  = 3000;
		uint64_t dataTimeoutMs   = 500;
		uint64_t endTimeoutMs    = 3000;
		uint64_t applyTimeoutMs  = 5000;
		uint64_t statusTimeoutMs = 1000;
		uint64_t pollMs          = 2000;    // STATUS period, verify and confirm
		uint64_t busyRetryMs     = 2000;
		uint64_t busyGiveUpMs    = 180000;
		uint64_t noProgressMs    = 60000;
		uint64_t verifyDeadlineMs  = 120000;
		uint64_t confirmDeadlineMs = 120000;  // from the first APPLY
		uint64_t stableMs        = 10000;
		uint64_t hashTimeoutMs   = 60000;     // job: CRC of the whole image
		uint64_t readTimeoutMs   = 10000;     // job: one chunk
		int dataSends         = 11;           // 1 + 10 resends, then START again
		int controlTries      = 5;            // START, END, STATUS probe; 5 x 3 s outlasts the server's 10 s begin
		int applySends        = 3;            // total, confirm phase included
		int statusMisses      = 10;           // consecutive, verify phase
		int maxRebootRestarts = 3;
		int graceMisses       = 2;            // consecutive lost STATUS allowed past confirmDeadlineMs
	};

	struct FwUpdateConfig {
		uint32_t ver = 0;                                   // version of the image
		std::shared_ptr<IFwImageSource> source;
		uint16_t chunkLimit = CCMessage::kFwMaxDataSize;    // app: fwDataCapacity(own max msg)
		std::shared_ptr<std::atomic<bool>> cancel;          // optional; set before Shutdown()
		FwUpdateTiming timing;
	};

	enum class FwOutcome : uint8_t {
		Upgraded, AlreadyAtVersion,                                  // success
		NotUpgraded, ApplyFailed, NotApplied, NotRebooted,
		Unreachable, Unstable,
		OtherImageHeld,      // server holds a different image: operator decides
		SessionCancelled,    // session gone while verifying / before APPLY
		SessionLost,         // second NO_SESSION with the same boot_id
		OldVersion, ServerBusy, Rejected, TransferFailed, Stalled, VerifyFailed,
		LocalError,          // bad config, source or job failure
		ProtocolError        // reply values that make no sense
	};
	const char* fwOutcomeName(FwOutcome o);

	// Fields not known yet stay 0 / kNone / kIdle.
	struct FwReport {
		FwOutcome outcome = FwOutcome::LocalError;
		CCMessage::FwErr   err = CCMessage::FwErr::kNone;       // last err from the server
		CCMessage::FwState state = CCMessage::FwState::kIdle;   // last state from the server
		uint32_t targetVer = 0;
		uint32_t fileCrc32 = 0;
		uint32_t runningVer = 0;   // last ver from STATUS
		uint32_t bootId = 0;       // last boot_id from STATUS
		uint32_t heldVer = 0;
		uint32_t heldCrc = 0;
		uint32_t ackedBytes = 0;
	};
}
```

```cpp
// FwUpdateCommand.h
namespace CCCommand {
	// Drives one firmware update and reports the outcome once through done, on the worker
	// thread. done must be short and must not block. Not called if the system shuts down first.
	class FwUpdateCommand : public ICommand {
		public:
			using Done = std::function<void(const FwReport&)>;
			FwUpdateCommand(Peer to, FwUpdateConfig cfg, Done done);
			int onStart       (CCWorker::Context& ctx, const CCMessage::IMessage* initial) override;
			int onMessage     (CCWorker::Context& ctx, const CCMessage::IMessage& msg, const Peer& from) override;
			int onTimeout     (CCWorker::Context& ctx, uint64_t timerId) override;
			int onReplyTimeout(CCWorker::Context& ctx, uint64_t tid) override;
			int onJobResult   (CCWorker::Context& ctx, uint64_t jobId, std::unique_ptr<CCWorker::JobResult> result) override;
			int onJobTimeout  (CCWorker::Context& ctx, uint64_t jobId) override;
		private:
			// private: enum class Phase, helpers of 4.3–4.6 and their fields.
	};
}
```

App và test tạo bằng `WorkerManagement::create<FwUpdateCommand>(nullptr, to, cfg, done)`.

### 4.3 Khung: pha, gửi, chờ

`Phase`: `Hashing, Start, BootProbe, Reading, Data, SessionProbe, End, Verify, HeldProbe, Apply, Confirm`. Pha cho biết đang chờ reply/job **của việc gì**; `Start`, `Verify`, `Confirm` còn có lúc chờ timer (nghỉ giữa hai lần hỏi).

```text
send(phase, req, timeout):
    mPhase = phase; mSentAt = now
    mTid = ctx.sendRequest(req, to, timeout)
    nếu mTid == 0: mTimer = ctx.startTimer(timeout)   // gửi hỏng = mất gói, onTimeout xử lý như hết hạn
    nếu cả hai bằng 0: finish(LocalError)

later(phase, ms):  mPhase = phase; mTid = 0; mTimer = ctx.startTimer(ms)

onMessage(msg):    nếu msg không phải IIPBaseMessage hoặc getTID() != mTid: bỏ qua
                   mTid = 0
                   nếu msg không đúng lớp reply của pha (dynamic_cast hỏng): coi như mất gói
                       (startTimer(timeout của pha), để onTimeout xử lý)
onReplyTimeout(t): nếu t != mTid: CMD_CONTINUE; mTid = 0; lost(mPhase)
onTimeout(id):     nếu id != mTimer: CMD_CONTINUE; mTimer = 0
                   nếu đang nghỉ (BUSY / giữa hai STATUS): gửi bản tin kế; ngược lại lost(mPhase)
```

Reply cũ đến trễ không tới được command (TID đã hết hạn), và mỗi lúc chỉ một request chờ (C2), nên không thể gửi trùng hai khối. Nếu server đã ghi khối nhưng ACK mất, client gửi lại cùng offset, server trả OK kèm `next_offset` (mục 4.2 đề xuất).

**Job.** `onStart`: thiếu `source`/`done` thì `LocalError`; ngược lại pha `Hashing`:

```text
job hash (bắt: source, cancel):
    size = source->size(); size == 0 -> lỗi
    đọc từng đoạn 64 KiB, crc = crc32Update(crc, ...); thấy cancel giữa hai đoạn -> lỗi
    trả {ok, size, crc}
job read (bắt: source, offset, n): trả {ok, offset, vector n byte}
```

`runBlocking` trả 0, `onJobTimeout`, `JobError` hoặc `ok == false` đều là `LocalError`. Job quá hạn thì command dừng nên không có job thứ hai đọc song song; `source` sống nhờ `shared_ptr`. Khối đã đọc được giữ lại để gửi lại, không đọc lần nữa.

### 4.4 Máy trạng thái: từ START tới APPLY

```mermaid
stateDiagram-v2
  [*] --> Hashing
  Hashing --> Start: có size, crc
  Start --> Start: hết hạn (còn lượt) / BUSY, nghỉ 2 s
  Start --> BootProbe: OK
  Start --> HeldProbe: WAIT_APPLY, đúng file
  BootProbe --> Reading: next nhỏ hơn size
  BootProbe --> End: next = size
  BootProbe --> Verify: state VERIFYING
  Reading --> Data: job xong
  Data --> Data: hết hạn, gửi lại cùng offset
  Data --> Reading: OK / BAD_OFFSET
  Data --> Start: hết lượt gửi
  Data --> SessionProbe: NO_SESSION, WRONG_STATE
  Data --> End: next = size
  End --> SessionProbe: NO_SESSION
  End --> Reading: INCOMPLETE
  End --> Verify: OK / hết lượt
  SessionProbe --> Start: được START lại (một lần mỗi boot)
  Verify --> Verify: VERIFYING, nghỉ 2 s
  Verify --> End: RECEIVING
  Verify --> Apply: VERIFIED đúng file
  HeldProbe --> Apply: VERIFIED đúng file
  HeldProbe --> Start: VERIFYING, RECEIVING (nghỉ 2 s, có giới hạn)
  HeldProbe --> HeldProbe: state lạ, hỏi lại
  Verify --> Confirm: APPLYING đúng file
  Apply --> Apply: hết hạn (còn lượt)
  Apply --> Confirm: có reply hoặc hết lượt
  Confirm --> Apply: b0, VERIFIED, còn lượt
  Confirm --> [*]: có kết luận (mục 4.5)
```

Mọi pha đều có lối ra `finish(...)` theo các bảng dưới. "File mình" nghĩa là `held_ver == cfg.ver && held_crc == crc`.

**Start** (`FwStartRequest(ver, size, crc)`, hạn 3 s). `mBusySince` đặt ở reply BUSY đầu tiên của đợt, xóa khi nhận reply khác; lúc xóa thì cộng cả đợt BUSY vào `lastProgress`, nếu không DATA đầu tiên sau 60 s BUSY sẽ thành `Stalled` ngay. Khi đang nối lại, `noProgressMs` cũng không tính thời gian server đã trả BUSY (tính từ BUSY đầu tới BUSY cuối của đợt), kể cả khi một START trong đợt bị mất.

| Sự kiện | Hành động |
|---|---|
| hết hạn, chưa từng có phiên | gửi lại; đủ `controlTries` lần liền thì `Unreachable` |
| hết hạn, đang nối lại giữa lúc truyền | gửi lại tới khi quá `noProgressMs` (không tính thời gian BUSY) kể từ `lastProgress` thì `Unreachable`. Server khởi động lại có thể mất hơn 15 s |
| OK, `next_offset > size` hoặc `chunk_max = 0` hoặc `chunkLimit = 0` | `ProtocolError` (`chunkLimit = 0` là `LocalError`) |
| OK | lưu `session`, `chunk = min(chunk_max, chunkLimit, kFwMaxDataSize)`, `offset = next_offset`, `verifying = (state == VERIFYING)` → `BootProbe`. `state` khác, kể cả lạ, đi đường DATA |
| OK, `session` khác phiên trước khi đang truyền, không phải START lại từ SessionProbe | đánh dấu để BootProbe xét: đây là lần START lại trong boot (xem dưới) |
| `BUSY` | quá `busyGiveUpMs` kể từ `mBusySince` thì `ServerBusy`; không thì `later(Start, busyRetryMs)` |
| `WAIT_APPLY`, file mình | → `HeldProbe` |
| `WAIT_APPLY`, khác file | `OtherImageHeld` (kèm `held_ver`, `held_crc`); không thử lại |
| `OLD_VERSION` / `SAME_VERSION` | `OldVersion` / `AlreadyAtVersion`, dừng ngay |
| `WRONG_STATE` | `SessionCancelled`, không tự thử lại: có ABORT khi server đang mở phiên (LLD bước 2, mục 4.6) |
| lỗi khác (`BAD_VALUE`, `TOO_LARGE`, `NO_SPACE`, `STORE_*`, lạ) | `Rejected` kèm `err` |

**BootProbe** (`STATUS`): có reply thì `boot = boot_id`; nếu trước đó đã biết `boot` và giá trị mới khác, tức server khởi động lại trong lúc DATA/START bị mất, thì xử lý như dòng đầu của bảng SessionProbe (đếm vào `maxRebootRestarts`, xóa mốc tiến độ, xóa cờ "đã dùng") nhưng không START lần nữa vì phiên vừa mở đã là phiên mới.

Nếu `boot_id` không đổi mà START vừa mở thẳng một phiên có `session` khác trong lúc đang truyền (phiên mất khi cả `dataSends` lần gửi một khối đều mất, nên không qua SessionProbe), thì đó là **lần START lại duy nhất trong boot này**: đánh dấu cờ "đã dùng" và xóa mốc tiến độ (`mResetProgress = true`, `mLastProgressMs = now`), nếu không client báo `Stalled` sau `noProgressMs` dù dữ liệu vẫn chạy. Cờ đã dùng rồi mà lại như vậy thì `SessionLost`; phiên vừa mở trên server tự hết hạn im lặng, client không ABORT.

`verifying` → `Verify`; `offset == size` → `End`; còn lại → `Reading`. Mất `controlTries` lần: `Unreachable`.

**Data** (`FwDataRequest(session, offset, khối)`, hạn 500 ms). Trước mỗi lần gửi: quá `noProgressMs` kể từ `lastProgress` thì `Stalled`. `lastProgress` chỉ đặt lại khi `offset` vượt mốc cao nhất từng đạt (và ở lần DATA đầu tiên, sau khi server khởi động lại, hoặc sau lần START lại trong cùng boot). Khi thấy server khởi động lại hoặc dùng lần START lại, client đặt ngay `mResetProgress = true` và `lastProgress = now`; lần gửi DATA kế tiếp lấy `offset` hiện tại làm mốc cao nhất.

| Sự kiện | Hành động |
|---|---|
| hết hạn | gửi lại **cùng offset** (TID mới); đủ `dataSends` lần cho khối này thì `Start` (nối lại phiên) |
| OK, `offset < next <= size` | `offset = next`, xóa đếm; `next == size` → `End`, không thì `Reading` |
| OK, `next == offset` | coi như một lần mất (tính vào `dataSends`) |
| OK hoặc `BAD_OFFSET`, `next < offset`; `BAD_OFFSET`, `next > offset` | đồng bộ: `offset = next`, đọc lại khối; chặn lặp bằng `noProgressMs` |
| `BAD_OFFSET`, `next == offset`, hoặc `next > size` | `ProtocolError` |
| `NO_SESSION`, `WRONG_STATE` | → `SessionProbe` |
| `BAD_LENGTH` | `ProtocolError` |
| lỗi khác | `TransferFailed` kèm `err` |

**SessionProbe** (`STATUS`; mất `controlTries` lần: `Unreachable`):

| Reply | Hành động |
|---|---|
| `boot_id != boot` | server đã khởi động lại: quá `maxRebootRestarts` thì `SessionLost`; không thì xóa mốc tiến độ, `Start` |
| `boot_id == boot`, chưa START lại lần nào | đánh dấu đã dùng, xóa mốc tiến độ (`mResetProgress = true`, `lastProgress = now`), `Start` |
| `boot_id == boot`, đã dùng | `SessionLost` (kèm `state`, `err`). Không giành lại phiên mãi |

Cờ "đã dùng" không bao giờ xóa trong một boot; chỉ xóa khi `boot_id` đổi.

**End** (`FwEndRequest(session)`, hạn 3 s):

| Sự kiện | Hành động |
|---|---|
| hết hạn | gửi lại; đủ `controlTries` → `Verify` |
| OK (mọi `state`), `WRONG_STATE` | → `Verify` |
| `INCOMPLETE`, `next < size` | `offset = next` → `Reading` |
| `NO_SESSION` | → `SessionProbe` |
| lỗi khác | `TransferFailed` kèm `err` |

**Verify** (`STATUS` mỗi `pollMs`; hạn `verifyDeadlineMs` từ lúc vào pha, quá thì `VerifyFailed` với `state` cuối). Mất `statusMisses` lần liền: `Unreachable`. Xét theo thứ tự:

| Reply | Hành động |
|---|---|
| `ver == cfg.ver` | `AlreadyAtVersion` |
| `VERIFYING`, `RECEIVING`, `FAILED` mà khác file | `SessionCancelled`: phiên của mình đã bị thay |
| `VERIFYING`, hoặc `state` lạ | hỏi tiếp (HeldProbe: xem đoạn dưới) |
| `VERIFIED`, file mình | `v0 = ver`, `b0 = boot_id` → `Apply` |
| `VERIFIED`, khác file | `OtherImageHeld` |
| `APPLYING`, file mình | `v0`, `b0` từ reply này, `T0 = now` → `Confirm` (client khác đã áp dụng đúng file) |
| `APPLYING`, khác file | `OtherImageHeld` |
| `FAILED` | `VerifyFailed` kèm `err` (vd `CRC_MISMATCH`) |
| `IDLE`, `CLOSING`, `OPENING` | `SessionCancelled` (kể cả khi `boot_id` đã đổi) |
| `RECEIVING` | gửi `END` lại, tối đa `controlTries` lần cả pha, hết thì `SessionCancelled` |

**HeldProbe** (sau `WAIT_APPLY` đúng file; một lần hỏi, mất thì hỏi lại tới `controlTries` rồi `Unreachable`): áp dụng bảng Verify, trừ hai trường hợp. Không gửi `FW_APPLY` khi chưa có `v0`, `b0`.

- `VERIFYING`/`RECEIVING` đúng file: nghỉ `pollMs` rồi quay về `Start`. Bộ đếm `mHeldRestarts` **không xóa trong cả lần chạy**; quá `controlTries` lần thì `SessionCancelled`. Nhờ vậy server trả xen kẽ `WAIT_APPLY` và `VERIFYING` không làm client lặp mãi.
- `state` lạ: hỏi lại mỗi `pollMs`; quá `verifyDeadlineMs` (tính từ reply lạ đầu tiên) thì `VerifyFailed`.

**Apply** (`FwApplyRequest(ver, crc)`, hạn 5 s). Lần gửi đầu đặt `T0 = now` và xóa dữ liệu Confirm.

| Sự kiện | Hành động |
|---|---|
| `APPLY_MISMATCH` | `OtherImageHeld` ngay (server giữ bản khác), không hỏi tiếp. Reply không cho biết bản đang giữ nên `heldVer`, `heldCrc` của `FwReport` bằng 0 |
| reply khác (OK hay lỗi) | → `Confirm`; `STATUS` đầu tiên gửi ngay, là câu trả lời cuối |
| hết hạn, tổng số lần gửi < `applySends` | gửi lại |
| hết hạn, hết lượt | → `Confirm` |

### 4.5 Giai đoạn sau APPLY

Hỏi `STATUS` mỗi `pollMs` (tính từ lần gửi trước), chờ `statusTimeoutMs`. Lần nghỉ cuối được cắt ngắn để không vượt mốc `T0 + confirmDeadlineMs`. Dữ liệu giữ: reply cuối và thời điểm; cặp ổn định `(sVer, sBoot, since)`; `newBoots` = số `boot_id` khác `b0` đã thấy (đếm mỗi lần đổi).

```text
có reply r (lúc t):
    lưu last = (r, t)
    nếu đang "chờ nốt" và (r.ver, r.boot) != (sVer, sBoot) -> Unstable   // xét trước mọi nhánh dưới
    nếu r.ver != cfg.ver và r.boot == b0:            // xét ver = v1 TRƯỚC boot_id
        xóa cặp ổn định
        FAILED, file mình           -> ApplyFailed (kèm err)
        FAILED, khác file           -> NotApplied
        VERIFIED|APPLYING, khác file-> OtherImageHeld
        APPLYING                    -> tiếp
        VERIFIED, còn lượt APPLY    -> pha Apply (không đặt lại T0)
        state lạ                    -> tiếp
        còn lại (IDLE, CLOSING, OPENING, RECEIVING, VERIFYING, VERIFIED hết lượt) -> NotApplied
    ngược lại:
        nếu r.boot != b0 và r.boot khác boot mới gần nhất: newBoots++
        nếu (r.ver, r.boot) != (sVer, sBoot): (sVer, sBoot, since) = (r.ver, r.boot, t)
        nếu t - since >= stableMs: r.ver == cfg.ver ? Upgraded : NotUpgraded
    rồi xét hạn

mất reply:
    nếu đang "chờ nốt" (đã qua hạn): mất quá graceMisses nhịp liền -> Unreachable; chưa quá thì hỏi tiếp
    xét hạn

xét hạn (chỉ khi now >= T0 + confirmDeadlineMs và chưa kết luận):
    không có last, hoặc last cũ hơn stableMs -> Unreachable
    nếu last.ver != cfg.ver và last.boot == b0 -> NotRebooted
    nếu newBoots >= 2 -> Unstable
    ngược lại -> "chờ nốt": hỏi tiếp tới khi đủ stableMs (khi đó kết luận theo ver);
                 trong lúc chờ: mất 3 nhịp liền -> Unreachable; ver hoặc boot_id lại đổi -> Unstable
```

```mermaid
flowchart TD
  Q["Hỏi FW_STATUS"] --> R{"Có reply?"}
  R -- "không" --> D
  R -- "có" --> C{"đang chờ nốt mà ver hoặc boot_id đổi?"}
  C -- "có" --> US
  C -- "không" --> B{"ver khác v1 và boot_id = b0?"}
  B -- "có" --> S{"state"}
  S -- "FAILED" --> AF["ApplyFailed"]
  S -- "giữ bản khác" --> OT["OtherImageHeld"]
  S -- "VERIFIED, còn lượt" --> AP["Gửi lại APPLY"]
  S -- "IDLE và state khác" --> NA["NotApplied"]
  S -- "APPLYING, state lạ" --> D
  AP --> Q
  B -- "không" --> W{"ver và boot_id giữ đủ 10 s?"}
  W -- "có, ver = v1" --> UP["Upgraded"]
  W -- "có, ver khác v1" --> NU["NotUpgraded"]
  W -- "chưa" --> D{"Quá 120 s?"}
  D -- "chưa: nghỉ 2 s" --> Q
  D -- "rồi, 10 s cuối không có reply" --> UR["Unreachable"]
  D -- "rồi, vẫn b0" --> NR["NotRebooted"]
  D -- "rồi, từ hai boot_id mới" --> US["Unstable"]
  D -- "rồi, một boot_id mới hoặc v1: chờ nốt" --> Q
```

| Kết luận | Điều kiện |
|---|---|
| `Upgraded` | `ver = v1`, cặp `(ver, boot_id)` không đổi đủ 10 s |
| `NotUpgraded` | `boot_id` mới, `ver` khác `v1`, ổn định 10 s |
| `ApplyFailed` | `b0` kèm `FAILED`, đúng file mình. `err = STORE_TIMEOUT` nghĩa là server chưa rõ kết quả: bản mới vẫn có thể được nạp ở lần khởi động sau (LLD bước 2, mục 4.8) |
| `NotApplied` | `b0`, không còn đang áp dụng và không còn lượt gửi (hoặc `IDLE`/`CLOSING`…) |
| `NotRebooted` | Hết hạn, reply trong 10 s cuối vẫn `b0` (và `ver` khác `v1`) |
| `Unreachable` | Hết hạn mà 10 s cuối không có reply, hoặc mất 3 nhịp liền khi đang chờ nốt |
| `Unstable` | Hết hạn đã thấy từ hai `boot_id` mới, hoặc `ver` hay `boot_id` đổi khi đang chờ nốt (kể cả quay về `ver` cũ ở `b0`) |
| `OtherImageHeld` | `APPLY_MISMATCH`, hoặc `b0` mà `held_*` khác file mình |

Phiên bị hủy trước APPLY là `SessionCancelled` (bảng Verify).

`finish(outcome)`: điền `FwReport`, log một dòng, `std::move` `done` ra rồi gọi, trả `CMD_STOP` (như `SetGpioCommand::finish`).

## 5. Kế hoạch test

### 5.1 `tests/fw_client_sim.h`

- `RamImageSource : IFwImageSource`: `std::vector<uint8_t>` sinh theo công thức cố định, cờ `failRead`.
- `FakeFwChannel : CCWorker::ISender`: cài bằng `WorkerManagement::SetSender`. `send()` chạy trên thread worker, không tạo thread:
  1. `encode` request, ghi Length như router, giải mã lại theo MsgID (đi đủ đường byte), ghi nhật ký `(msgId, nth, offset, tid)`;
  2. gọi `fate(msgId, nth)` → `Deliver`, `LoseRequest`, `LoseReply`;
  3. nếu không `LoseRequest`: hook `before(msgId, nth, server)` (đổi `bootId`, `ver`, `state`, xóa phiên), server giả xử lý, hook `after(msgId, nth, reply)` sửa reply;
  4. nếu `Deliver`: mã hóa rồi giải mã reply, `TidTable::find(tid)`, `deliverReply`. Trả số byte (>= 0) kể cả khi bỏ gói.
- Server giả mặc định đi đường thuận theo bảng mục 4.2: phiên, `next_offset`, sau `END` trả `VERIFYING` một lần `STATUS` rồi `VERIFIED` (CRC tính thật), `APPLY` → `APPLYING` một lần `STATUS` rồi "khởi động lại" (`bootId + 1`, `ver = v1`, `IDLE`). Cấu hình: `rebootTo(ver)`, `neverReboot`.
- Dữ liệu của server giả và nhật ký được khóa bằng `std::mutex`; test chỉ đọc sau khi `done` đã chạy (hoặc dưới khóa).
- Khai báo theo thứ tự: nguồn ảnh, kênh giả, biến nhận kết quả, `SenderScope`, `WorkerSession` (worker dừng trước khi các đối tượng kia bị hủy). `cfg.blockingThreads` > 0.

**Thời gian.** Không chờ 120 s hay 3 phút thật. `fastTiming(replyMs)`: hạn reply 1000 ms ở các ca không bỏ gói (máy chậm hay tsan không sinh gửi lại giả, nên đếm được số lần gửi), 150 ms ở các ca có bỏ gói (2, 3, 6a, 7b, 10, 11; ở đó số lần gửi chỉ so "ít nhất"); `pollMs = 20`, `busyRetryMs = 20`, `busyGiveUpMs = 300`, `noProgressMs = 3000`, `verifyDeadlineMs = 2000`, `confirmDeadlineMs = 1500`, `stableMs = 200`, `dataSends = 3`. Test chỉ so kết luận và số lần gửi, không so thời lượng. Ảnh test 10 KiB, `chunkLimit = 1024`.

### 5.2 `tests/fw_client_test.cpp` (đúng 11 ca)

| # | Tên | Kịch bản | Mong đợi |
|---|---|---|---|
| 1 | `fw_client_full_flow` | đường thuận | `Upgraded`; byte server nhận trùng nguồn; thứ tự START, STATUS, DATA…, END, STATUS…, APPLY, STATUS; offset tăng đều |
| 2 | `fw_client_lost_data_request` | mất request `DATA` thứ 3 | gửi lại cùng offset, TID khác; `Upgraded` |
| 3 | `fw_client_lost_data_ack` | mất reply `DATA` thứ 3 | gửi lại cùng offset, server không ghi hai lần; `Upgraded` |
| 4 | `fw_client_no_session` | (a) xóa phiên hai lần, `boot_id` giữ nguyên; (b) `STATUS` trả `IDLE` khi đang kiểm; (c) `noProgressMs = 400`, đường truyền chậm, xóa phiên một lần giữa lúc truyền; (d) xóa phiên khi mọi `dataSends` lần gửi một khối đều mất, nên START mở thẳng phiên mới; (e) như (d) rồi xóa phiên lần nữa | (a) đúng 2 `START`, `SessionLost`; (b) `SessionCancelled`, không có `APPLY`; (c) 2 `START`, `Upgraded`, không `Stalled`; (d) `Upgraded`, ảnh đủ; (e) `SessionLost`, không `APPLY` |
| 5 | `fw_client_start_refusals` | (a) `OLD_VERSION`; (b) `SAME_VERSION`; (c) `WAIT_APPLY` trùng file; (d) `WAIT_APPLY` khác file; (e) `WRONG_STATE`; (f) `BUSY` hai lần rồi OK; (g) START luôn trả `WAIT_APPLY` đúng file, `STATUS` luôn trả `VERIFYING` | (a) `OldVersion`; (b) `AlreadyAtVersion`, mỗi ca 1 `START`; (c) không `DATA`, 1 `STATUS` rồi `APPLY`, `Upgraded`; (d) `OtherImageHeld` đúng `held_*`, không `APPLY`/`ABORT`; (e) `SessionCancelled`, 1 `START`; (f) 3 `START`, `Upgraded`; (g) `SessionCancelled`, không `DATA`, không `APPLY` |
| 6 | `fw_client_apply_reply_lost_or_mismatch` | (a) mất mọi reply `APPLY`; (b) `APPLY_MISMATCH` | (a) `Upgraded`; (b) `OtherImageHeld`, không `STATUS` sau `APPLY` |
| 7 | `fw_client_new_boot_new_version` | (a) sau `APPLY`: `v1`, `boot_id` mới; (b) như (a), `confirmDeadlineMs = 300`, `stableMs = 600`, cứ 3 `STATUS` sau `APPLY` thì mất 1 | cả hai `Upgraded`, `runningVer = v1`; (b) đi qua "chờ nốt" có mất gói |
| 8 | `fw_client_new_boot_old_version` | `rebootTo(v0)` | `NotUpgraded`, `runningVer = v0` |
| 9 | `fw_client_same_boot` | (a) `APPLYING` mãi; (b) `FAILED` + `STORE_FAIL` | (a) `NotRebooted`; (b) `ApplyFailed`, `err = kStoreFail`, đúng 1 `STATUS` sau `APPLY` |
| 10 | `fw_client_unreachable` | một reply `b0` sau `APPLY`, rồi mất hết | `Unreachable` |
| 11 | `fw_client_reboot_midway_apply_lost` | đổi `boot_id` và xóa phiên giữa lúc truyền; mất request `APPLY` đầu | `START` lại từ offset 0; ít nhất 2 `APPLY`; `Upgraded` |

Các nhánh `Unstable`, `ServerBusy`, `Stalled`, `BAD_OFFSET` không nằm trong 11 ca của đề xuất; Tú/Dũng xét bằng đọc code. Giữ đúng 11 ca, không thêm.

Test này không dùng file nào của bước 2. Nhưng `tests/Makefile` gom `platform/*/*.cpp` và `*_test.cpp` vào một binary, nên file viết dở của bước này làm hỏng build của bước kia: khi đang viết chỉ kiểm bằng `g++ -std=c++17 -pthread -I../platform -fsyntax-only <file>`; build và chạy test thì lần lượt từng bước.

### 5.3 Lệnh (chỉ chạy 11 ca; `run_tests_*` nhận một tên mỗi lần)

```bash
cd /mnt/c/Works/ccplatform/tests && make build/run_tests_plain && rc=0
for t in full_flow lost_data_request lost_data_ack no_session start_refusals \
  apply_reply_lost_or_mismatch new_boot_new_version new_boot_old_version same_boot \
  unreachable reboot_midway_apply_lost; do ./build/run_tests_plain fw_client_$t || rc=1; done; exit $rc
```

asan/tsan: thay đích bằng `build/run_tests_asan`, `build/run_tests_tsan`; chạy lần lượt, không song song.

Kiểm layering (kết quả mong đợi: rỗng):

```bash
grep -nE '#include.*(transport|messaging)/' platform/command/FwUpdate* platform/command/IFwImageSource.h
```

## 6. Thứ tự commit

1. `Command: firmware update client types and image source interface` (hai header).
2. `Command: firmware update client state machine` kèm `tests/fw_client_sim.h` và đủ 11 ca. Không tách ở APPLY: ca 1, 2, 3 và 5 đã đòi kết luận `Upgraded`.

## 7. Việc còn lại cho bước 4

- Bước 4: gọi `registerFwMessages()` của `platform/messaging/FwUpdateMessages.h` (bước 2 tạo, đăng ký cả request lẫn reply); thiếu bước này thì mọi reply bị coi là mất, `FileImageSource` trong `client/`, `chunkLimit = fwDataCapacity(MessageRouter::maxMsgSize())`, đặt `cancel` trước `Shutdown()`.
- `[CẦN XÁC NHẬN: thời gian board khởi động]`: quyết định `confirmDeadlineMs` thật.

## 8. Duyệt

**Đạt có sửa** — Dũng, 24/12/2026, bản 1.1. Đọc đối chiếu với đề xuất bản 5, LLD bước 2 bản 1.1 và code; chưa build, chưa chạy gì.

- **Kiến trúc:** nằm trong phần Lang đã duyệt (QĐ-045). `IFwImageSource` là giao diện nội bộ của command client, không đổi ranh giới module. Không đổi API công khai, layering, mô hình thread.
- **Hiện thực được với API hiện có:** TID vào bảng trước khi gửi (`TxLedger.cpp:17-24`) nên kênh giả gọi `deliverReply` ngay trong `send()` được; đúng một trong reply/quá hạn (`TxLedger.cpp:94-117`).
- **Phát hiện của Tú:** phần phía client (T4, T5, N2, N3, M1–M4) giữ đúng; riêng N2 nới theo điểm (j).

| Điểm | Phán quyết |
|---|---|
| (h) Long làm `FwUpdate*`, `IFwImageSource.h` trong `platform/command` | Đồng ý, ngoại lệ cho đúng bốn file |
| (i) `state` lạ ở `b0`: hỏi tiếp, hết hạn ra `NotRebooted` | Đồng ý |
| (j) Mất gói khi chờ nốt | **Đổi:** cho mất tối đa 2 nhịp liền. Khác câu chữ đề xuất 4.6, báo Lang biết |
| (k) `ver = v1` đi nhánh ổn định kể cả ở `b0` | Đồng ý, đúng đề xuất 5.5. Thực tế khó xảy ra vì version không đổi trong một lần chạy |
| (l) Luôn đọc nguồn qua `runBlocking` | Đồng ý; đo chi phí ở bước 4 |
| (m) Tham số | `controlTries` **3 → 5**; `statusMisses`, `verifyDeadline`, `maxRebootRestarts` giữ nguyên |
| (n) `WRONG_STATE` của START | **Thêm:** `SessionCancelled` (bản 1.0 rơi vào `Rejected`) |

Lỗi tìm thấy khi ghép hai bước, đã sửa ở bản 1.1:

| Mức | Lỗi ở bản 1.0 | Sửa |
|---|---|---|
| TB | START bỏ cuộc sau 9 s, trong khi server được phép `begin` tới 10 s và không trả lời trong lúc đó | `controlTries = 5` |
| TB | Server khởi động lại lâu giữa lúc truyền: START bỏ cuộc trước hạn 60 s của đề xuất 4.5 | khi nối lại, chờ theo `noProgressMs` |
| TB | Chờ BUSY quá 60 s rồi được phiên thì `Stalled` ngay | không tính thời gian BUSY |
| TB | Exception trong callback làm mất kết luận (`done` không chạy) | C8 |
| Thấp | `boot_id` đổi mà chỉ BootProbe thấy thì không được tính là khởi động lại | BootProbe |
| Thấp | `FAILED` của phiên người khác bị báo thành lỗi của mình | bảng Verify, mục 4.5 |
| Thấp | Commit 2 mang ca 1–5 nhưng các ca đó cần phần sau APPLY | mục 6 |
