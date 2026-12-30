# LLD — Bước 2: Timer trong worker

| | |
|---|---|
| Phiên bản | 1.0 (2026-12-11) |
| Thiết kế tổng thể (HLD) | `docs/DESIGN-worker-event.md`: §4.3 vòng lặp worker, §4.4 timer trong worker, §5.4 command kết thúc, §6 luật thread, §10 bước 2 |
| Code nền | nhánh `main`, commit `e8a92f1` (bước 1 đã xong) |
| Nhánh thực hiện | `feature/worker-event-step2`, tạo từ `main` |
| Người review | Claude, đối chiếu code với tài liệu này (xem §11) |

Tài liệu này đủ để code mà không cần đọc lại lịch sử thảo luận. Khi tài liệu này và HLD mâu thuẫn, **tài liệu này thắng** với những gì thuộc bước 2; hãy ghi lại chỗ mâu thuẫn trong mô tả PR.

---

## 1. Bối cảnh: code hiện tại cần biết

### 1.1 Mô hình worker (đã có từ bước 1)

- `CCWorker::WorkerManagement` (`platform/worker/worker.h`) quản lý N `Worker`.
  - Mỗi `Worker` có một thread (`IThread`, kiểu `STD_THREAD`) và một hàng đợi `std::deque<Event> mQueue`.
  - Hàng đợi được bảo vệ bằng `mLock` (`ILock`, kiểu `STD_MUTEX_LOCK`) và `mCond` (`ICondition`).
- **Command** (`CCCommand::ICommand`) thuộc sở hữu của đúng một worker.
  - Worker giữ chúng trong `mCmds: unordered_map<CmdId, unique_ptr<ICommand>>`.
  - Command chỉ được tạo, gọi và huỷ trên thread của worker đó.
  - Callback trả `CMD_STOP` (0x01) thì command bị huỷ ngay trên thread worker. Mọi giá trị khác được coi là `CMD_CONTINUE`.
- `CmdId` là `uint64_t` lấy từ một bộ đếm atomic toàn cục, bắt đầu từ 1 và không bao giờ dùng lại.
- `CommandRef` = `{uint16_t worker; CmdId id;}`.
- Callback nhận một `CCWorker::Context&`. `Context` chỉ hợp lệ trong lúc callback chạy.
- `ICommand::onTimeout(Context&, uint64_t timerId)` đã có sẵn và **giữ nguyên chữ ký**.
- Vòng lặp hiện tại, `Worker::run()` trong `worker.cpp`:
  ```text
  loop:
    lock; while queue rỗng && running: mCond->wait(lock); running = mRunning; batch.swap(mQueue); unlock
    if !running: break
    for ev in batch: dispatch(ev)
  thoát: dropEvents(batch); destroyAllCommands()
  ```
- `worker.cpp` có `thread_local const Worker* tCurrentWorker`, được đặt trong suốt `run()` của worker đó. Biến này dùng để biết code đang chạy trên thread worker nào.

### 1.2 Timer hiện tại: adapter tạm của bước 1, sẽ bị bỏ

- `Context::startTimer(ms)` gọi `CCTimer::TimerManagement::getInstance()->start(ms, self())`. `TimerManagement` nằm ở `platform/timer/ITimer.cpp`.
- `TimerManagement` có một thread riêng (`NORMAL_PTHREAD` + `usleep`), quét mỗi 500 ms.
- Khi timer tới hạn, adapter `post` một `Event{type = EventType::CommandTimeout, timerId}` về worker. Worker gọi `onTimeout`.
- **Nhược điểm:**
  - Độ phân giải 500 ms.
  - `cancelTimer` chỉ là "best effort": timer đã rời hàng đợi timer thì vẫn có thể tới.
  - Command có thể huỷ timer của command khác, vì id timer là id toàn cục.
  - Dùng API không portable (`pthread`, `usleep`).

### 1.3 Bộ test

- `tests/testlib.h`:
  - `TEST(name) { ... }`
  - `CHECK(cond)`: ghi lỗi rồi chạy tiếp.
  - `REQUIRE(cond)`: ghi lỗi rồi `return`.
  - `bool waitUntil(std::function<bool()> pred, int timeoutMs = 2000)`.
- `tests/test_helpers.h`:
  - `TestMsg`;
  - `Probe`: bộ đếm atomic và vector được bảo vệ bằng `mtx`; hook `startHook` và `timeoutHook`;
  - `ProbeCmd(shared_ptr<Probe>, int startRet, int msgRet)`;
  - `WorkerSession(n)`: RAII gọi `Init`/`Shutdown`.
- Build và chạy trên Linux/WSL, từ thư mục gốc repo:
  - `make -C tests test`: build thường.
  - `make -C tests asan`: AddressSanitizer + UBSan.
  - `make -C tests tsan`: ThreadSanitizer.
  - `make -C tests apps-check`: kiểm tra cú pháp `server/server.cpp` và `m2m/client.cpp`.
- Chạy một test: `tests/build/run_tests_plain <tên_test>`.
- Makefile tự lấy mọi file `tests/*_test.cpp` và mọi `.cpp` trong các thư mục ở `PLATFORM_DIRS`.

---

## 2. Phạm vi

**Trong phạm vi**
1. Thêm `ICondition::waitUntil` (chờ có deadline).
2. Thêm class `TimerHeap` (mới).
3. Worker tự quản lý timer: vòng lặp chờ tới deadline gần nhất; xử lý event trước rồi mới tới timer.
4. `Context::startTimer/cancelTimer` gọi thẳng worker.
5. Bỏ `EventType::CommandTimeout` và `Event::timerId`.
6. Xoá `platform/timer/`; bỏ `TimerManagement::Init()` trong `server` và `m2m`; sửa Makefile và `ccplatform.h`.
7. Cập nhật `docs/DESIGN-worker-event.md`.

**Ngoài phạm vi, không làm**
- Reply-timeout và `TimerKind::ReplyTimeout`: thuộc bước 3 (bảng TID).
- Timer lặp (periodic). Command tự đặt lại timer trong `onTimeout` nếu cần.
- Đặt timer từ thread khác thread worker.
- `cmdline/`, `client/`, `platform/mqtt*`, `platform/restapi`, `platform/restclient`, `platform/mqttm2mmessage`: bỏ qua, không cần compile được. Riêng `cmdline/main.cpp` và `client/client.cpp` vẫn gọi `TimerManagement`: **không sửa**. (Phần MQTT/oneM2M/REST và app `cmdline` đã bỏ khỏi dự án này.)
- Transport (`platform/transport`): không đụng tới.

---

## 3. Ràng buộc bắt buộc

| # | Ràng buộc |
|---|---|
| C1 | C++17, g++, `-pthread`. Không thêm thư viện ngoài. |
| C2 | Code mới trong `platform/` chỉ dùng thread, mutex và condition qua `IThread`/`ILock`/`ICondition`. `std::thread`, `std::mutex` và `std::condition_variable(_any)` chỉ được có trong `platform/thread/` và `platform/lock/`. Không dùng `pthread_*`, `usleep`, `<unistd.h>`. Được dùng `std::chrono` và `std::atomic`. |
| C3 | Timer chỉ dùng `std::chrono::steady_clock`. |
| C4 | `timerId` là `uint64_t`, đếm tăng **trong từng worker**, bắt đầu từ 1, không dùng lại. 0 là không hợp lệ. Hai worker khác nhau có thể có cùng `timerId`; điều này không sao, vì id chỉ có nghĩa với command sở hữu nó. |
| C5 | `TimerHeap` và mọi trạng thái timer chỉ được thread worker chạm tới, **không lock**. |
| C6 | Trong mỗi vòng lặp: xử lý hết event trong batch **trước**, rồi mới tới timer. |
| C7 | Huỷ timer là **chính xác**: sau khi `cancelTimer(id)` trả về, `onTimeout(id)` không bao giờ được gọi, kể cả khi timer đã tới hạn trong cùng vòng. |
| C8 | `cancelTimer` chỉ có tác dụng với timer của chính command gọi nó. Id lạ, id đã chạy, id đã huỷ hay id của command khác: không làm gì, không log lỗi. |
| C9 | Command kết thúc (`CMD_STOP`, exception trong callback, `Shutdown`) thì mọi timer của nó bị xoá. Không có `onTimeout` sau khi command đã dừng. |
| C10 | Timer đặt **trong lúc đang bắn timer** chỉ được xét ở vòng sau, kể cả timer 0 ms. Một chuỗi timer 0 ms không được bỏ đói event. |
| C11 | `ms` lớn hơn `kMaxTimerMs = 2^40` (khoảng 34,8 năm) bị kẹp về `kMaxTimerMs`. Không được tràn số. |
| C12 | **Layering:** `platform/command` và `platform/worker` không include gì từ `platform/transport`, và ngược lại. |
| C13 | File có sẵn giữ nguyên kiểu xuống dòng như trong repo (xem §10.3). File mới dùng LF. |
| C14 | Quy ước code: theo file xung quanh (tab, namespace `CCWorker`/`CCLock`, header guard dạng `NAME_H_CCPLATFORM`, log bằng `LogPrint(ERROR_LOG, ...)` từ `../log/ILog.h`). Comment trong code viết bằng tiếng Anh. |

---

## 4. Tổng quan sau thay đổi

```text
 thread bất kỳ ──post(Event)──► Worker k ─────────────────────────────────────────────┐
                                │ mLock + mCond (ICondition::wait / waitUntil)        │
                                │ mQueue (deque<Event>)                               │
                                ├──────────── chỉ thread worker k ───────────────────┤
                                │ mCmds   : CmdId → unique_ptr<ICommand>              │
                                │ mTimers : TimerHeap                                 │
                                └─────────────────────────────────────────────────────┘
 Command callback ──Context::startTimer/cancelTimer──► Worker::startTimer/cancelTimer ──► mTimers
```

`platform/timer/` không còn, và không còn thread timer riêng.

---

## 5. Thiết kế chi tiết

### 5.1 `ICondition::waitUntil`

**File:** `platform/lock/ILock.h` (CRLF), `platform/lock/std_condition.h`, `platform/lock/std_condition.cpp`.

```cpp
// platform/lock/ILock.h, in class ICondition (add #include <chrono>)
// lock must be held by the caller. Returns false if the deadline has passed, true if woken
// (by notify or spuriously): always wait in a predicate loop.
virtual bool waitUntil(ILock& lock, std::chrono::steady_clock::time_point deadline) = 0;
```

```cpp
// StdCondition: mCond is std::condition_variable_any, like wait()
bool StdCondition::waitUntil(ILock& lock, std::chrono::steady_clock::time_point deadline) {
	return mCond.wait_until(lock, deadline) == std::cv_status::no_timeout;
}
```

- Deadline đã qua thì trả `false` ngay.
- Không có cài đặt `ICondition` nào khác cần sửa. Nếu `grep -rn ": public ICondition\|public CCLock::ICondition" platform` tìm thấy thêm cài đặt khác thì phải cài đặt cho cả chúng.

### 5.2 `TimerHeap` (mới)

**File:** `platform/worker/TimerHeap.h`, `platform/worker/TimerHeap.cpp` (LF).

```cpp
#ifndef TIMER_HEAP_H_CCPLATFORM
#define TIMER_HEAP_H_CCPLATFORM
#include <stdint.h>
#include <chrono>
#include <queue>
#include <unordered_map>
#include <unordered_set>
#include <vector>
#include "../command/CommandTypes.h"

namespace CCWorker {
	// Timers of one worker. Single-threaded: only that worker's thread uses it (no lock).
	// Cancelling only unregisters the id; its heap entry is skipped when it reaches the top.
	class TimerHeap {
		public:
			using Clock = std::chrono::steady_clock;
			static constexpr uint64_t kMaxTimerMs    = 1ull << 40;  // larger ms is clamped
			static constexpr size_t   kCompactSlack  = 1024;        // see compactIfNeeded()

			struct Fired { CCCommand::CmdId cmd; uint64_t timerId; };

			// Registers a one-shot timer for cmd, due at now + min(ms, kMaxTimerMs).
			// Returns its id: 1, 2, 3 ... (never 0, never reused).
			uint64_t add(CCCommand::CmdId cmd, Clock::time_point now, uint64_t ms);

			// true if timerId was active and owned by cmd (it is then unregistered); false otherwise.
			bool     cancel(CCCommand::CmdId cmd, uint64_t timerId);

			// Unregisters every active timer of cmd.
			void     cancelAll(CCCommand::CmdId cmd);

			// Earliest deadline among active timers. Pops cancelled entries off the top.
			// false if there is no active timer.
			bool     nextDeadline(Clock::time_point& out);

			// Pops every heap entry with deadline <= now, in (deadline, timerId) order, and appends
			// those still active to out. They STAY ACTIVE until take(): a cancel() in between wins.
			void     collectExpired(Clock::time_point now, std::vector<Fired>& out);

			// Unregisters an active timer. true if it was active.
			bool     take(uint64_t timerId);

			size_t   activeCount() const { return mActive.size(); }
			size_t   heapSize()    const { return mHeap.size(); }   // for tests

		private:
			struct Entry { Clock::time_point deadline; uint64_t timerId; CCCommand::CmdId cmd; };
			struct Later {   // min-heap on (deadline, timerId)
				bool operator()(const Entry& a, const Entry& b) const {
					if (a.deadline != b.deadline) return a.deadline > b.deadline;
					return a.timerId > b.timerId;
				}
			};
			void unregister(uint64_t timerId, CCCommand::CmdId cmd);
			void compactIfNeeded();

			std::priority_queue<Entry, std::vector<Entry>, Later>                       mHeap;
			std::unordered_map<uint64_t, CCCommand::CmdId>                              mActive;  // timerId → owner
			std::unordered_map<CCCommand::CmdId, std::unordered_set<uint64_t>>          mByCmd;   // owner → timerIds
			uint64_t                                                                    mNextId = 1;
	};
}
#endif
```

**Thuật toán:**

| Hàm | Thuật toán | Độ phức tạp |
|---|---|---|
| `add` | `ms = min(ms, kMaxTimerMs)`; `deadline = now + std::chrono::milliseconds(ms)`; `id = mNextId++`; push `Entry`; `mActive[id] = cmd`; `mByCmd[cmd].insert(id)`; trả `id` | O(log n) |
| `cancel` | Tìm `id` trong `mActive`. Không có, hoặc chủ khác `cmd`, thì trả `false`. Ngược lại `unregister(id, cmd)`, `compactIfNeeded()`, trả `true` | O(1), có lúc O(n) khi gọn heap |
| `cancelAll` | Tìm `cmd` trong `mByCmd`. Xoá mọi id của nó khỏi `mActive`, xoá key `cmd`, rồi `compactIfNeeded()` | O(k) |
| `nextDeadline` | Trong khi heap không rỗng và `mActive` không chứa `top.timerId`: `pop`. Rỗng thì trả `false`; ngược lại `out = top.deadline`, trả `true` | O(log n) trung bình |
| `collectExpired` | Trong khi heap không rỗng và `top.deadline <= now`: lấy `e = top`, `pop`; nếu `mActive` có `e.timerId` thì `out.push_back({e.cmd, e.timerId})` | O(m log n) |
| `take` | Tìm `id` trong `mActive`. Không có thì trả `false`; ngược lại `unregister(id, owner)`, trả `true` | O(1) |
| `unregister` | Xoá khỏi `mActive`; xoá khỏi `mByCmd[cmd]`, và nếu set rỗng thì xoá luôn key | O(1) |
| `compactIfNeeded` | Nếu `mHeap.size() > 2 * mActive.size() + kCompactSlack`: dựng lại heap chỉ với các entry còn trong `mActive` | O(n) khi chạy, khấu hao O(1) |

**Bất biến** (reviewer sẽ kiểm tra):
- I1: `mActive` và `mByCmd` luôn khớp nhau: mọi `(id → cmd)` trong `mActive` đều có `id ∈ mByCmd[cmd]` và ngược lại. Không có set rỗng trong `mByCmd`.
- I2: Mọi id trong `mActive` hoặc còn đúng một entry trong `mHeap`, hoặc vừa được `collectExpired` lấy ra và chưa `take`. Trạng thái thứ hai chỉ tồn tại bên trong một vòng `dispatchTimers` (§5.3.3).
- I3: `mNextId` chỉ tăng.

**Vì sao có `compactIfNeeded`:** huỷ timer chỉ gỡ đăng ký, còn entry vẫn nằm trong heap tới khi tới hạn. Nếu một command liên tục đặt timer dài rồi huỷ, heap sẽ phình mãi. Việc dựng lại heap giới hạn kích thước ở khoảng `2 × active + 1024`.

### 5.3 `Worker`

**File:** `platform/worker/worker.h`, `platform/worker/worker.cpp` (cả hai lưu LF trong repo).

#### 5.3.1 Thay đổi khai báo

```cpp
// worker.h: #include "TimerHeap.h"
class Worker {
	public:
		...
		// Worker thread only (called through Context). Elsewhere: logs an error and returns 0 / does nothing.
		uint64_t startTimer (CCCommand::CmdId cmd, uint64_t ms);
		void     cancelTimer(CCCommand::CmdId cmd, uint64_t timerId);
	private:
		...
		void dispatchTimers();
		void stopCommand(CCCommand::CmdId id);              // cancelAll timers, erase, subLoad
		template <class F> int guarded(CCCommand::CmdId id, F&& call);  // shared try/catch, see 5.3.4
		...
		// Worker thread only.
		std::unordered_map<CCCommand::CmdId, std::unique_ptr<CCCommand::ICommand>> mCmds;
		TimerHeap                                                                  mTimers;
		std::vector<TimerHeap::Fired>                                              mFired;   // reused buffer
};
```

#### 5.3.2 Vòng lặp `run()`

```text
for (;;)
    bool running
    {   LockGuard g(*mLock)
        while (mQueue.empty() && mRunning):
            TimerHeap::Clock::time_point d
            if (mTimers.nextDeadline(d)):
                if (!mCond->waitUntil(*mLock, d)) break      // hết giờ: ra ngoài xử lý timer
            else:
                mCond->wait(*mLock)
        running = mRunning
        batch.swap(mQueue)
    }
    if (!running) break
    for (ev : batch) dispatch(ev)                             // C6: event TRƯỚC
    batch.clear()
    dispatchTimers()                                          // C6: timer SAU
// thoát
dropEvents(batch)
destroyAllCommands()                                          // cũng xoá sạch mTimers
```

- Gọi `nextDeadline` khi đang giữ `mLock` là được: `mTimers` chỉ thread worker dùng, và lúc này đang ở thread worker. Gọi lại ở mỗi lần lặp, vì timer có thể vừa được đặt trong callback (C5: đặt timer không cần notify).
- `stop()` giữ nguyên: đặt `mRunning = false` dưới lock rồi `notifyAll()`. Lời gọi `waitUntil` đang chờ một deadline xa sẽ thức dậy ngay.

#### 5.3.3 `dispatchTimers()`

```text
mFired.clear()
mTimers.collectExpired(TimerHeap::Clock::now(), mFired)    // chụp danh sách MỘT lần: C10
for (f : mFired)
    if (!mTimers.take(f.timerId)) continue                  // đã bị huỷ trước đó trong vòng này: C7
    it = mCmds.find(f.cmd)
    if (it == end) continue                                 // phòng thủ; theo C9 không xảy ra
    ret = guarded(f.cmd, [&](Context& ctx){ return it->second->onTimeout(ctx, f.timerId); })
    if (ret == CMD_STOP) stopCommand(f.cmd)                 // cancelAll: các timer khác của nó trong mFired sẽ bị take() từ chối
```

- **Lưu ý:** trong callback, command khác có thể bị dừng và `mCmds` có thể thay đổi. Vì vậy phải `find` lại cho mỗi timer, không được giữ iterator qua các vòng.
- Không được dùng chung `mFired` ở chỗ nào khác, vì callback không thể gọi lồng vào `dispatchTimers`.

#### 5.3.4 Gọi callback an toàn

Gom phần `try/catch` hiện có trong `invoke` vào một helper, để `onStart`, `onMessage` và `onTimeout` dùng chung chính sách:

```cpp
template <class F> int Worker::guarded(CCCommand::CmdId id, F&& call) {
	Context ctx(*this, id);
	try { return call(ctx); }
	catch (const std::exception& e) { LogPrint(ERROR_LOG, "...threw: %s -- stopping it", e.what()); return CMD_STOP; }
	catch (...)                     { LogPrint(ERROR_LOG, "...unknown exception -- stopping it");  return CMD_STOP; }
}
```

- Nội dung log giữ như hiện tại (worker index, command id).
- `invoke(cmd, ev)` vẫn xử lý `Start`/`Message` qua `guarded`. Bỏ nhánh `CommandTimeout`.

#### 5.3.5 `stopCommand`, `startTimer`, `cancelTimer`, `destroyAllCommands`

```text
stopCommand(id):        mTimers.cancelAll(id); mCmds.erase(id); subLoad()
                        → dùng cho mọi nhánh CMD_STOP: dispatch, dispatchStart, dispatchTimers.
                        Command bị huỷ (destructor chạy) SAU khi timer của nó đã được gỡ.

startTimer(cmd, ms):    if (tCurrentWorker != this) { LogPrint(ERROR_LOG, ...); return 0; }
                        return mTimers.add(cmd, TimerHeap::Clock::now(), ms)

cancelTimer(cmd, id):   if (tCurrentWorker != this) { LogPrint(ERROR_LOG, ...); return; }
                        mTimers.cancel(cmd, id)            // kết quả bool bị bỏ qua: C8

destroyAllCommands():   như hiện tại, và trước đó `mTimers = TimerHeap();`
```

- `startTimer` gọi trong `onStart` phải chạy được. Điều này đúng sẵn, vì `dispatchStart` đã đưa command vào `mCmds` trước khi gọi `onStart`.
- Nếu `onStart` đặt timer rồi trả `CMD_STOP`, `stopCommand` sẽ gỡ timer đó.

### 5.4 `Context`

**File:** `platform/worker/Context.h`, `platform/worker/Context.cpp` (LF).

```cpp
uint64_t Context::startTimer(uint64_t ms)        { return mWorker.startTimer(mId, ms); }
void     Context::cancelTimer(uint64_t timerId)  { mWorker.cancelTimer(mId, timerId); }
```

- Bỏ `#include "../timer/ITimer.h"`.
- Thay comment của `cancelTimer` trong `Context.h` bằng:
  ```cpp
  // Exact: after cancelTimer returns, onTimeout for that id never arrives. Cancelling another
  // command's timer, or an unknown, fired or cancelled id, does nothing.
  ```
- Comment của `startTimer` thêm: `ms` lớn hơn khoảng 34 năm bị kẹp lại; 0 nghĩa là ở vòng lặp kế tiếp.
- Nếu `platform/command/ICommand.h` còn comment nhắc tới "step-1 adapter" ở `onTimeout`, sửa cho khớp với C7.

### 5.5 `Event`

**File:** `platform/worker/Event.h` (LF).

- `enum class EventType { Start, Message };`
- Bỏ field `timerId`.
- Mọi chỗ dùng `EventType::CommandTimeout` hoặc `ev.timerId` phải biến mất (`grep` kiểm tra ở §10).

### 5.6 Gỡ `platform/timer/` và cập nhật app

| File | Thay đổi | Line ending trong repo |
|---|---|---|
| `platform/timer/*` (`ITimer.{h,cpp}`, `monotic_timer.{h,cpp}`, `timer_define.h`, `Makefile`) | `git rm` | — |
| `platform/include/ccplatform.h` | bỏ `#include "timer/ITimer.h"` | LF |
| `platform/Makefile` | bỏ `timer` khỏi `SUBDIRS` | **CRLF** |
| `tests/Makefile` | bỏ `timer` khỏi `PLATFORM_DIRS` | LF |
| `server/server.cpp` | bỏ dòng `CCTimer::TimerManagement::Init () ;` | LF |
| `m2m/client.cpp` | bỏ dòng `CCTimer::TimerManagement::Init () ;` | LF |
| `tests/timer_adapter_test.cpp` | `git rm`, thay bằng `tests/worker_timer_test.cpp` | — |

`platform/utils/time_utils.*` giữ nguyên, vì code khác còn dùng.

### 5.7 Tài liệu `docs/DESIGN-worker-event.md`

Viết bằng tiếng Việt và chỉ sửa đúng các chỗ sau:
- **§10 bước 2:** đánh dấu **Đã xong**, kèm nhánh và commit code cuối. Ghi chú:
  - đã bỏ `TimerManagement`/`ITimer`;
  - huỷ timer chính xác, chỉ huỷ được timer của chính mình;
  - có `kMaxTimerMs`;
  - `TimerKind::ReplyTimeout` để sang bước 3.
- **§10 bước 1:** bỏ gạch đầu dòng "Ngoại lệ tạm thời về tính portable…".
- **§6:** bỏ câu "Adapter timer tạm của bước 1…" trong đoạn thứ tự lock.
- **§4.4:** thêm hai ý:
  - timer đặt trong lúc đang bắn timer chỉ được xét ở vòng sau;
  - heap tự dựng lại khi số entry đã huỷ quá nhiều.

---

## 6. Luồng xử lý

**Đặt timer rồi timer bắn**
```text
callback ─ ctx.startTimer(100) ─► Worker::startTimer ─► mTimers.add(cmd, now, 100) → id
... vòng lặp: queue rỗng → nextDeadline = t+100 → waitUntil(t+100) → false
dispatchTimers: collectExpired → [{cmd,id}] → take(id) ✓ → onTimeout(ctx, id)
```

**Huỷ trong cùng vòng (C7)**
```text
A và B (cùng cmd) đều đã tới hạn → mFired = [A, B]
take(A) ✓ → onTimeout(A) → ctx.cancelTimer(B) → mTimers.cancel(cmd, B) = true
take(B) ✗ → bỏ qua
```

**Message dừng command trong cùng vòng với timer đã tới hạn (C6, C9)**
```text
batch = [Message] ; timer T của cmd đã tới hạn
dispatch(Message) → CMD_STOP → stopCommand(cmd) → cancelAll(cmd) gỡ T
dispatchTimers → collectExpired: T không còn active → không có trong mFired
```

**Chuỗi timer 0 ms (C10)**
```text
mFired = [T1] → onTimeout(T1) → startTimer(0) = T2   (T2 nằm trong heap, không có trong mFired)
hết vòng → vòng sau: lấy queue (message nếu có) → dispatch → rồi mới tới T2
```

**Shutdown khi còn timer dài**
```text
worker đang waitUntil(t + 1h) ─ stop(): mRunning=false, notifyAll ─► thức dậy → thoát vòng
→ dropEvents → destroyAllCommands (mTimers = {}) → join
```

---

## 7. Luật thread

| Dữ liệu | Ai đọc/ghi | Bảo vệ |
|---|---|---|
| `mQueue`, `mRunning` | mọi thread (`post`, `stop`), worker | `mLock` + `mCond` |
| `mCmds`, `mTimers`, `mFired` | chỉ thread worker | không lock |
| `Context` | chỉ trong callback đang chạy | không lưu lại |

- Không có chỗ nào giữ hai lock cùng lúc.
- Callback chạy khi **không** giữ `mLock`.

---

## 8. Lỗi và các trường hợp biên

| Trường hợp | Hành vi |
|---|---|
| `startTimer(0)` | Tới hạn ngay, được xét ở `dispatchTimers` của vòng hiện tại nếu đặt trong lúc xử lý event, hoặc vòng sau nếu đặt trong `onTimeout`. |
| `startTimer(UINT64_MAX)` | Kẹp về `kMaxTimerMs`. Không bắn trong thực tế. |
| `cancelTimer(0)`, id lạ, id của command khác | Không làm gì. |
| `onTimeout` ném exception | Log ERROR, coi như `CMD_STOP`: command bị huỷ, timer của nó bị gỡ. |
| `Context` được dùng ngoài thread worker | `startTimer` trả 0, `cancelTimer` không làm gì, log ERROR. |
| Đồng hồ hệ thống bị chỉnh | Không ảnh hưởng (`steady_clock`). |
| Timer của command đã dừng | Bị gỡ trong `stopCommand`, không bao giờ bắn. |

---

## 9. Đặc tả test

Mỗi test đặt mọi thời gian chờ có giới hạn qua `waitUntil(...)`, hoặc `std::this_thread::sleep_for` cho các khoảng "chờ để chắc là không có gì xảy ra". Không test nào được phép treo khi thất bại. Trong test có dùng `WorkerSession`, hãy khai báo `WorkerSession` **sau** các biến local mà hook capture theo tham chiếu, để nó bị huỷ trước chúng.

### 9.1 `tests/lock_test.cpp` (thêm)

| Test | Kịch bản và kiểm tra |
|---|---|
| `condition_wait_until_times_out` | Không ai notify. Deadline = now + 50 ms. Lặp `while (cond->waitUntil(lock, d)) {}`. Kiểm tra: thời gian đã trôi ≥ 50 ms và < 1000 ms. |
| `condition_wait_until_wakes_on_notify` | Một `std::thread` ngủ 20 ms, đặt `flag` dưới lock rồi `notifyOne()`. Bên chờ dùng deadline now + 5000 ms và lặp `while (!flag && waitUntil(...))`. Kiểm tra: `flag == true` và thời gian đã trôi < 1000 ms. |
| `condition_wait_until_past_deadline_returns_false` | Deadline = now − 1 ms. Kiểm tra: `waitUntil` trả `false` và trả về trong dưới 100 ms. |

### 9.2 `tests/timer_heap_test.cpp` (mới, không dùng thread)

Đặt `T0 = Clock::now()`, `c1 = 1`, `c2 = 2`, viết tắt `ms(x) = std::chrono::milliseconds(x)`.

| Test | Kiểm tra |
|---|---|
| `heap_ids_start_at_1_and_increase` | 3 lần `add` trả về 1, 2, 3. |
| `heap_collects_in_deadline_order` | `add` 30, 10, 20 ms; `collectExpired(T0+ms(30))` → các id theo thứ tự deadline 10, 20, 30. |
| `heap_equal_deadlines_ordered_by_id` | 3 timer cùng 10 ms → thứ tự id tăng dần. |
| `heap_collects_only_expired` | 10 ms và 50 ms; `collectExpired(T0+ms(15))` → 1 phần tử; `activeCount()==2` (chưa `take`). |
| `heap_take_once` | `collect` rồi `take(id)==true`; `take(id)==false` lần nữa; `activeCount()==0`. |
| `heap_cancel_semantics` | `cancel(c1,id)==true`; lần hai `false`; `cancel(c1, 999)==false`; với id đã `take` thì `false`. |
| `heap_cancel_by_other_cmd_rejected` | `add(c1)` → `cancel(c2, id)==false`; `activeCount()==1`. |
| `heap_cancel_after_collect_before_take` | `collect` thấy id; `cancel(c1,id)==true`; `take(id)==false`. |
| `heap_cancelAll_only_that_command` | c1 có 2 timer, c2 có 1; `cancelAll(c1)` → `activeCount()==1`; `collectExpired(T0+ms(1000000))` chỉ có timer của c2. |
| `heap_nextDeadline_skips_cancelled` | 10 ms (đã huỷ) và 20 ms → `nextDeadline==T0+ms(20)`; heap rỗng → `false`. |
| `huge_ms_is_clamped_not_overflowed` | `add(c1, T0, UINT64_MAX)` → `nextDeadline == T0 + ms(kMaxTimerMs)`; `collectExpired(T0 + std::chrono::hours(1))` rỗng. |
| `heap_zero_ms_expires_at_now` | `add(c1, T0, 0)` → `collectExpired(T0)` có id đó. |
| `heap_compacts_after_mass_cancel` | 10000 lần `add(c1, T0, 3600000)` rồi `cancelAll(c1)` → `heapSize() <= kCompactSlack`; `activeCount()==0`. |

### 9.3 `tests/worker_timer_test.cpp` (mới, thay `timer_adapter_test.cpp`)

Thêm vào `Probe` trong `tests/test_helpers.h`:
- `std::function<int(CCWorker::Context&, const CCMessage::IMessage&, const CCCommand::Peer&)> msgHook;`: khi được đặt, giá trị trả về thay cho `msgRet`.
- `std::vector<char> order;`: ghi dưới `mtx`, `'S'` cho onStart, `'M'` cho onMessage, `'T'` cho onTimeout.

| Test | Kịch bản và kiểm tra |
|---|---|
| `timer_fires_once_with_returned_id` | `Init(1)`. onStart: `id = ctx.startTimer(100)`, trả CONTINUE. timeoutHook trả CONTINUE. Kiểm tra: `timeouts==1` trong 2 s; `timerIds[0]==id`; thời gian đã trôi ≥ 100 ms; chờ thêm 300 ms thì vẫn `==1`. |
| `timer_is_precise_not_ticked` | `startTimer(20)` → `onTimeout` tới trong khoảng [20 ms, 400 ms] tính từ lúc `create`. |
| `timers_fire_in_deadline_order` | onStart: `a=start(60)`, `b=start(20)`, `c=start(40)` → `timerIds == {b, c, a}`. |
| `cancelled_timer_never_fires` | onStart: `id=start(50)`; `cancelTimer(id)`. Chờ 400 ms → `timeouts==0`. |
| `cancel_in_same_round_is_honoured` | onStart: `a=start(10)`, `b=start(20)`, rồi busy-wait 60 ms (cả hai đã tới hạn). timeoutHook với `a`: `cancelTimer(b)`, CONTINUE. Chờ 400 ms → `timerIds == {a}`. |
| `cancel_other_commands_timer_is_rejected` | `Init(1)`. cmd1 onStart: `t=start(100)`, lưu vào `std::atomic<uint64_t>`. Tạo cmd2 sau đó; cmd2 onStart gọi `cancelTimer(t)`. Kiểm tra: cmd1 vẫn nhận `onTimeout(t)` trong 2 s. |
| `timer_after_command_stopped_never_fires` | `msgRet=CMD_STOP`. onStart: `start(100)`; gửi message ngay → `messages==1`, `destroyed==1`. Chờ 400 ms → `timeouts==0`. |
| `stop_by_message_in_same_round_suppresses_timer` | onStart: `start(10)`, đặt atomic `inStart=true`, busy-wait tới khi atomic `sent` thành true (tối đa 1 s) rồi thêm 30 ms. Test: chờ `inStart`, gọi `sendMessage`, đặt `sent=true`. `msgRet=CMD_STOP`. Kiểm tra: `order == {'S','M'}`; chờ 300 ms → `timeouts==0`. |
| `events_before_timers_in_same_round` | Như test trên nhưng `msgRet=CMD_CONTINUE`, và timeoutHook trả CMD_STOP. Kiểm tra: `order == {'S','M','T'}`. |
| `zero_ms_timer_chain_does_not_starve_events` | onStart: `start(0)`. timeoutHook: đếm `n`; nếu `n < 100000` thì `start(0)` và trả CONTINUE. msgHook trả CMD_STOP. Test chờ tới khi `timeouts >= 10` rồi gửi message. Kiểm tra: `messages==1` trong 2 s; `destroyed==1`; `timeouts < 100000`. |
| `timer_started_in_onTimeout_fires_next_round` | timeoutHook lần 1: `start(30)`, CONTINUE; lần 2: STOP → `timeouts==2`, `destroyed==1`. |
| `huge_timer_never_fires_and_shutdown_is_fast` | onStart: `start(UINT64_MAX)` và `start(3600000)`. Chờ 200 ms → `timeouts==0`. Gọi `Shutdown()` trực tiếp: xong trong < 1000 ms; `destroyed==1`. |
| `exception_in_onTimeout_stops_command_and_its_timers` | onStart: `a=start(10)`, `b=start(200)`. timeoutHook với `a` ném `std::runtime_error`. Kiểm tra: `destroyed==1` trong 2 s; chờ 400 ms → `timerIds == {a}`. |
| `timer_ids_are_per_worker_and_increasing` | `Init(1)`; một command đặt 3 timer → id tăng ngặt, id đầu ≥ 1. |

### 9.4 Test sẵn có phải vẫn qua

Tất cả test hiện có trong `tests/`, đặc biệt `stress_test` (10 000 command có timer 10–49 ms và message). `timer_adapter_test.cpp` bị xoá.

---

## 10. Giao hàng

### 10.1 Commit (mỗi commit build và test qua)

1. `Lock: ICondition::waitUntil (steady_clock deadline)`: §5.1 và test §9.1.
2. `Worker: TimerHeap (steady_clock, lazy cancel, per-command ownership)`: §5.2 và test §9.2.
3. `Worker: timers in the worker loop (TimerHeap, waitUntil); drop CommandTimeout`: §5.3–5.5 và test §9.3. Xoá `timer_adapter_test.cpp`.
4. `Remove TimerManagement/ITimer; apps and docs for design step 2`: §5.6–5.7.

Mỗi commit message kết thúc bằng một dòng trailer mô tả người thực hiện, theo quy ước của bên thực hiện.

### 10.2 Lệnh kiểm tra trước khi bàn giao

```bash
make -C tests test && make -C tests asan && make -C tests tsan && make -C tests apps-check
# tất cả các grep sau phải KHÔNG ra dòng nào:
grep -rn "TimerManagement\|ITimer\|TimerFactory\|timer_define\|CommandTimeout\|timer/" platform server m2m tests \
     --include=*.cpp --include=*.h --include=Makefile | grep -v "^platform/mqtt\|^platform/rest"
grep -rn "transport/" platform/command platform/worker
grep -rn "command/\|worker/" platform/transport
grep -rn "std::thread\|std::mutex\|std::condition_variable\|pthread_\|usleep" platform/worker platform/command
```

Kỳ vọng:
- test, asan và tsan: `N passed, 0 failed`, sanitizer không báo gì.
- apps-check: exit 0. Được phép còn các cảnh báo `-Wwrite-strings` có từ trước.

### 10.3 Line ending

- Kiểm tra bằng `git ls-files --eol <file>`.
- File `i/crlf` (ở đây là `platform/lock/ILock.h` và `platform/Makefile`) phải giữ CRLF: stage bằng `git -c core.autocrlf=false add <file>`.
- `git diff --stat` không được cho thấy cả file bị viết lại.

### 10.4 Bàn giao để review

- Push nhánh `feature/worker-event-step2` và mở PR vào `main`, hoặc gửi khoảng commit `main..feature/worker-event-step2`.
- Mô tả PR gồm:
  - output của các lệnh ở §10.2;
  - mọi chỗ làm khác tài liệu này, kèm lý do;
  - mọi chỗ mâu thuẫn với HLD đã phát hiện.

---

## 11. Tiêu chí nghiệm thu và checklist review

Reviewer kiểm tra theo thứ tự sau. Bất kỳ mục **[B]** nào không đạt đều chặn merge.

| # | Mục | Cách kiểm tra |
|---|---|---|
| R1 [B] | Mọi test ở §9 có đủ và qua trong test/asan/tsan; test cũ vẫn qua | Chạy lại §10.2. Chạy tsan 5 lần liên tiếp để bắt test chập chờn. |
| R2 [B] | Bất biến I1–I3 của `TimerHeap` | Đọc code. Kiểm tra mọi đường thoát của `cancel`, `cancelAll`, `take` và `compactIfNeeded`. |
| R3 [B] | C6: event trước timer; C10: danh sách timer chụp một lần mỗi vòng | Đọc `run()` và `dispatchTimers()`. |
| R4 [B] | C7: `take()` được kiểm tra trước khi gọi `onTimeout`; `find` lại command cho mỗi timer | Đọc `dispatchTimers()`. |
| R5 [B] | C9: mọi nhánh dừng command đi qua `stopCommand` (`cancelAll` trước khi `erase`) | `grep -n "mCmds.erase" worker.cpp`: chỉ được nằm trong `stopCommand` và `destroyAllCommands`. |
| R6 [B] | `waitUntil` được dùng trong vòng lặp có điều kiện; `stop()` đánh thức được worker đang chờ deadline xa | Đọc code; test `huge_timer_never_fires_and_shutdown_is_fast`. |
| R7 [B] | Không có callback nào chạy khi đang giữ `mLock`; không có lock lồng nhau | Đọc code. |
| R8 [B] | C2, C12: portability và layering | Các grep ở §10.2. |
| R9 [B] | `platform/timer/` đã bị xoá, không còn ai tham chiếu (ngoài vùng MQTT) | Các grep ở §10.2; apps-check. |
| R10 | C11: kẹp `ms`; tính deadline không tràn số | Đọc `add`; test `huge_ms_is_clamped_not_overflowed`. |
| R11 | `startTimer`/`cancelTimer` ngoài thread worker: log ERROR, không làm hỏng trạng thái | Đọc code. |
| R12 | Không sửa file ngoài §5; line ending đúng §10.3 | `git diff --stat main...`; `git ls-files --eol`. |
| R13 | Comment và tài liệu (§5.4, §5.7) khớp hành vi thật | Đọc diff tài liệu. |
| R14 | Test không thể treo; `WorkerSession` khai báo sau các biến bị capture | Đọc test. |
