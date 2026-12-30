# LLD — Bước 5: Giới hạn hàng đợi, giám sát, dừng hệ thống

| | |
|---|---|
| Phiên bản | 1.0 (2026-12-11) |
| HLD | `docs/DESIGN-worker-event.md` §4.10 (ngưỡng, drop, cảnh báo, thống kê), §5.5 (dừng hệ thống), §4.5 (`onShutdown`), §11 quyết định 2 và 5 |
| Code nền | nhánh `feature/worker-event-step4` (bước 4: `BlockingPool`, `runBlocking`, `WorkerConfig`, `loadWorkerConfig`, `createIn`) |
| Nhánh thực hiện | `feature/worker-event-step5`, tạo từ `feature/worker-event-step4` |
| Mẫu | `docs/LLD-blocking-pool-step4.md`, `docs/LLD-tid-reply-step3.md` |

Với những gì thuộc bước 5, tài liệu này thắng HLD. Chỗ khác HLD ở §2.3.

---

## 1. Bối cảnh cần biết

- `Worker::post(Event)` (thread bất kỳ) đẩy vào `mQueue` dưới `mLock`, trả false nếu worker không chạy. `create()` trả ref không hợp lệ khi `post` false. `deliverReply`, `deliverJobResult`, `sendMessage`, `post` đều đi qua `Worker::post`.
- Vòng lặp worker: lấy **cả** hàng đợi ra một batch (`swap`), dispatch từng event, rồi `dispatchTimers()`.
- Mọi callback đi qua `Worker::guarded(id, fn)`.
- Mọi việc đang chờ (request, job) đều có timer trong worker, nên **drop bất kỳ event nào cũng không làm command treo** (HLD §4.10): reply bị drop → reply-timeout; kết quả job bị drop → job-timeout; Start bị drop → `create` trả ref không hợp lệ, hoặc phía gửi request tự timeout.
- `WorkerManagement::Shutdown()`: `atomic_exchange(sInstance, null)` → `pool.stop()` → `Worker::stop()` từng worker. `Worker::run()` khi thoát vòng lặp: `dropEvents(batch)` rồi `destroyAllCommands()`.
- `MessageRouter` (`platform/messaging`) nhận gói từ thread UDP. Thread UDP chưa dừng được (transport sẽ viết lại ở bước 7).

---

## 2. Phạm vi

### 2.1 Trong phạm vi
1. **Ngưỡng hàng đợi** mỗi worker (`queueLimit`, mặc định 10 000). Vượt → drop, đếm theo loại, cảnh báo có giới hạn tần suất, log INFO khi hết quá tải.
2. **Thống kê** mỗi worker, đọc được từ thread bất kỳ: `WorkerManagement::getStats()`, `logStats()`.
3. **Đo** thời gian callback (cảnh báo callback chậm) và độ trễ timer.
4. **Thread giám sát** trong `WorkerManagement`: phát hiện worker bị kẹt (một callback chạy quá `stuckWorkerMs`), ghi thống kê định kỳ.
5. **`onShutdown(ctx)`** và thứ tự dừng hệ thống; `MessageRouter::Stop()`.
6. Cấu hình thêm vào `WorkerConfig` và `loadWorkerConfig`.
7. Cập nhật `DESIGN-worker-event.md` §4.10, §5.5, §10 bước 5.

### 2.2 Ngoài phạm vi
- Dừng thật thread nhận UDP (bước 7).
- Ưu tiên giữa các loại event (đã chốt: một ngưỡng chung, cách A).

### 2.3 Chỗ khác HLD

| HLD | LLD | Lý do |
|---|---|---|
| Thống kê drop `Start` "từ mạng theo MsgID" và "từ `create()`" | Đếm `Start` chung, **cộng** một bảng `MsgID → số lần drop` cho Start có `initial` là `IIPBaseMessage` | Worker không biết Start đến từ đâu; MsgID của `initial` là dấu hiệu đủ dùng |
| Cảnh báo mỗi 5 s | Khoảng thời gian cấu hình được (`dropWarnIntervalMs`, mặc định 5000) | Test không phải chờ 5 s |
| "Dừng thread nhận" | `MessageRouter::Stop()`: từ đó `onReceive` bỏ mọi gói (đếm `droppedStopped`). Thread UDP vẫn chạy tới khi process thoát | Transport hiện không có đường dừng; bước 7 thay |
| Không nói cách phát hiện worker kẹt | Thread giám sát, chu kỳ `monitorIntervalMs` | Worker kẹt không tự báo được |

---

## 3. Ràng buộc

| # | Ràng buộc |
|---|---|
| C1 | C++17; thread/lock/condition trong `platform/` chỉ qua `IThread`/`ILock`/`ICondition`. Bộ đếm dùng `std::atomic`. |
| C2 | **Không log khi đang giữ `mLock`** của worker (và không gọi gì ra ngoài). Quyết định có log hay không được tính dưới lock, việc ghi log làm sau khi nhả. |
| C3 | Drop **mọi loại event như nhau** khi `mQueue.size() >= queueLimit` (sau khi đã kiểm tra worker còn chạy). `queueLimit == 0` nghĩa là không giới hạn. |
| C4 | Event bị drop được giải phóng ngay (bản tin, kết quả job). `Start` bị drop: `create()`/`createIn()` trả ref không hợp lệ và `subLoad()` như hiện nay. |
| C5 | Đúng một kết quả cho mỗi request/job **vẫn giữ** khi reply/kết quả bị drop: kết quả là timeout. |
| C6 | `onShutdown` chạy trên thread worker, mỗi command sống **đúng một lần**, bọc `guarded` (giá trị trả về bị bỏ qua; exception chỉ log). Trong `onShutdown`: `sendRequest` gửi đi nhưng **không** đặt reply-timeout và không giữ TID (trả tid ≠ 0 nếu gửi được, TID bị xoá khỏi `TidTable` ngay); `startTimer` trả 0; `runBlocking` trả 0; `sendReply` hoạt động bình thường; `create` trả ref không hợp lệ (instance đã null). |
| C7 | Sau `onShutdown` của mọi command, `destroyAllCommands()` như cũ, rồi bỏ event còn lại. **Không** command nào nhận thêm callback sau `onShutdown` của chính nó. |
| C8 | Thread giám sát dừng **đầu tiên** trong `Shutdown()` (trước pool) và `join` xong; nó chỉ đọc atomic, không gọi vào worker hay command. |
| C9 | Layering như bước 3–4. `platform/messaging` được gọi `WorkerManagement`; `worker` không include `messaging`. |
| C10 | Line ending: file có sẵn giữ nguyên (đa số LF), file mới LF. |

---

## 4. Thiết kế chi tiết

### 4.1 `WorkerConfig` (thêm trường)

```cpp
size_t   queueLimit          = 10000;   // per worker; 0 = unlimited
uint64_t dropWarnIntervalMs  = 5000;    // at most one drop WARN per interval (the first drop always logs)
uint64_t slowCallbackMs      = 100;     // a callback longer than this is counted and WARNed (rate-limited)
uint64_t lateTimerMs         = 50;      // a timer fired later than this past its deadline is counted
uint64_t monitorIntervalMs   = 1000;    // monitor thread period; 0 = no monitor thread
uint64_t stuckWorkerMs       = 1000;    // monitor WARNs when one callback has run longer than this
uint64_t statsLogIntervalMs  = 60000;   // monitor logs getStats(); 0 = never
```
Khoá ini trong `[worker]`: `queue_limit`, `drop_warn_interval_ms`, `slow_callback_ms`, `late_timer_ms`, `monitor_interval_ms`, `stuck_worker_ms`, `stats_log_interval_ms`.

`Worker` nhận các giá trị cần dùng lúc dựng (truyền `const WorkerConfig&` hoặc một struct con).

### 4.2 Thống kê

```cpp
namespace CCWorker {
	struct WorkerStats {
		uint16_t index = 0;
		size_t   liveCommands = 0;            // load()
		size_t   queueLength = 0;             // now
		size_t   queueHighWater = 0;          // max ever seen right after a push
		uint64_t droppedStart = 0, droppedMessage = 0, droppedReply = 0, droppedJobResult = 0;
		std::map<uint16_t, uint64_t> droppedStartByMsgId;   // Start whose initial is an IIPBaseMessage
		int64_t  lastDropUnixMs = 0;          // system_clock, 0 = never
		uint64_t dropWarnings = 0;            // WARN lines written for drops
		uint64_t callbacks = 0;               // callbacks run (guarded)
		uint64_t slowCallbacks = 0;           // > slowCallbackMs
		uint64_t maxCallbackUs = 0;
		uint64_t currentCallbackUs = 0;       // 0 if idle; how long the running callback has been running
		uint64_t timersFired = 0, lateTimers = 0, maxTimerLagUs = 0;
	};
	// WorkerManagement:
	static std::vector<WorkerStats> getStats();   // empty if not initialised
	static void logStats();                         // one INFO line per worker
}
```
- Mỗi `Worker` giữ các bộ đếm là `std::atomic<uint64_t>`. `droppedStartByMsgId` và `queueHighWater`/`queueLength` đọc dưới `mLock` (copy ra).
- `currentCallbackUs`: worker ghi `std::atomic<int64_t> mCallbackStartNs` (steady_clock, 0 = rảnh) trước và sau mỗi callback; `getStats` tính `now - start`.

### 4.3 `Worker::post` với ngưỡng

```text
bool Worker::post(Event ev):
    bool logWarn = false; uint64_t dropsInWindow = 0;
    {
        lock
        if !mRunning: return false
        if mLimit && mQueue.size() >= mLimit:
            count drop by ev.type (atomic); if Start && initial is IIPBaseMessage: ++mDropByMsgId[id]
            mLastDropUnixMs = now_system_ms; ++mDropsSinceWarn; mOverloaded = true
            if mLastWarn == never || now_steady - mLastWarn >= dropWarnInterval:
                logWarn = true; dropsInWindow = mDropsSinceWarn; mDropsSinceWarn = 0; mLastWarn = now; ++mDropWarnings
            // ev is destroyed when this function returns -- AFTER the lock is released (see below)
            dropped = true
        else:
            push; mQueueHighWater = max(...); notifyOne
    }
    if dropped:
        if logWarn: LogPrint(WARN_LOG, "worker %u: queue full (%zu), dropped %llu event(s) in the last window", ...)
        return false     // ev freed here, outside the lock
    return true
```
- Để `ev` được huỷ ngoài lock: `post` nhận `Event ev` theo giá trị; khi drop thì **không** move nó vào hàng đợi, nên nó tự huỷ lúc hàm trả về, sau khối lock. Kiểm tra lại cho đúng thứ tự huỷ.
- **Hết quá tải:** trong `run()`, ngay sau `batch.swap(mQueue)` (dưới lock) nếu `mOverloaded` thì `mOverloaded = false` và đánh dấu `logRecovered`; sau khi nhả lock ghi `INFO "worker %u: queue below 80%% of limit again"`. (Sau `swap` hàng đợi rỗng, nên chắc chắn dưới 80 %.)

### 4.4 Đo callback và timer

- `guarded(id, call)`: lấy `steady_clock::now()` trước, ghi `mCallbackStartNs`; sau khi `call` trả về (kể cả exception) tính thời gian, `mCallbackStartNs = 0`, `++mCallbacks`, cập nhật `maxCallbackUs` (vòng CAS), nếu `> slowCallbackMs` thì `++mSlowCallbacks` và WARN có giới hạn tần suất (dùng chung khoảng `dropWarnIntervalMs`, bộ đếm riêng): `"worker %u: command %llu callback took %llu ms"`.
- `TimerHeap::Fired` thêm `Clock::time_point deadline`. Trong `dispatchTimers`, với mỗi timer `take` thành công: `lag = now - f.deadline` (lấy `now` một lần mỗi vòng), `++mTimersFired`, cập nhật `maxTimerLagUs`, `lag > lateTimerMs` → `++mLateTimers`. Không log từng timer.

### 4.5 Thread giám sát

Trong `WorkerManagement` (chỉ khi `monitorIntervalMs > 0`): một `IThread` + `ILock` + `ICondition`.

```text
loop:
    lock; waitUntil(next tick) unless stopping; if stopping: break; unlock
    for each worker: us = currentCallbackUs; if us > stuckWorkerMs*1000:
        WARN "worker %u: one callback has been running for %llu ms (stuck?)"   -- at most once per stuck episode:
        remember the callback start it warned about; warn again only for a different start
    if statsLogIntervalMs && now - lastStatsLog >= statsLogIntervalMs: logStats(); lastStatsLog = now
```
- `Shutdown()` dừng thread giám sát trước tiên (đặt cờ, `notifyAll`, `join`).
- Thread giám sát chỉ đọc atomic và gọi `LogPrint`.

### 4.6 `onShutdown` và dừng hệ thống

`ICommand`:
```cpp
// Called once on the worker thread during WorkerManagement::Shutdown(), before the command is
// destroyed. It may send messages (sendRequest sends without waiting for a reply) and replies;
// startTimer / runBlocking return 0 here. The return value of nothing: there is no "after".
virtual void onShutdown(CCWorker::Context& ctx) { (void)ctx; }
```

`Worker::run()` sau khi thoát vòng lặp:
```text
mShuttingDown = true                      // worker thread only
for id in snapshot of mCmds keys:         // a command stopping/creating others must not invalidate the loop
    c = mCmds.find(id); if c == end: continue
    guardedShutdown(id, c->second->onShutdown(ctx))   // exceptions logged; return ignored
dropEvents(batch); dropEvents(remaining queue)   // existing behaviour
destroyAllCommands()
```
- `mShuttingDown` được kiểm tra trong `startTimer` (trả 0, log INFO không cần), `runBlocking` (trả 0), `sendRequest` (gửi rồi `TidTable::erase(tid)` ngay, không timer, không `mPendingTx`).
- Nếu trong `onShutdown` một command gọi `create()` → instance đã null → ref không hợp lệ.

`MessageRouter::Stop()` (static, thread bất kỳ, idempotent): đặt `std::atomic<bool> gStopped = true`; `onReceive` kiểm tra đầu tiên, bỏ gói và đếm `droppedStopped`. `Reset()` xoá cờ.

**Thứ tự dừng chuẩn trong app** (ghi vào comment `Shutdown()` và vào `server.cpp`/`m2m/client.cpp` dưới dạng hàm dừng khi nhận `SIGINT`/`SIGTERM`, xem §4.7):
```text
MessageRouter::Stop()            // 1. no new events from the network
WorkerManagement::Shutdown()     // 2. monitor → pool (drop queued, wait running) → workers (onShutdown, destroy)
```

### 4.7 App

`server/server.cpp`, `m2m/client.cpp`: vòng `while(1) sleep(1)` đổi thành vòng chờ cờ `std::atomic<bool> gStop` do handler `SIGINT`/`SIGTERM` đặt (`signal()`); khi thoát vòng: `MessageRouter::Stop(); WorkerManagement::Shutdown(); return 0;` (từ bước 7: `Stop(); Shutdown(); Close();`). Đọc cấu hình: nếu có đối số dòng lệnh thứ nhất thì `loadWorkerConfig(argv[1], cfg)`; `cfg.numberWorker` mặc định 6 như hiện nay.

---

## 5. Đặc tả test

`tests/test_helpers.h`: thêm `shutdownHook` và bộ đếm `shutdowns`, `'D'` trong `order` cho `onShutdown` (kiểm tra ký tự chưa dùng). `WorkerSession` nhận `WorkerConfig`.

Để làm đầy hàng đợi một cách xác định: command A trên worker 0 chặn trong `onMessage` chờ một latch (atomic + vòng chờ có giới hạn) → trong lúc đó post N event tới worker 0.

### 5.1 `tests/worker_limits_test.cpp` (mới)

| Test | Kiểm tra |
|---|---|
| `queue_limit_drops_and_counts_by_type` | 1 worker, `queueLimit = 5`, `dropWarnIntervalMs = 60000`; chặn worker; post 5 Message (true) + 3 Message (false) + 1 `create` (ref không hợp lệ); `getStats()[0]`: `droppedMessage == 3`, `droppedStart == 1`, `queueHighWater == 5`, `dropWarnings == 1`, `lastDropUnixMs > 0`; bản tin bị drop đã được giải phóng (`TestMsg::destroyed`) |
| `drop_warning_is_rate_limited` | `dropWarnIntervalMs = 100`: 50 drop liền → `dropWarnings == 1`; ngủ 150 ms, thêm 1 drop → `dropWarnings == 2` |
| `start_drop_counted_by_msg_id` | `create<ProbeCmd>(make_unique<TestIpMsg>(0x1005), ...)` khi đầy → `droppedStartByMsgId[0x1005] == 1`; `load()` không tăng |
| `dropped_reply_becomes_reply_timeout` | command gửi request (FakeSender), rồi worker bị chặn bằng một command khác, hàng đợi đầy; reply bị drop (`deliverReply == false`) → sau khi mở chặn, `onReplyTimeout` tới **đúng một lần**, `onMessage` không |
| `dropped_job_result_becomes_job_timeout` | tương tự với `runBlocking`: kết quả về khi hàng đợi đầy → `onJobTimeout` đúng một lần |
| `queue_limit_zero_is_unlimited` | `queueLimit = 0`: 20 000 event khi worker bị chặn → mọi `post` true |
| `recovers_after_overload` | sau drop, mở chặn, chờ hàng đợi rỗng → post tiếp thành công; (log INFO không kiểm tra được, kiểm tra `post` true) |

### 5.2 `tests/worker_monitor_test.cpp` (mới)

| Test | Kiểm tra |
|---|---|
| `callbacks_counted_and_slow_callback_detected` | `slowCallbackMs = 20`; một callback ngủ 40 ms, 5 callback nhanh → `callbacks >= 6`, `slowCallbacks == 1`, `maxCallbackUs >= 40000` |
| `timer_lag_measured` | `lateTimerMs = 10`; command đặt timer 5 ms rồi trong cùng callback ngủ 40 ms → `timersFired >= 1`, `lateTimers >= 1`, `maxTimerLagUs >= 30000` |
| `current_callback_visible_while_running` | callback chặn tới latch; từ thread test `getStats()[i].currentCallbackUs > 0` sau 30 ms; mở latch → về 0 |
| `monitor_thread_runs_and_stops_cleanly` | `monitorIntervalMs = 10`, `stuckWorkerMs = 20`, callback chặn 60 ms → không treo, không crash; `Shutdown()` trả về; (không kiểm tra nội dung log) |
| `get_stats_empty_when_not_initialised` | trước `Init` / sau `Shutdown` → vector rỗng |
| `config_loads_new_keys` | file ini có đủ 7 khoá mới → giá trị đúng |

### 5.3 `tests/worker_shutdown_test.cpp` (mới)

| Test | Kiểm tra |
|---|---|
| `on_shutdown_called_once_per_live_command_then_destroyed` | 3 command sống (2 worker) → `shutdowns == 3`, mỗi command `order` kết thúc bằng `'D'` rồi destructor; chạy trên đúng thread worker |
| `stopped_command_gets_no_on_shutdown` | command đã `CMD_STOP` trước `Shutdown` → không `onShutdown` |
| `on_shutdown_can_send_request_without_waiting` | FakeSender; `onShutdown` gọi `sendRequest(..., 60000)` → trả tid ≠ 0, sender nhận bản tin, `TidTable::size()` không đổi sau `Shutdown`, `Shutdown` trả về ngay (< 1 s) |
| `on_shutdown_timer_and_job_return_zero` | trong `onShutdown`: `startTimer(10) == 0`, `runBlocking(...) == 0` |
| `on_shutdown_can_send_reply` | `sendReply` trả true, sender nhận |
| `exception_in_on_shutdown_does_not_stop_others` | command 1 ném trong `onShutdown`; command 2 vẫn được gọi; mọi command bị huỷ |
| `create_in_on_shutdown_is_rejected` | `create()` trong `onShutdown` → ref không hợp lệ |
| `router_stop_drops_incoming` | `MessageRouter::Stop()` → `onReceive` một request hợp lệ → `droppedStopped == 1`, handler không chạy; `Reset()` xoá cờ |
| `pending_request_at_shutdown_no_reply_timeout` | request đang chờ (1 h) khi `Shutdown` → không `onReplyTimeout`, `TidTable` sạch (giữ hành vi bước 3) |

### 5.4 Test có sẵn

Mọi test bước 1–4 phải vẫn qua. Các test có thể đẩy rất nhiều event (stress, `zero_ms_timer_chain...`) chạy với cấu hình mặc định (limit 10 000); nếu một test cũ vượt ngưỡng hợp lệ thì cho nó `queueLimit = 0` và ghi lại trong báo cáo.

---

## 6. Bàn giao và kiểm tra

Như bước 4 (§7 của LLD bước 4): `test`, `asan`, `tsan` (5/5), `apps-check`; các grep layering và `std::thread`/`std::mutex`.

Commit trên nhánh `feature/worker-event-step5`:
1. `Worker: queue limit, drop stats and rate-limited warnings`
2. `Worker: callback/timer metrics, monitor thread, getStats`
3. `Shutdown: onShutdown, MessageRouter::Stop, app signal handling; docs step 5`

## 7. Checklist review

| # | Mục |
|---|---|
| R1 [B] | Đủ test §5; test/asan/tsan 5/5 |
| R2 [B] | C2: không log/huỷ event khi giữ `mLock` |
| R3 [B] | C5: drop reply/kết quả → đúng một timeout |
| R4 [B] | C6, C7: `onShutdown` một lần, các API trả đúng giá trị khi đang dừng, không callback sau `onShutdown` |
| R5 [B] | C8: monitor dừng trước, chỉ đọc atomic |
| R6 | Thống kê đọc được từ thread khác không race (TSan sạch) |
| R7 | App dừng sạch bằng SIGINT; line ending |
