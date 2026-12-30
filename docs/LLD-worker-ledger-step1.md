# LLD — Tách sổ giao dịch khỏi `Worker` (nấc b1), bước 1

| | |
|---|---|
| Phiên bản | 1.1 (2026-12-17): ghi bảo đảm mạnh khi `bad_alloc` và hành vi `runBlocking` khi `armJob` ném (X12), khớp code sau X9–X11; không đổi quyết định. 1.0 (2026-12-15) |
| HLD | `docs/DESIGN-worker-event.md` §4.3 (thành viên `Worker`), §4.6 (ai quyết định kết quả), §4.8 (job chờ), §5.3, §5.4 (khớp reply/timeout, dọn khi command dừng), §6 (luật thread), §7, §11 — đã cập nhật cho (b1) ngày 2026-12-15 (§4.3.1); chỗ khác ở §2.3 |
| Đề xuất kiến trúc | `docs/DE-XUAT-KT-worker-layer.md` (KT-20261215-01), mục 0 (Hình 2, 5–8), mục 3 (mười bất biến), 4.1–4.6, 5.2, 6.1 |
| Quyết định | QĐ-002 (Lang duyệt nấc b1, 15/12/2026): chỉ tách sổ giao dịch; (b2), (b3), (c) không được duyệt |
| Code nền | `main` tại `bae4a33` |
| Nhánh thực hiện | `feature/worker-ledger-step1`, tách từ `main` |
| Mẫu LLD | `docs/LLD-blocking-pool-step4.md`, `docs/LLD-tid-reply-step3.md` |
| Tương thích | **Tương thích ngược ở mức API và mức dây.** `worker.h` được `platform/include/ccplatform.h` include và bố cục private của `Worker` đổi, nên **app phải build lại; API không đổi** (không phải G2b). |
| Đổi kiến trúc mức hệ thống? | **Có** — tách thành phần (đề xuất mục 2). Đã được Lang duyệt ở QĐ-002; LLD này chỉ chi tiết hóa trong khuôn đã duyệt, không thêm gì ngoài (b1). |

Với những gì thuộc bước này, tài liệu này thắng `DESIGN-worker-event.md` (chưa sửa). Chỗ khác HLD ở §2.3.

---

## 1. Bối cảnh cần biết

- `Worker` (`platform/worker/worker.{h,cpp}`) hôm nay vừa là vòng lặp (hàng đợi, `run`, `dispatch`, `dispatchTimers`, `guarded`, thống kê) vừa ôm **sổ giao dịch**: hai cặp map `mPendingTx`/`mTxByCmd` (request đang chờ reply, khóa theo `tid`) và `mPendingJobs`/`mJobsByCmd` (việc chặn đang chờ kết quả, khóa theo `jobId`), bộ đếm `mNextJobId`, các hàm `eraseTx`/`eraseJob`, và mọi lời gọi `TidTable` và `ISender`.
- **Mọi chỗ trong `Worker` đụng sổ** (đã đọc trên `bae4a33`):

| Chỗ | `worker.cpp` | Đụng gì |
|---|---|---|
| `destroyAllCommands` | 210–216 | `TidTable::erase` mọi tid trong `mPendingTx`; clear 4 map; rồi `mTimers = TimerHeap()` (216) |
| `dispatchReply` | 328–340 | tra `mPendingTx` (330), `eraseTx`, `mTimers.take(timerId)` (333), rồi `onMessage` |
| `dispatchJobResult` | 342–354 | tra `mPendingJobs` (343–344), `eraseJob`, `take` (347), rồi `onJobResult` |
| `dispatchTimers`, nhánh ReplyTimeout | 369–382 | tra `mPendingTx` (370–371), log orphan, `eraseTx`, rồi `onReplyTimeout` |
| `dispatchTimers`, nhánh JobTimeout | 383–396 | tra `mPendingJobs` (384–385), log orphan, `eraseJob`, rồi `onJobTimeout` |
| `eraseTx` / `eraseJob` | 408–422 / 424–434 | xóa khỏi map + chỉ mục theo cmd; `eraseTx` luôn gọi `TidTable::erase`, kể cả khi không thấy trong map (411) |
| `stopCommand` | 436–453 | sau `mTimers.cancelAll(id)`: xóa mọi tx của cmd (kèm `TidTable::erase`, 444) và mọi job của cmd |
| `sendRequest` | 472–511 | `TidTable::allocAndInsert` (492), `sender->send` (498), `TidTable::erase` khi lỗi (499) hoặc khi `mShuttingDown` (503), `mTimers.add(ReplyTimeout)` (506), ghi `mPendingTx`/`mTxByCmd` (508–509) |
| `sendReply` | 513–531 | `setTID`, `sender->send` (530) |
| `runBlocking` | 533–574 | `mNextJobId++` (547), `mPool->submit` (565), `mTimers.add(JobTimeout)` (569), ghi `mPendingJobs`/`mJobsByCmd` (571–572) |
| Khai báo thành viên | `worker.h` 95–96, 149–157 | `eraseTx`, `eraseJob`, `PendingTx`, `mPendingTx`, `mTxByCmd`, `PendingJob`, `mNextJobId`, `mPendingJobs`, `mJobsByCmd`, bất biến J1 |

- Chỉ `Worker` gọi `TidTable::allocAndInsert`/`erase` và `ISender::send` trong `platform/worker/` (đã grep). `MessageRouter` chỉ gọi `TidTable::find` (thread nhận).
- `TimerHeap` thuộc `Worker`; `mTimers = TimerHeap()` là **gán vào cùng object**, nên một tham chiếu `TimerHeap&` giữ trước đó vẫn đúng, nhưng mọi `timerId` cũ thành vô nghĩa: heap mới đánh lại từ 1 (`TimerHeap.h:78`). Vì vậy sổ phải xóa hết **trước** dòng này (bất biến 8).
- `Context.cpp` (dòng 24–33) chỉ chuyển tiếp sang `Worker::sendRequest`, `sendReply`, `runBlocking`. Ba chữ ký này **giữ nguyên**.
- Sender lấy bằng `WorkerManagement::GetSender()` **mỗi lần gửi**, không cache: `MessageRouter::Close` gọi `SetSender(nullptr)`.
- Thread/lock chỉ qua `IThread`/`ILock`/`ICondition`; sổ **không dùng** cái nào (đơn luồng).

```mermaid
flowchart TB
  subgraph hien["Hiện trạng bae4a33"]
    W0["Worker<br/>hàng đợi, vòng lặp, guarded, thống kê<br/>mPendingTx, mTxByCmd, mPendingJobs, mJobsByCmd, mNextJobId<br/>eraseTx, eraseJob"]
    H0["TimerHeap"]
    T0[("TidTable")]
    S0["ISender"]
    W0 --> H0
    W0 -->|"allocAndInsert, erase"| T0
    W0 -->|"send"| S0
  end
```

---

## 2. Phạm vi

### 2.1 Trong phạm vi
1. Class mới `CCWorker::TxLedger` (**sổ giao dịch**) trong `platform/worker/TxLedger.h` và `TxLedger.cpp`: giữ tx chờ và job chờ của **một worker**, cấp `jobId`, gọi `TidTable`, gọi `ISender`, đặt/gỡ timer `ReplyTimeout`/`JobTimeout` trên `TimerHeap` mượn của `Worker`.
2. `Worker` sở hữu một `TxLedger`, **vẫn là bên gọi sổ trước mọi callback** của command.
3. Chuyển khỏi `Worker`: `mPendingTx`, `mTxByCmd`, `mPendingJobs`, `mJobsByCmd`, `mNextJobId`, `eraseTx`, `eraseJob`, `PendingTx`, `PendingJob`, bất biến J1 (sang sổ), mọi `TidTable::allocAndInsert`/`erase`, mọi `ISender::send`.
4. Test đơn vị của sổ (`tests/worker_ledger_test.cpp`), ba test hồi quy, một lệnh grep kiểm cấu trúc (§6).
5. Sửa **một dòng ghi chú** `TidTable.h:10` (không đổi chữ ký hay hành vi).

### 2.2 Ngoài phạm vi
- Nấc (b2) (bộ điều phối): vòng lặp **vẫn** phân nhánh Reply/JobResult/loại timer để hỏi sổ.
- Đổi `ICommand`, chữ ký public của `Context`/`WorkerManagement`, `TidTable` (API và hành vi), `ISender`, `MessageRouter`, định dạng trên dây.
- Thêm thread, thêm khóa, đổi luật callback (DESIGN §6–§7), đổi thứ tự "event trước timer".
- Sửa `docs/DESIGN-*`, `docs/ARCHITECTURE.md` (Dũng sửa sau khi (b1) xong, đề xuất mục 6.3).
- Sửa `Context.h`/`Context.cpp` (không cần: xem §4.5).

### 2.3 Chỗ khác HLD

| HLD (`DESIGN-worker-event.md`) | LLD này | Lý do |
|---|---|---|
| §4.3: `Worker` có `mPendingTx`, `mPendingJobs`, `mNextJobId`… | `Worker` có `TxLedger mLedger`; các map nằm trong sổ | Tách lớp (QĐ-002) |
| §4.6: "Worker là bên quyết định" còn chờ hay không | **Sổ** của worker quyết định (trả `bool`); `Worker` hỏi sổ trước callback và là bên duy nhất gọi `on*` | Cùng ý "framework khớp trước"; chỉ đổi chỗ giữ map |
| §4.8: `mPendingJobs` thuộc `Worker` | Thuộc sổ; submit pool ở lại `Worker` | Đề xuất 4.2 |
| §5.3, §5.4: giả mã khớp reply/timeout, dọn khi command dừng viết theo map của `Worker` | Viết theo lời gọi sổ (§4.1, §4.4) | Cùng hành vi |
| §6: bảng luật thread không có sổ | Sổ chỉ thread worker chạm, không khóa, không callback | Thêm một dòng vào bảng khi Dũng sửa HLD |
| `TidTable.h:10`: "erase() is only called from worker.cpp" | "…only called from TxLedger.cpp" | Sổ là bên duy nhất gọi `erase` sau (b1) |

Không có chỗ nào khác đề xuất KT-20261215-01. Hai chi tiết LLD chốt (đề xuất để ngỏ): **Worker lấy sender và truyền `ISender&` vào sổ** (§4.2); **sổ mượn `TimerHeap&`** (§4.2).

---

## 3. Ràng buộc

| # | Ràng buộc | Kiểm bằng |
|---|---|---|
| C1 | C++17, `-pthread`, không thêm thư viện. Sổ **không** dùng `IThread`/`ILock`/`ICondition`: không thread, không khóa. | đọc code; grep §6.3 |
| C2 | **Mười bất biến** của đề xuất mục 3 giữ nguyên (nguyên văn ở §6.4). Là cổng review. | bảng §6.4 |
| C3 | Layering: `TxLedger.h` chỉ include `TimerHeap.h`, `ISender.h`, header của `platform/command`, và thư viện chuẩn. **Không** include `TidTable.h` (header chỉ nhắc `TidTable` trong comment; app qua `worker.h` → `ccplatform.h` không được thấy `TidTable::erase`/`setRandomForTest`), `messaging/`, `transport/`, `worker.h`, `Context.h`, `ICommand.h`. `TxLedger.cpp` include `TidTable.h` và `../log/ILog.h`. | grep §6.3 |
| C4 | Sổ **không bao giờ gọi callback** của command và không biết `ICommand`. Mọi `on*` do `Worker` gọi, sau khi sổ đã trả về. | grep §6.3 |
| C5 | Sổ **chỉ trả giá trị** (`bool`, `uint64_t`, `size_t`), không trả iterator, con trỏ hay tham chiếu vào map: callback chạy sau khớp có thể gọi lại `sendRequest`/`runBlocking` và ghi map của sổ. | đọc API §4.1 |
| C6 | Sổ không cache sender: `Worker` gọi `WorkerManagement::GetSender()` mỗi lần gửi và truyền `ISender&`. | đọc code |
| C7 | Thành viên `mLedger` khai **sau** `mTimers` trong `worker.h`, khởi tạo bằng `mLedger(index, mTimers)` trong danh sách khởi tạo của constructor `Worker`. | đọc code; build không `-Wreorder` |
| C8 | `destroyAllCommands`: `mLedger.clearAll()` **trước** `mTimers = TimerHeap()`. | §4.4; `grep -B4` §6.3 |
| C9 | `ICommand`, chữ ký public `Context`, `WorkerManagement`, `ISender`, `TidTable` (API, hành vi, mutex) không đổi. Chữ ký `Worker::sendRequest/sendReply/runBlocking` không đổi. | `git diff` §6.3 |
| C10 | Mỗi commit build được và `make -C tests test` qua. Không thêm file ngoài danh sách §5. | §5, §6.5 |
| C11 | Comment tiếng Anh, thụt lề tab, header guard `TX_LEDGER_H_CCPLATFORM`, file mới LF. | đọc |

---

## 4. Thiết kế chi tiết

### 4.1 Tên, file, khai báo C++

Tên class: **`TxLedger`**. File: `platform/worker/TxLedger.h`, `platform/worker/TxLedger.cpp`. Tên có chữ `Ledger` (phiếu code chỉ cho sửa `platform/worker/*Ledger*`). `platform/worker/Makefile` và `tests/Makefile` gom file bằng wildcard, không sửa.

```cpp
#ifndef TX_LEDGER_H_CCPLATFORM
#define TX_LEDGER_H_CCPLATFORM
#include <stddef.h>
#include <stdint.h>
#include <unordered_map>
#include <unordered_set>
#include "../command/CommandTypes.h"
#include "ISender.h"
#include "TimerHeap.h"

namespace CCWorker {
	// One worker's ledger of what it is waiting for: requests awaiting a reply (tx) and
	// blocking jobs awaiting a result. Worker thread only: no lock, no thread. It never calls a
	// command callback, and it returns values only (bool / ids / counts), never a reference into
	// its maps, because the caller runs callbacks right after a match and a callback may call
	// sendRequest()/armJob() again.
	//
	// It owns every TidTable::allocAndInsert/erase and every ISender::send of the worker. It
	// borrows the worker's TimerHeap to add and take the ReplyTimeout / JobTimeout timers of the
	// entries it holds. It does NOT cancelAll() timers (Worker does, before commandStopped()),
	// does NOT own the heap, and does not know the shutdown flag or the worker thread.
	class TxLedger {
		public:
			// timers must outlive the ledger and be the object Worker assigns TimerHeap() to.
			TxLedger(uint16_t workerIndex, TimerHeap& timers);
			TxLedger(const TxLedger&) = delete;
			TxLedger& operator=(const TxLedger&) = delete;

			// ---- sending (Worker checked thread, message kind and sender first)
			// Returns the tid, or 0 on failure (nothing left behind: no tid in TidTable, no entry,
			// no timer). Order: TidTable::allocAndInsert (0 = table full: return 0, no send) ->
			// sender.send (< 0: TidTable::erase, return 0) -> awaitReply == false: TidTable::erase,
			// return tid (fire and forget) -> timers.add(ReplyTimeout, arg = tid), record tx, return tid.
			// Sets req's TID. A reply that arrives during send() is only queued by the router and is
			// handled in a later turn, after the record exists.
			uint64_t sendRequest(CCCommand::CmdId cmd, ISender& sender, CCMessage::IIPBaseMessage& req,
			                     const CCCommand::Peer& to, uint64_t timeoutMs, bool awaitReply);
			// Sets rsp's TID and sends. No state. true if send() >= 0.
			bool     sendReply(ISender& sender, CCMessage::IIPBaseMessage& rsp,
			                   const CCCommand::Peer& to, uint64_t tid);

			// ---- jobs (the pool submit stays in Worker)
			// Next jobId: never 0, per ledger, never reused. Consumed even if the submit then fails.
			uint64_t newJobId();
			// Call only AFTER the submit succeeded: timers.add(JobTimeout, arg = jobId) and record the job.
			void     armJob(CCCommand::CmdId cmd, uint64_t jobId, uint64_t timeoutMs);

			// ---- matching: true = it was pending and owned by cmd; it is now erased (and, for
			// matchReply/matchJobResult, its timer taken). false = nothing changed.
			bool matchReply(uint64_t tid, CCCommand::CmdId cmd);          // erase tx + TidTable::erase + timers.take
			bool matchJobResult(uint64_t jobId, CCCommand::CmdId cmd);    // erase job + timers.take
			bool matchReplyTimeout(uint64_t tid, CCCommand::CmdId cmd);   // timer already taken by Worker
			bool matchJobTimeout(uint64_t jobId, CCCommand::CmdId cmd);   // timer already taken by Worker

			// ---- cleanup
			// cmd is stopping. Call after timers.cancelAll(cmd). Erases every tx of cmd
			// (TidTable::erase each tid) and every job of cmd (the job still runs on the pool; its
			// result is dropped later by matchJobResult() returning false). No callback.
			void commandStopped(CCCommand::CmdId cmd);
			// Worker is shutting down. TidTable::erase every pending tid, clear every entry. Call
			// BEFORE the worker replaces its TimerHeap. Does not reset the jobId counter.
			void clearAll();

			// ---- for tests and checks
			size_t txCount() const    { return mTx.size(); }
			size_t jobCount() const   { return mJobs.size(); }
			size_t txCountOf(CCCommand::CmdId cmd) const;
			size_t jobCountOf(CCCommand::CmdId cmd) const;

		private:
			struct Pending { CCCommand::CmdId cmd; uint64_t timerId; };
			void eraseTx(uint64_t tid);      // maps + TidTable::erase; not the timer
			void eraseJob(uint64_t jobId);   // maps; not the timer

			const uint16_t mIndex;
			TimerHeap&     mTimers;
			// J1: mJobs and mJobsByCmd agree, no empty set; every pending jobId has exactly one
			// active JobTimeout timer with arg == jobId. Same shape for mTx / mTxByCmd with ReplyTimeout.
			std::unordered_map<uint64_t, Pending>                                      mTx;         // tid -> tx
			std::unordered_map<CCCommand::CmdId, std::unordered_set<uint64_t>>         mTxByCmd;
			uint64_t                                                                   mNextJobId = 1;   // never 0
			std::unordered_map<uint64_t, Pending>                                      mJobs;       // jobId -> job
			std::unordered_map<CCCommand::CmdId, std::unordered_set<uint64_t>>         mJobsByCmd;
	};
}
#endif
```

`CCMessage::IIPBaseMessage` đến từ `../message/IMessage.h`, đã được `ISender.h` include (`ISender.h:4`). Không thêm include mới ngoài danh sách ở C3.

Ánh xạ bảng 4.4 của đề xuất sang chữ ký:

| Việc (đề xuất 4.4) | Chữ ký |
|---|---|
| Gửi request | `TxLedger::sendRequest(cmd, sender, req, to, timeoutMs, awaitReply)` |
| Gửi reply | `TxLedger::sendReply(sender, rsp, to, tid)` |
| Cấp jobId / ghi job chờ | `TxLedger::newJobId()` / `TxLedger::armJob(cmd, jobId, timeoutMs)` |
| Khớp reply | `TxLedger::matchReply(tid, cmd)` |
| Khớp kết quả job | `TxLedger::matchJobResult(jobId, cmd)` |
| Khớp reply-timeout | `TxLedger::matchReplyTimeout(tid, cmd)` |
| Khớp job-timeout | `TxLedger::matchJobTimeout(jobId, cmd)` |
| Command dừng | `TxLedger::commandStopped(cmd)` |
| Dừng hệ thống | `TxLedger::clearAll()` |
| Cờ đang dừng | không có trong sổ: Worker truyền `awaitReply = !mShuttingDown` |
| Kiểm thread | không có trong sổ: ở lại `Worker` (`tCurrentWorker`) |
| `TimerHeap` | `TxLedger(workerIndex, TimerHeap&)`: mượn tham chiếu |

### 4.2 Các lựa chọn LLD chốt

1. **Ai gọi `GetSender()`: Worker.** `Worker::sendRequest`/`sendReply` lấy `std::shared_ptr<ISender>`, kiểm null và log như hôm nay (`worker.cpp:482-486`, `524-528`), rồi truyền `*sender` cho sổ. Lý do: `GetSender()` là hàm của `WorkerManagement` (khai trong `worker.h`); cho sổ gọi nó thì `TxLedger.cpp` phải include `worker.h` (vòng phụ thuộc). Truyền `ISender&` cũng giúp test đơn vị dùng sender giả. Shared_ptr sống hết lời gọi của `Worker`, nên sender không bị hủy giữa chừng.
2. **Sổ mượn `TimerHeap&`.** `Worker` vẫn sở hữu heap (cần `nextDeadline`, `collectExpired`, timer User, `cancelAll`). Phương án khác (sổ không chạm heap, trả `timerId` cho Worker) bị loại: thứ tự "gửi → đặt timer → ghi chờ" bị chia ở hai nơi. `mTimers = TimerHeap()` gán vào cùng object nên tham chiếu giữ đúng; điều kiện: sổ rỗng trước lúc gán (C8).
3. **"Có chờ reply" = `!mShuttingDown`**, `Worker` truyền vào từng lời gọi. Hôm nay `mShuttingDown` được đọc **sau** `send` (`worker.cpp:502`); chuyển lên đọc **trước** là tương đương, vì cờ chỉ đổi trong `shutdownCommands` trên chính thread này và `send` không gọi lại vào `Worker`.
4. **Log**: lỗi "tid table is full" do sổ log (`LogPrint(ERROR_LOG, "worker %u: tid table is full", …)`, nội dung như `worker.cpp:494`). Lỗi "orphan reply-timeout"/"orphan job-timeout" **ở lại `Worker`** (nó thấy `matchXxxTimeout` trả `false` và log đúng chuỗi cũ `worker.cpp:372`, `386`). Log sender null ở lại `Worker`.
5. **Không có `Event` trong sổ**: sổ nhận `tid`, `jobId`, `cmd` rời; `Event` không rò ra ngoài `Worker`.
6. **Hủy `eraseTx` khi không thấy trong map vẫn gọi `TidTable::erase(tid)`** (giữ hành vi `worker.cpp:410-413`). Chỉ gọi nội bộ, sau khi đã thấy trong map, nên nhánh này chỉ là phòng thủ.
7. **Hàm hủy sổ không làm gì**: `~Worker` → `stop()` → `run()` luôn kết thúc bằng `destroyAllCommands` (gọi `clearAll`) trước khi sổ bị hủy (thành viên khai sau `mTimers` nên hủy trước `mTimers`). Một `Worker` chưa `start()` không có tx nào.

### 4.3 Thay đổi trong `Worker`

```cpp
// worker.h (private), after commit 2-3:
//   TimerHeap                         mTimers;
//   std::vector<TimerHeap::Fired>     mFired;
//   TxLedger                          mLedger;      // declared AFTER mTimers: borrows it at construction
// Removed: PendingTx, mPendingTx, mTxByCmd, PendingJob, mNextJobId, mPendingJobs, mJobsByCmd,
//          eraseTx(), eraseJob(). J1 comment moves into TxLedger.h.
// worker.cpp constructor: add  mLedger(index, mTimers)  in declaration order.
```

Thứ tự khởi tạo thành viên C++ theo thứ tự khai báo, nên `mLedger` phải đứng sau `mTimers`; nếu đứng trước thì `mTimers` chưa dựng khi sổ mượn (vẫn biên dịch được, chỉ sai khi dùng — vì vậy ghi thành ràng buộc C7 và nhắc bằng comment cạnh khai báo).

**`Worker::sendRequest`** (sau kiểm thread, kiểm loại giữ nguyên):

```cpp
std::shared_ptr<ISender> sender = WorkerManagement::GetSender();
if (!sender) { LogPrint(ERROR_LOG, "worker %u: sendRequest with no sender", ...); return 0; }
return mLedger.sendRequest(cmd, *sender, *req, to, timeoutMs, !mShuttingDown);
```

**`Worker::sendReply`** (sau kiểm thread, kiểm loại, kiểm sender như cũ): `return mLedger.sendReply(*sender, *rsp, to, tid);`. Tham số `cmd` vẫn `(void)cmd`.

**`Worker::runBlocking`** (giữ nguyên các kiểm đầu và việc dựng `job`):

```cpp
const uint64_t jobId = mLedger.newJobId();        // was mNextJobId++
...build job lambda (unchanged)...
if (!mPool->submit(std::move(job))) { LogPrint(WARN_LOG, ...); return 0; }   // jobId consumed, nothing recorded
mLedger.armJob(cmd, jobId, timeoutMs);            // only after a successful submit
return jobId;
```

**`Worker::dispatchReply`**:

```cpp
if (!mLedger.matchReply(ev.tid, ev.cmd)) return;     // late, duplicate, or not ours
auto cmd = mCmds.find(ev.cmd);
if (cmd == mCmds.end() || !ev.msg) return;
int ret = guarded(ev.cmd, [&](Context& ctx) { return cmd->second->onMessage(ctx, *ev.msg, ev.peer); });
if (ret == CMD_STOP) stopCommand(ev.cmd);
```

**`Worker::dispatchJobResult`**: như trên với `matchJobResult(ev.jobId, ev.cmd)` rồi `onJobResult(ctx, ev.jobId, std::move(ev.result))`.

**`Worker::dispatchTimers`**: giữ nguyên phần `take()`, thống kê lag; nhánh ReplyTimeout: `if (!mLedger.matchReplyTimeout(f.arg, f.cmd)) { LogPrint(ERROR_LOG, "worker %u: orphan reply-timeout tid %llx", …); continue; }` rồi tra `mCmds`, `guarded(onReplyTimeout)`; nhánh JobTimeout tương tự với `matchJobTimeout` và log orphan cũ. Nhánh User không đổi.

### 4.4 Thứ tự quan trọng (bất biến 4, 6, 7, 8)

**Gửi request (bất biến 4).** Giữ đúng `worker.cpp:492-509`:

```text
tid = TidTable::allocAndInsert({mIndex, cmd})        // TID vào bảng TRƯỚC send
if tid == 0: log "tid table is full"; return 0       // không send
req.setTID(tid)
if sender.send(to, req) < 0: TidTable::erase(tid); return 0
if !awaitReply: TidTable::erase(tid); return tid     // onShutdown: gửi không chờ
timerId = mTimers.add(cmd, now, timeoutMs, ReplyTimeout, tid)
mTx[tid] = {cmd, timerId}; mTxByCmd[cmd].insert(tid)
return tid
```

**Khớp (bất biến 6).** Còn chờ **và** đúng command, rồi xóa tx + `TidTable::erase` + gỡ timer, **trước** khi trả `true`:

```text
matchReply(tid, cmd):
  it = mTx.find(tid); if none or it.cmd != cmd: return false
  timerId = it.timerId
  eraseTx(tid)                 // maps + TidTable::erase
  mTimers.take(timerId)        // result ignored, as today (worker.cpp:333)
  return true
matchReplyTimeout(tid, cmd):   // Worker already did take(f.timerId) successfully
  same check; eraseTx(tid); return true
```

`matchJobResult`/`matchJobTimeout` y hệt với `mJobs` (không có `TidTable`). Vì sổ đã xóa trước khi trả, reply thứ hai, timeout đến sau và kết quả job trễ đều gặp `false`: một request cho đúng một kết quả.

**Job (bất biến 7).** `newJobId()` trước submit; `armJob()` chỉ sau submit thành công. Submit lỗi: `jobId` đã tiêu thụ (như `mNextJobId++` hôm nay), không có timer, không có entry.

**Bảo đảm mạnh khi cấp phát thất bại (X12/D2; code: X9–X11).** `TimerHeap::add`, `TxLedger::sendRequest` (nhánh `awaitReply`) và `TxLedger::armJob` có bảo đảm mạnh trước `std::bad_alloc`: nếu cấp phát ném giữa chừng thì hoàn tác sạch rồi ném lại (`throw;`): không timer treo (không còn trong `mActive`/`mByCmd`; entry cũ trong heap bị bỏ qua lười như timer bị huỷ), không entry dở trong `mTx`/`mTxByCmd`/`mJobs`/`mJobsByCmd`, không tập rỗng (J1), và với `sendRequest` thì `tid` được gỡ khỏi `TidTable` (không rò). Hàm hoàn tác chỉ erase, không cấp phát, không ném. Kiểm bằng binary riêng `run_ledger_oom` (`tests/ledger_oom_main.cpp`; thay `operator new/delete` toàn cục nên không chung binary với test khác): quét N = 0, 1, 2, … cho `new` thứ N thất bại, ba hàm, mỗi hàm hai nhóm (sổ/heap rỗng; có sẵn một phần tử cùng command và phần tử đó phải còn nguyên), tổng sáu nhóm: `sendRequest_awaitReply_alloc_failure_leaves_no_state` và `..._keeps_existing_tx` (X9), `armJob_alloc_failure_leaves_no_state` và `..._keeps_existing_job` (R6), `timerHeap_add_alloc_failure_leaves_no_state` và `..._keeps_existing_timer` (R5). Sau mỗi lần ném: `TidTable::size()`, `txCount`/`jobCount` (tổng và theo command), `timers.activeCount()`, `nextDeadline` có/không khớp `activeCount` (không so giá trị deadline) đều về đúng trạng thái trước; ở nhóm có sẵn phần tử, `commandStopped` + `cancelAll` dọn về rỗng.

**`runBlocking` khi `armJob` ném (X12/S5, D3).** Thứ tự submit rồi `armJob` giữ nguyên (bất biến 7; đảo thứ tự là G2a, ngoài phạm vi). Hệ quả đã biết: nếu `armJob` ném (`bad_alloc`) **sau khi** `mPool->submit` thành công thì `runBlocking` ném ra caller (`Worker::runBlocking`, lời gọi `armJob` ngay sau `mPool->submit`), còn job đã ở pool vẫn chạy tới cùng. Sổ đã hoàn tác (không timer, không entry, theo bảo đảm trên), nên khi job xong event `JobResult` mà `deliverJobResult` gửi về được `dispatchJobResult` xử lý như kết quả muộn: `matchJobResult` trả `false`, kết quả bị bỏ và giải phóng. Command **không** nhận `onJobResult` hay `onJobTimeout` cho `jobId` đó (caller không nhận `jobId` vì hàm ném). Không có timer nên cũng không có `JobTimeout`.

**Dọn khi command dừng (Hình 8).** `Worker::stopCommand(id)`:

```cpp
mTimers.cancelAll(id);        // first: kills ReplyTimeout/JobTimeout timers of id
mLedger.commandStopped(id);   // then: erase tx (TidTable::erase each) and jobs of id
if (mCmds.erase(id) != 0) subLoad();
```

`commandStopped` đi theo `mTxByCmd`/`mJobsByCmd` (copy tập tid ra vector rồi xóa, như `worker.cpp:440-445`).

**Dừng hệ thống (bất biến 8).** `Worker::destroyAllCommands()`:

```cpp
mLedger.clearAll();        // TidTable::erase every pending tid, clear all four maps; jobs still finish on the pool, results dropped
mTimers = TimerHeap();     // AFTER clearAll: the new heap renumbers timers from 1
while (!mCmds.empty()) { ...unchanged... }
```

`clearAll` không đặt lại `mNextJobId` (như hôm nay). Thứ tự "`clearAll` trước heap mới" **không có test nào khóa**: chỉ được giữ bằng lệnh grep (4) ở §6.3 và bằng review; chưa từng kiểm bằng cách đảo hai dòng rồi chạy test. Lý do tin thứ tự này vô hại với test: `clearAll` không đụng timer. Test `shutdown_erases_pending_tids` và test hồi quy 3 chỉ kiểm hệ quả (tid bị xóa khỏi `TidTable`), không kiểm thứ tự.

**Bất biến J1** chuyển nguyên vào `TxLedger.h` (comment cạnh `mJobs`/`mJobsByCmd`): hai map đồng nhất, không có tập rỗng, mỗi job chờ có đúng một timer `JobTimeout` đang hoạt động với `arg == jobId`. Ledger duy trì: `armJob` thêm timer cùng lúc ghi job; `matchJobResult` gỡ timer; `matchJobTimeout` nhận timer đã bị `take`; `commandStopped` đi sau `cancelAll`; `clearAll` đi trước heap mới. Tx có bất biến tương tự với `ReplyTimeout`.

### 4.5 Vì sao không sửa `Context.h`/`Context.cpp`

`Context::sendRequest/sendReply/runBlocking` gọi `Worker::sendRequest/sendReply/runBlocking` (`Context.cpp:24-33`). Cả ba chữ ký giữ nguyên (C9); khác biệt nằm bên trong thân hàm. Không có lý do sửa `Context`.

### 4.6 Ghi chú `TidTable.h:10`

Chỉ đổi comment, không đổi code:

```cpp
// Process-wide routing table. Mutex inside. It does NOT decide the outcome of a request:
// the owning worker's TxLedger does (its pending-tx map). erase() is only called from TxLedger.cpp.
```

### 4.7 Hình các lớp và luồng

Hình lớp/thành phần — đích (b1):

```mermaid
flowchart TB
  subgraph wt["Thread worker, không khóa"]
    W["Worker<br/>hàng đợi, vòng lặp, guarded, thống kê<br/>bảng command, mShuttingDown, tCurrentWorker<br/>submit BlockingPool"]
    H["TimerHeap<br/>Worker sở hữu"]
    L["TxLedger: sổ giao dịch<br/>tx chờ, job chờ, cấp jobId<br/>trả bool, không gọi callback"]
    C["Command của app<br/>onMessage, onReplyTimeout<br/>onJobResult, onJobTimeout"]
    X["Context<br/>chữ ký giữ nguyên"]
  end
  T[("TidTable<br/>toàn tiến trình, có mutex")]
  S["ISender<br/>hôm nay là MessageRouter"]
  P["BlockingPool"]
  W -->|"matchReply, matchJobResult, matchReplyTimeout, matchJobTimeout"| L
  L -->|"true hoặc false"| W
  W -->|"gọi on... sau khi khớp"| C
  C -->|"sendRequest, sendReply, runBlocking"| X
  X --> W
  W -->|"sendRequest, sendReply, newJobId, armJob<br/>commandStopped, clearAll"| L
  W -->|"sở hữu, truyền tham chiếu lúc dựng"| H
  L -->|"add và take ReplyTimeout, JobTimeout"| H
  L -->|"allocAndInsert, erase"| T
  L -->|"send, ISender& do Worker truyền"| S
  W -->|"submit"| P
```

Hình luồng — gửi request rồi reply hoặc timeout:

```mermaid
sequenceDiagram
  participant Cmd as Command
  participant W as Worker
  participant L as TxLedger
  participant T as TidTable
  participant S as ISender
  participant H as TimerHeap
  Cmd->>W: sendRequest(req, to, timeoutMs) qua Context
  W->>W: kiểm thread, kiểm loại bản tin, GetSender
  W->>L: sendRequest(cmd, sender, req, to, timeoutMs, awaitReply = !mShuttingDown)
  L->>T: allocAndInsert(owner)
  T-->>L: tid (0 nếu bảng đầy: trả 0, không send)
  L->>S: send(to, req đã gắn tid)
  alt send lỗi hoặc awaitReply = false
    L->>T: erase(tid)
    L-->>W: 0 hoặc tid
  else bình thường
    L->>H: add ReplyTimeout(tid)
    L->>L: ghi tx chờ
    L-->>W: tid
  end
  W-->>Cmd: tid
  Note over W,L: Lượt sau, Reply vào hàng đợi
  W->>L: matchReply(tid, cmd)
  alt còn chờ và đúng command
    L->>L: xóa tx
    L->>T: erase(tid)
    L->>H: take(timerId)
    L-->>W: true
    W->>Cmd: onMessage(reply), bọc guarded
  else trễ, trùng, sai command
    L-->>W: false
    W->>W: bỏ
  end
  Note over W,H: Không có reply: timer đến hạn, Worker take rồi hỏi matchReplyTimeout, true thì onReplyTimeout
```

Hình dọn khi dừng:

```mermaid
flowchart TD
  A["Callback trả CMD_STOP hoặc ném exception"] --> B["Worker: mTimers.cancelAll(cmd)"]
  B --> C["TxLedger.commandStopped(cmd)"]
  C --> C1["xóa mọi tx của cmd, TidTable.erase từng tid"]
  C --> C2["xóa mọi job của cmd, job vẫn chạy, kết quả về sau bị bỏ"]
  C1 --> D["Worker: xóa command, subLoad"]
  C2 --> D
  S0["Dừng hệ thống: shutdownCommands, onShutdown, bỏ event"] --> S1["TxLedger.clearAll: TidTable.erase mọi tid, xóa hết"]
  S1 --> S2["Worker: mTimers = TimerHeap, hủy mọi command"]
```

---

## 5. Kế hoạch 4 commit

Mỗi commit build được và `make -C tests test` qua. Commit 0 (đường cơ sở và ba test hồi quy) là của Vân, **trước** commit 1; nằm ngoài bốn commit của Hưng. Người làm: Hưng (`platform/worker/`), Vân (test).

### 5.1 Commit 1 — thêm `TxLedger`, chưa dùng
- Thêm `platform/worker/TxLedger.h`, `TxLedger.cpp` (toàn bộ §4.1, gồm cả tx và job); `tests/worker_ledger_test.cpp` (test đơn vị §6.1).
- `Worker` chưa đổi; `worker.h` chưa include `TxLedger.h`.
- Qua: toàn bộ test hiện có (hành vi không đổi) + test mới của sổ.

### 5.2 Commit 2 — chuyển tx
- `worker.h`: include `TxLedger.h`; thêm `TxLedger mLedger` sau `mTimers`; xóa `PendingTx`, `mPendingTx`, `mTxByCmd`, `eraseTx`. `worker.cpp`: constructor thêm `mLedger(index, mTimers)`.
- Chuyển: `sendRequest`, `sendReply`, `dispatchReply`, nhánh ReplyTimeout của `dispatchTimers`, phần tx của `stopCommand`, phần tx của `destroyAllCommands` (gọi `mLedger.clearAll()` trước `mTimers = TimerHeap()`; phần job vẫn còn map cũ ở `Worker` trong commit này, clear như cũ).
- Qua: `worker_tx_test`, `worker_shutdown_test`, `worker_limits_test`, `worker_timer_test`, test hồi quy 1 và 3.

### 5.3 Commit 3 — chuyển job
- Xóa `PendingJob`, `mNextJobId`, `mPendingJobs`, `mJobsByCmd`, `eraseJob` khỏi `Worker`.
- Chuyển: `runBlocking` (`newJobId`/`armJob`), `dispatchJobResult`, nhánh JobTimeout, phần job của `stopCommand`/`destroyAllCommands` (nay `clearAll`/`commandStopped` đã gồm job).
- Qua: `worker_job_test`, test hồi quy 2 và 3.

### 5.4 Commit 4 — dọn và kiểm cấu trúc
- Bỏ include thừa (`<unordered_set>` trong `worker.h` nếu không còn dùng; `#include "TidTable.h"` trong `worker.cpp`); chuyển nốt comment J1 sang `TxLedger.h`; sửa ghi chú `TidTable.h:10` (§4.6); dọn comment cũ nhắc `mPendingTx`/`mPendingJobs`.
- Chạy lệnh kiểm cấu trúc §6.3 và ghi kết quả vào commit.
- Qua: toàn bộ `make -C tests test`.

Sau commit 4: Vân chạy `test` → `asan` → `tsan` (5/5) → `apps-check`; Tú và Dũng review theo §6.4.

---

## 6. Kế hoạch test

Lưới có sẵn (giữ, phải tiếp tục qua): `tests/worker_tx_test.cpp`, `worker_job_test.cpp`, `worker_shutdown_test.cpp`, `worker_limits_test.cpp`, `worker_timer_test.cpp`, `tid_table_test.cpp`, `timer_heap_test.cpp`, `router_test.cpp`, `stress_test.cpp`. **Đường cơ sở** (Vân, trước commit 1): `test`, `asan`, `tsan` trên `bae4a33`. `[CẦN XÁC NHẬN: số test và kết quả cơ sở trên bae4a33 — chưa chạy trong phiếu này]`.

### 6.1 Test đơn vị của sổ — `tests/worker_ledger_test.cpp`

Không dựng `Worker`, không thread. Dùng một `TimerHeap` thật và một `ISender` giả (ghi lại lời gọi, giá trị trả về cấu hình được; trong `send` giả ghi `TidTable::find(tid).has_value()`). Cuối mỗi test: `TidTable::size()` về giá trị đầu test. Cách viết test: `tests/testlib.h`, `tests/test_helpers.h`.

| Test | Kịch bản | Mong đợi |
|---|---|---|
| `match_reply_once` | `sendRequest` (await=true) rồi `matchReply(tid, cmd)` hai lần | lần 1 `true`, lần 2 `false`; `txCount()==0`; `TidTable::find(tid)` rỗng; `timers.activeCount()==0` |
| `match_reply_wrong_command_keeps_tx` | `matchReply(tid, otherCmd)` | `false`; tx vẫn còn (`txCount()==1`, tid vẫn trong `TidTable`); `matchReply(tid, cmd)` sau đó `true` |
| `timeout_after_reply_returns_false` | khớp reply rồi `matchReplyTimeout(tid, cmd)` | `false` (và ngược lại: timeout trước thì `matchReply` sau `false`) |
| `command_stopped_erases_only_that_command` | cmd A có 2 tx + 1 job, cmd B có 1 tx + 1 job; `commandStopped(A)` | `txCountOf(A)==0`, `jobCountOf(A)==0`; tid của A không còn trong `TidTable`; B nguyên vẹn; `matchJobResult(jobA, A)` sau đó `false` |
| `clear_all_erases_every_tid` | 3 tx + 2 job; `clearAll()` | `txCount()==0`, `jobCount()==0`; `TidTable::size()` về mức đầu; `newJobId()` kế tiếp **lớn hơn** mọi id cũ (không đặt lại) |
| `send_failure_erases_tid` | sender giả trả `-1` | trả `0`; không tid thừa trong `TidTable`; không entry; `timers.activeCount()==0` |
| `no_await_reply_erases_tid_returns_tid` | `awaitReply=false` | trả `tid != 0`; `TidTable::find(tid)` rỗng; không entry, không timer |
| `tid_visible_in_table_during_send` | trong `send` giả đọc `TidTable::find(tid)` | có giá trị (bất biến 4: vào bảng trước send) |
| `table_full_returns_zero_without_send` | nhồi `TidTable::kMaxPendingTx` mục bằng `allocAndInsert` (dọn sau), rồi `sendRequest` | trả `0`; sender giả **không** được gọi. `[GIẢ ĐỊNH]` 2^20 lần chèn đủ nhanh; nếu quá ~1 giây thì Hưng/Vân bỏ test này và ghi lý do |
| `job_ids_nonzero_and_increasing` | `newJobId()` nhiều lần | khác 0, tăng dần, không lặp |
| `job_arm_then_result_once` | `newJobId`, `armJob`, `matchJobResult` hai lần | `true` rồi `false`; timer gỡ; `jobCount()==0` |
| `job_timeout_after_result_false` | `matchJobResult` rồi `matchJobTimeout` | `false` |
| `job_timeout_wins_then_result_false` | (giả lập Worker `take` timer) `matchJobTimeout` rồi `matchJobResult` | `true` rồi `false` |
| `unarmed_job_is_not_matched` | `newJobId` nhưng không `armJob` (mô phỏng submit lỗi), rồi `matchJobResult(id, cmd)` | `false`; `jobCount()==0`; `timers.activeCount()==0` |
| `reentrant_send_after_match` | `matchReply` trả `true`, ngay sau đó `sendRequest` lần nữa | thành công, tid mới ≠ tid cũ (sổ không trả tham chiếu: bất biến 6) |
| `send_reply_sets_tid_and_sends` | `sendReply(sender, rsp, to, tid)` | `rsp.getTID()==tid`; sender nhận 1 lần; trả `true`; trả `false` khi sender lỗi; không đụng `TidTable` |

Sổ là class mới nên các test này **không có "fail trên code cũ"** (đề xuất mục 5.2); chúng khóa hợp đồng của sổ.

### 6.2 Test hồi quy (Vân viết trước commit 1; **qua** trên code cũ và phải tiếp tục qua)

| Test | File | Kịch bản | Mong đợi |
|---|---|---|---|
| `reply_for_other_command_is_dropped` | `tests/worker_tx_test.cpp` | Command A gửi request, lấy `tid`; app giao reply tới worker với `CommandRef` cùng worker nhưng `id` của command B (cách dựng ref sai id: xem `test_helpers.h`/cách `deliverReply` được dùng trong file); sau đó giao reply đúng | reply sai id bị bỏ (A không nhận); reply đúng sau đó A nhận đúng một lần; không `onReplyTimeout`. Phủ nhánh kiểm command (`worker.cpp:330`) |
| `stop_command_with_tx_and_job_cleans_both` | `tests/worker_job_test.cpp` | Một command vừa `sendRequest` (không ai trả lời) vừa `runBlocking` (job chạy lâu), rồi trả `CMD_STOP` | `TidTable::find(tid)` rỗng; không `onReplyTimeout`, không `onJobTimeout`; kết quả job về sau bị bỏ |
| `shutdown_with_tx_and_job_cleans_both` | `tests/worker_shutdown_test.cpp` | Như trên nhưng gọi `WorkerManagement::Shutdown()` khi cả hai còn chờ | `TidTable::size()` về như trước; không callback nào sau `onShutdown` |

`[GIẢ ĐỊNH]` ba test nằm ở các file trên theo chủ đề; Vân đổi chỗ nếu thấy hợp hơn.

### 6.3 Kiểm cấu trúc — một lệnh grep, Vân chạy ở phiếu kiểm thử

`[GIẢ ĐỊNH Quân]` chạy bằng tay và ghi kết quả vào báo cáo bước; không thêm script hay đích Makefile. Chạy từ gốc repo, sau commit 4 (đường dẫn WSL `{WSL_DIR}` = `/mnt/c/Works/ccplatform`):

```bash
cd {WSL_DIR}
# (1) send / allocAndInsert / TidTable::erase chỉ còn trong TxLedger.cpp (loại định nghĩa trong TidTable.* và test)
grep -rnE "[>.]send\(|TidTable::(allocAndInsert|erase)" platform/worker --include=*.cpp --include=*.h \
  --exclude='TidTable.*' --exclude='*Ledger*'
# (2) worker.h / worker.cpp không còn thành viên sổ
grep -nE "mPendingTx|mTxByCmd|mPendingJobs|mJobsByCmd|mNextJobId|PendingTx|PendingJob|eraseTx|eraseJob" \
  platform/worker/worker.h platform/worker/worker.cpp
# (3) sổ không biết command, Context, thread, khóa, guarded, messaging, transport
grep -nE "ICommand|Context|guarded|tCurrentWorker|mShuttingDown|ILock|IThread|ICondition|messaging/|transport/|worker\.h|WorkerManagement" \
  platform/worker/TxLedger.h platform/worker/TxLedger.cpp
# (3b) TxLedger.h không include TidTable.h (C3; chỉ riêng header, TxLedger.cpp được include)
grep -n '#include "TidTable.h"' platform/worker/TxLedger.h
# (4) clearAll đứng trước mTimers = TimerHeap()
grep -n -B4 "mTimers = TimerHeap()" platform/worker/worker.cpp
# (5) không đổi ICommand, Context, TidTable (trừ comment), ISender, messaging, transport
git diff --stat main..HEAD -- platform/command platform/worker/Context.h platform/worker/Context.cpp \
  platform/worker/ISender.h platform/worker/TidTable.cpp platform/messaging platform/transport platform/include
git diff main..HEAD -- platform/worker/TidTable.h
```

Kết quả mong đợi: (1) **không in dòng nào**; (2) **không in dòng nào**; (3) **không in dòng nào** (comment trong sổ không dùng các từ này; nếu cần nhắc "command" dùng chữ thường `command`, không dùng tên kiểu); (3b) **không in dòng nào**; (4) in đoạn 5 dòng kết thúc ở `mTimers = TimerHeap();`, trong đó có `mLedger.clearAll();` nằm trước; (5) `--stat` rỗng; `TidTable.h` chỉ đổi đúng comment ở §4.6.

### 6.4 Đối chiếu mười bất biến

| # | Bất biến (đề xuất mục 3) | Phủ bởi |
|---|---|---|
| 1 | Khớp reply/timeout/job là việc của framework, trên thread worker, **trước** mọi `on*` | Lưới có sẵn: `duplicate_reply_is_dropped`, `late_reply_after_timeout_is_dropped`, `reply_wins_over_expired_timeout_same_turn`, `slow_job_times_out_then_result_dropped`, `result_and_timeout_same_turn_result_wins`; sổ không include `ICommand` (grep 3); đọc code: mỗi `on*` đứng sau một `matchXxx() == true` |
| 2 | `ICommand`, chữ ký public `Context` không đổi | grep 5 (`--stat` rỗng); `make -C tests apps-check` |
| 3 | Timer không qua hàng đợi; `take()` là trọng tài; event trước timer | `dropped_reply_becomes_reply_timeout`, `dropped_job_result_becomes_job_timeout`, `worker_timer_test`; đọc code `dispatchTimers`: `take` vẫn trước `matchXxxTimeout`; không `Event` mới |
| 4 | Thứ tự `allocAndInsert` → send → … | `tid_visible_in_table_during_send`, `table_full_returns_zero_without_send`, `send_failure_erases_tid`, `no_await_reply_erases_tid_returns_tid`, `send_failure_erases_tid_immediately` |
| 5 | `TidTable` giữ nguyên chỗ, vai, mutex | grep 5 (`TidTable.h` chỉ đổi comment, `TidTable.cpp` không đổi); `tid_table_test` |
| 6 | Khớp = còn chờ **và đúng command**, rồi xóa tx/job, TID, timer trước callback | `match_reply_once`, `match_reply_wrong_command_keeps_tx`, `timeout_after_reply_returns_false`, `reentrant_send_after_match`, `reply_for_other_command_is_dropped` |
| 7 | Job: submit pool trước; timer + ghi job chỉ sau submit thành công | `unarmed_job_is_not_matched`, `runBlocking_pool_full_returns_zero`, `job_ids_are_per_worker_and_nonzero`; đọc code `Worker::runBlocking` (`armJob` sau `submit`). Nếu `armJob` ném sau submit: job vẫn chạy, kết quả bị bỏ như kết quả muộn, command không nhận callback (§4.4); sổ hoàn tác sạch: `run_ledger_oom` (nhóm `armJob_*`) |
| 8 | Dọn đủ khi command dừng/dừng hệ thống; sổ xóa hết **trước** `mTimers = TimerHeap()` | `command_stopped_erases_only_that_command`, `clear_all_erases_every_tid`, `stop_with_pending_request_cleans_up`, `shutdown_erases_pending_tids`, `stop_command_with_tx_and_job_cleans_both`, `shutdown_with_tx_and_job_cleans_both`; grep 4 |
| 9 | `WorkerManagement::post` của app vẫn từ chối Start/Reply/JobResult | `post_rejects_reply_and_null_deliver`, `post_rejects_job_result_event`; `git diff` không đụng `WorkerManagement::post` |
| 10 | Kiểm thread và `mShuttingDown` ở Worker; sổ không gọi callback, chỉ trả giá trị | `send_request_off_thread_returns_zero`, `on_shutdown_can_send_request_without_waiting`, `pending_request_at_shutdown_no_reply_timeout`; grep 3 (không `tCurrentWorker`, `mShuttingDown`, `ICommand`); đọc API §4.1: không iterator/tham chiếu |

### 6.5 Thứ tự chạy kiểm thử (Vân, sau commit 4)
`make -C tests test` → `asan` → `tsan` (chạy lại binary thêm 4 lần, 5/5) → `apps-check`; tuần tự, không song song. Báo cáo bước: `docs/BAO-CAO-buoc1-worker-ledger.md` (tên Vân chốt), kèm kết quả §6.3.

---

## 7. Điều cần Dũng soát

1. C7/C8 và thứ tự khởi tạo thành viên (§4.3).
2. Lựa chọn Worker truyền `ISender&` thay vì sổ tự lấy (§4.2 mục 1).
3. `[GIẢ ĐỊNH]` ở test `table_full_returns_zero_without_send` (2^20 mục).
4. Không có gì ở đây đụng `ICommand`, `Context`, `TidTable`, `ISender`, thread hay khóa (G2b): nếu Hưng thấy cần, dừng và báo Quân.
