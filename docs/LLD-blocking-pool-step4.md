# LLD — Bước 4: Blocking pool, cấu hình worker, nhóm worker

| | |
|---|---|
| Phiên bản | 1.0 (2026-12-11) |
| HLD | `docs/DESIGN-worker-event.md` §4.5 (`runBlocking`, `onJobResult`, `onJobTimeout`), §4.8 blocking pool, §4.9 nhóm worker, §5.4, §5.5 (thứ tự dừng), §11 quyết định 1 và 3 |
| Code nền | nhánh `feature/worker-event-step3`, commit `fb99e9f` |
| Nhánh thực hiện | `feature/worker-event-step4`, tạo từ `feature/worker-event-step3` |
| Mẫu LLD | `docs/LLD-tid-reply-step3.md` (cùng quy ước, cùng bộ test) |

Với những gì thuộc bước 4, tài liệu này thắng HLD. Chỗ khác HLD liệt kê ở §2.3.

---

## 1. Bối cảnh cần biết

- Worker (`platform/worker/worker.{h,cpp}`) chạy một vòng lặp: lấy batch event, `dispatch` từng event, rồi `dispatchTimers()`. Command chỉ được chạm tới trên thread worker sở hữu nó.
- Bước 3 đã có mẫu "việc đang chờ + timer quyết định kết quả": `mPendingTx`, `mTxByCmd`, `TimerKind::ReplyTimeout` với `arg = tid`, `eraseTx`, `dispatchReply`, nhánh `ReplyTimeout` trong `dispatchTimers`, dọn trong `stopCommand`/`destroyAllCommands`. **Bước 4 làm y hệt cho job**, chỉ khác nguồn kết quả là thread của pool thay vì thread nhận UDP.
- `guarded(id, fn)` bọc mọi callback: exception thì log rồi coi như `CMD_STOP`.
- `tCurrentWorker` (thread_local) cho biết đang ở thread worker nào. `Shutdown()` bị từ chối trên thread worker.
- Thread, mutex, condition chỉ qua `IThread` (`ThreadFactory::createThread(STD_THREAD, fn, usrData, nullptr, 0)`), `ILock`/`ICondition` (`LockFactory::createLock(STD_MUTEX_LOCK)`, `LockFactory::createCondition()`), `LockGuard`. Xem `Worker` để biết cách dùng.
- `platform/ini/inicpp.h` là thư viện đọc file ini chỉ gồm header (namespace `ini`, `ini::IniFile`, `load(path)`, `file["section"]["key"].as<T>()`).

---

## 2. Phạm vi

### 2.1 Trong phạm vi
1. `JobResult`, `JobError`, `BlockingFn`.
2. `BlockingPool`: số thread cố định, hàng đợi có giới hạn, không huỷ việc đang chạy.
3. `Context::runBlocking(fn, timeoutMs)`, `ICommand::onJobResult`, `ICommand::onJobTimeout`. Đúng một kết quả cho mỗi job.
4. `WorkerConfig` + `WorkerManagement::Init(const WorkerConfig&)` + `loadWorkerConfig(path, cfg)` đọc file ini.
5. Nhóm worker: `WorkerManagement::createIn<T>(group, initial, args...)`.
6. Thứ tự dừng: pool dừng trước worker.
7. Cập nhật `DESIGN-worker-event.md` §4.8, §4.9, §10 bước 4.

### 2.2 Ngoài phạm vi
- Giới hạn hàng đợi worker, thống kê, `onShutdown` (bước 5). `WorkerConfig` chỉ có sẵn chỗ cho các trường đó ở bước 5.
- Huỷ job đang chạy (đã chốt: không huỷ).
- Chuyển `cmdline` sang pool (app `cmdline` đã bỏ khỏi dự án này).

### 2.3 Chỗ khác HLD

| HLD | LLD | Lý do |
|---|---|---|
| `onJobResult(ctx, jobId, JobResult& r)` | `onJobResult(ctx, jobId, std::unique_ptr<JobResult> r)` | Command nhận quyền sở hữu, giữ lại được kết quả mà không phải copy. `r` có thể null nếu `fn` trả null |
| Không nói khi `fn` ném exception | Pool bắt exception, giao `JobError{what}` (kế thừa `JobResult`) | Command phân biệt được lỗi bằng `dynamic_cast`; pool thread không chết |
| `createIn(WorkerGroup group, ...)` | `createIn<T>(const std::string& group, ...)` | Nhóm khai báo bằng tên trong cấu hình |
| Pool "dừng: chờ hoặc huỷ việc đang chạy" | Dừng: không nhận job mới, **bỏ** job còn trong hàng đợi, **chờ** job đang chạy xong rồi `join` | Không huỷ được việc đang chạy (đã chốt); job chưa chạy thì không còn ai cần kết quả |

---

## 3. Ràng buộc

| # | Ràng buộc |
|---|---|
| C1 | C++17, `-pthread`, không thêm thư viện ngoài. Code mới trong `platform/` chỉ dùng thread/lock/condition qua `IThread`/`ILock`/`ICondition`. |
| C2 | **Đúng một kết quả** cho mỗi `runBlocking` thành công (jobId ≠ 0): `onJobResult` hoặc `onJobTimeout`, không bao giờ cả hai, không hai lần. Command đã dừng thì không nhận gì. Worker xoá `mPendingJobs` **trước** khi gọi callback. |
| C3 | Event `JobResult` chỉ vào worker qua `WorkerManagement::deliverJobResult`; `post()` từ chối `EventType::JobResult`. |
| C4 | `Context::cancelTimer` không huỷ được timer `JobTimeout` (heap `cancel` chỉ huỷ `User`, đã có từ bước 3). |
| C5 | Không giữ lock khi chạy `fn`, khi gọi `deliverJobResult`, hay khi huỷ đối tượng job. |
| C6 | `Shutdown()` từ chối khi gọi trên thread worker **hoặc** thread của pool (log ERROR, bỏ qua): dừng pool từ chính thread pool sẽ tự `join` chính nó. |
| C7 | Thứ tự `Shutdown()`: lấy instance ra (`atomic_exchange`) → `pool.stop()` (join xong mọi thread pool) → dừng các worker. Nhờ vậy không thread pool nào còn giữ bản sao cuối của instance. |
| C8 | `runBlocking`, như `startTimer`, chỉ hợp lệ trên thread worker; nơi khác log ERROR, trả 0. |
| C9 | File có sẵn giữ kiểu xuống dòng (đa số LF; `platform/Makefile` CRLF). File mới LF. Comment tiếng Anh, tab, header guard `NAME_H_CCPLATFORM`. |
| C10 | Layering: `platform/worker` không include `transport`/`messaging`. `WorkerConfig.cpp` được include `../ini/inicpp.h`. |

---

## 4. Thiết kế chi tiết

### 4.1 `platform/worker/JobResult.h` (mới)

```cpp
namespace CCWorker {
	// Base of what a blocking job returns. Derive and add fields; delivered to onJobResult.
	class JobResult { public: virtual ~JobResult() = default; };
	// Delivered instead when the job threw. what = e.what(), or "unknown exception".
	class JobError : public JobResult {
		public:
			explicit JobError(std::string w) : what(std::move(w)) {}
			std::string what;
	};
	// Runs on a pool thread. Capture values only: never `this`, a command reference or Context.
	// Every blocking call inside must have its own timeout.
	using BlockingFn = std::function<std::unique_ptr<JobResult>()>;
}
```

### 4.2 `ICommand` (thêm, có mặc định)

```cpp
// jobId: from ctx.runBlocking(). Exactly one of onJobResult / onJobTimeout runs.
// result: what fn returned (may be null), or a JobError if fn threw. The command owns it.
virtual int onJobResult (CCWorker::Context& ctx, uint64_t jobId, std::unique_ptr<CCWorker::JobResult> result) { return CMD_STOP; }
virtual int onJobTimeout(CCWorker::Context& ctx, uint64_t jobId) { return CMD_STOP; }
```
(Đánh dấu tham số không dùng bằng `(void)` như `onReplyTimeout`.)

### 4.3 `Event` (thêm)

```cpp
enum class EventType { Start, Message, Reply, JobResult };
struct Event { ...; uint64_t jobId = 0; std::unique_ptr<JobResult> result; };   // JobResult only
```

### 4.4 `TimerHeap`

Thêm `TimerKind::JobTimeout` (arg = jobId). Không đổi gì khác: `cancel` đã chỉ huỷ `User`.

### 4.5 `BlockingPool` (mới: `platform/worker/BlockingPool.{h,cpp}`)

```cpp
namespace CCWorker {
	class BlockingPool {
		public:
			BlockingPool(size_t threads, size_t queueLimit);   // threads == 0 → disabled: submit() false
			~BlockingPool();                                   // stop()
			void   start();
			// Queues job. false (job destroyed by the caller's frame) if not running or the queue
			// holds queueLimit jobs.
			bool   submit(std::function<void()> job);
			// Idempotent. Stops accepting, drops queued jobs, waits for running jobs, joins.
			// Must not run on a pool thread (it would join itself): logs ERROR and returns.
			void   stop();
			static bool onPoolThread();                         // thread_local flag, for Shutdown()
			size_t threadCount() const;
			size_t queued() const;                              // under the lock
	};
}
```

- Thread: `ThreadFactory::createThread(STD_THREAD, poolThreadMain, this, nullptr, 0)`. Mỗi thread đặt `thread_local bool tOnPoolThread = true` khi vào hàm chạy.
- Vòng lặp mỗi thread:
  ```text
  lock; while queue empty && running: cond.wait
        if !running: unlock; return          // queued jobs are dropped by stop()
        job = pop_front; unlock
  job()                                      // no lock held; job is noexcept by construction (§4.6)
  job = nullptr                              // destroy captured state outside the lock
  ```
- `stop()`: dưới lock `running = false`, `swap` hàng đợi ra một biến cục bộ, `notifyAll`; nhả lock; huỷ các job bị bỏ (ngoài lock); `join` mọi thread.
- `submit` dưới lock: không chạy hoặc `queue.size() >= queueLimit` → false.

### 4.6 Worker: `runBlocking`, kết quả, timeout, dọn dẹp

Trạng thái mới (chỉ thread worker):
```cpp
struct PendingJob { CCCommand::CmdId cmd; uint64_t timerId; };
uint64_t                                                           mNextJobId = 1;   // per worker, never 0
std::unordered_map<uint64_t, PendingJob>                           mPendingJobs;     // jobId -> job
std::unordered_map<CCCommand::CmdId, std::unordered_set<uint64_t>> mJobsByCmd;
```
**Bất biến J1:** `mPendingJobs` và `mJobsByCmd` khớp nhau, không có set rỗng; mỗi `jobId` trong `mPendingJobs` có đúng một timer `JobTimeout` active với `arg == jobId`.

```text
Worker::runBlocking(cmd, fn, timeoutMs):
    if tCurrentWorker != this: log ERROR; return 0
    if !fn: log ERROR; return 0
    pool = WorkerManagement's pool (Worker keeps a BlockingPool* set by WorkerManagement; null = none)
    if !pool: log ERROR; return 0
    jobId = mNextJobId++
    ref = {mIndex, cmd}
    job = [fn = std::move(fn), ref, jobId]() mutable {
        std::unique_ptr<JobResult> r;
        try { r = fn(); }
        catch (const std::exception& e) { r = make_unique<JobError>(e.what()); }
        catch (...)                     { r = make_unique<JobError>("unknown exception"); }
        WorkerManagement::deliverJobResult(ref, jobId, std::move(r));   // false: dropped, r freed
    }
    if !pool->submit(std::move(job)): log WARN "blocking pool full"; return 0
    timerId = mTimers.add(cmd, now, timeoutMs, TimerKind::JobTimeout, jobId)
    mPendingJobs[jobId] = {cmd, timerId}; mJobsByCmd[cmd].insert(jobId)
    return jobId
```
- `submit` trước, timer sau: kết quả chỉ được xử lý sau khi callback hiện tại trả về, nên luôn thấy `mPendingJobs` đã ghi.
- Bọc `deliverJobResult` sao cho nó không ném ra ngoài job: `deliverJobResult` bắt `bad_alloc` của hàng đợi và trả false.

```text
Worker::dispatchJobResult(ev):            // dispatch(): if ev.type == JobResult → this
    it = mPendingJobs.find(ev.jobId)
    if it == end || it->cmd != ev.cmd: return            // late (after timeout) or command gone: ev.result freed
    timerId = it->timerId; eraseJob(ev.jobId); mTimers.take(timerId)
    c = mCmds.find(ev.cmd); if c == end: return
    ret = guarded(ev.cmd, onJobResult(ctx, ev.jobId, std::move(ev.result))); STOP → stopCommand

dispatchTimers(), nhánh f.kind == JobTimeout (sau take thành công):
    it = mPendingJobs.find(f.arg); if it == end || it->cmd != f.cmd: log ERROR "orphan job-timeout"; continue
    eraseJob(f.arg); c = mCmds.find(f.cmd); if c == end: continue
    ret = guarded(f.cmd, onJobTimeout(ctx, f.arg)); STOP → stopCommand

Worker::eraseJob(jobId): xoá khỏi mPendingJobs và mJobsByCmd (xoá set rỗng). Không động tới timer.
stopCommand(id): (như cũ) + xoá mọi jobId của id khỏi mPendingJobs, xoá mJobsByCmd[id].
destroyAllCommands(): (như cũ) + mPendingJobs.clear(); mJobsByCmd.clear().
```
Job của command đã dừng **vẫn chạy xong** trên pool; kết quả về worker và bị bỏ ở `dispatchJobResult`.

### 4.7 `WorkerConfig`, `Init`, nhóm worker

**File:** `platform/worker/WorkerConfig.h`, `WorkerConfig.cpp` (mới).

```cpp
namespace CCWorker {
	struct WorkerConfig {
		uint16_t numberWorker       = 1;       // 0 is treated as 1
		size_t   blockingThreads    = 4;       // 0 → no pool: runBlocking returns 0
		size_t   blockingQueueLimit = 10000;
		// name -> worker indices. Indices >= numberWorker are ignored with a WARN.
		std::map<std::string, std::vector<uint16_t>> groups;
	};
	// Reads an ini file. Missing file / section / key: the value in cfg is kept.
	// Returns false (cfg unchanged) if the file cannot be read or a value cannot be parsed.
	bool loadWorkerConfig(const std::string& path, WorkerConfig& cfg);
}
```

Định dạng file:
```ini
[worker]
count = 6
blocking_threads = 4
blocking_queue_limit = 10000

[worker.groups]
; name = comma-separated worker indices
realtime = 0
io = 1,2
```
- `loadWorkerConfig` đọc vào một bản sao, chỉ gán vào `cfg` khi toàn bộ thành công; bắt mọi exception của `inicpp`.

`WorkerManagement`:
```cpp
static void Init(uint16_t numberWorker);         // = Init(WorkerConfig{numberWorker, 4, 10000, {}})
static void Init(const WorkerConfig& cfg);
// Like create(), but picks the least-loaded worker of the named group.
// Unknown or empty group: logs ERROR, returns an invalid ref, initial is freed.
template <class T, class... Args>
static CCCommand::CommandRef createIn(const std::string& group, std::unique_ptr<CCMessage::IMessage> initial, Args&&... args);
static bool deliverJobResult(CCCommand::CommandRef ref, uint64_t jobId, std::unique_ptr<JobResult> result);
```
- Instance giữ `std::unique_ptr<BlockingPool> mPool` và `std::map<std::string, std::vector<Worker*>> mGroups`. Mỗi `Worker` nhận `BlockingPool*` (có thể null) lúc dựng.
- `startCommand` nhận thêm tham số "tập worker để chọn" (`nullptr` = mọi worker). `leastLoaded` chọn trong tập đó.
- `Shutdown()`: kiểm tra `tCurrentWorker != nullptr || BlockingPool::onPoolThread()` → log ERROR, bỏ qua. Sau đó theo C7.

### 4.8 Ví dụ dùng (ghi vào comment của `Context::runBlocking`)

```cpp
struct FileResult : CCWorker::JobResult { std::string data; };
int onStart(Context& ctx, const IMessage*) override {
    std::string path = mPath;                                   // copy, never capture this
    mJob = ctx.runBlocking([path] {
        auto r = std::make_unique<FileResult>(); r->data = readFile(path); return r;
    }, 5000);
    return mJob ? CMD_CONTINUE : CMD_STOP;
}
int onJobResult(Context&, uint64_t, std::unique_ptr<JobResult> r) override {
    if (auto* e = dynamic_cast<JobError*>(r.get())) LogPrint(ERROR_LOG, "%s", e->what.c_str());
    return CMD_STOP;
}
```

---

## 5. Luồng xử lý

```text
Kết quả về kịp:
  onStart → runBlocking(fn, 5000) → submit ✓ → timer JT(j) → mPendingJobs[j]
  pool thread: fn() → deliverJobResult({k,id}, j, r) → post Event{JobResult}
  worker: dispatchJobResult → eraseJob(j), take(JT) → onJobResult(j, r)

Quá hạn:
  worker tự thức đúng deadline → JT(j) → eraseJob(j) → onJobTimeout(j)
  fn xong muộn → Event{JobResult} → mPendingJobs không có j → bỏ, r được giải phóng

Kết quả và timeout cùng vòng: event trước timer → onJobResult thắng, JT đã bị take.

Command dừng khi job còn chạy: stopCommand xoá j + cancelAll (gỡ JT). Job chạy tiếp, kết quả bị bỏ.

Shutdown: inst = exchange(null) → pool.stop(): bỏ job chưa chạy, chờ job đang chạy
          (deliverJobResult của chúng thấy sInstance null → bỏ) → join → dừng worker.
```

---

## 6. Đặc tả test

`tests/test_helpers.h`: `Probe` thêm `jobHook` (`std::function<int(Context&, uint64_t, std::unique_ptr<JobResult>)>`), `jobTimeoutHook`, bộ đếm `jobResults`, `jobTimeouts`, `jobIds` (vector có mutex), và `'J'`/`'T'` trong `order` cho `onJobResult`/`onJobTimeout` (kiểm tra ký tự chưa dùng; nếu `'T'` đã dùng thì chọn ký tự khác và ghi lại). `ProbeCmd` chuyển tiếp hai callback này. Thêm `IntResult : JobResult { int v; }`.

Mọi lần chờ có giới hạn. Test dùng `WorkerSession` hiện có; thêm overload nhận `WorkerConfig` nếu cần.

### 6.1 `tests/blocking_pool_test.cpp` (mới)

| Test | Kiểm tra |
|---|---|
| `pool_runs_jobs_on_other_threads` | 2 thread, 10 job ghi `std::this_thread::get_id()`; mọi id khác thread test; có ít nhất 1 job chạy |
| `pool_concurrency_is_bounded_by_thread_count` | 3 thread, 10 job, mỗi job tăng/giảm một bộ đếm đang chạy và ngủ 20 ms; giá trị lớn nhất == 3 |
| `pool_queue_limit_rejects` | 1 thread, limit 2; job đầu chặn bằng một latch; submit thêm 2 → true; thứ 3 → false; mở latch, mọi job đã nhận chạy xong |
| `pool_stop_drops_queued_and_waits_running` | 1 thread; job A chặn 50 ms, job B đếm; `stop()` → A đã chạy xong, B chưa bao giờ chạy; capture của B đã bị huỷ (dùng `shared_ptr` đếm) |
| `pool_stop_is_idempotent_and_submit_after_stop_fails` | `stop(); stop();` không treo; `submit` → false |
| `pool_zero_threads_is_disabled` | `BlockingPool(0, 10)`: `submit` → false |

### 6.2 `tests/worker_job_test.cpp` (mới)

| Test | Kịch bản và kiểm tra |
|---|---|
| `job_result_delivered_once_on_worker_thread` | `runBlocking` trả `IntResult{42}`, timeout 1000; `onJobResult` chạy trên thread worker (so `get_id` với `onStart`), `v == 42`, đúng jobId; chờ 1200 ms → `jobTimeouts == 0` |
| `job_runs_off_worker_thread` | `fn` ghi thread id; khác thread worker |
| `slow_job_times_out_then_result_dropped` | `fn` ngủ 200 ms, timeout 30 → `onJobTimeout` 1 lần; hook trả CONTINUE và command giữ một timer 400 ms để còn sống; sau 400 ms `jobResults == 0`; `IntResult` đã bị huỷ (đếm destructor) |
| `result_and_timeout_same_turn_result_wins` | `onStart`: `runBlocking` (fn trả ngay), timeout 10, rồi busy-wait 40 ms trong `onStart` sau khi fn đã chạy xong (chờ cờ atomic do fn đặt) → **chỉ** `onJobResult` (`order == {'S','J'}`). Ghi chú: nếu kết quả tới hàng đợi trước khi vòng hiện tại kết thúc thì nó vào batch kế tiếp, còn timer đã quá hạn nổ cuối vòng hiện tại → test phải đặt kết quả **và** timer cùng vòng: dùng cách của `reply_wins_over_expired_timeout_same_turn` ở bước 3 (một message chặn đầu batch) |
| `job_exception_becomes_JobError` | `fn` ném `std::runtime_error("x")` → `onJobResult` với `JobError`, `what == "x"`; pool vẫn chạy job tiếp theo |
| `null_result_is_delivered_as_null` | `fn` trả `nullptr` → `onJobResult` với `result == nullptr` |
| `stop_command_with_running_job_drops_result` | job chặn tới khi được mở; command dừng bằng message; mở job → không callback; `IntResult` bị huỷ; chờ thêm quá timeout → `jobTimeouts == 0` |
| `cancelTimer_cannot_cancel_job_timeout` | `runBlocking` (fn chặn tới khi được mở), timeout 50; `ctx.cancelTimer(i)` i = 1..20 → `onJobTimeout` vẫn tới; sau đó mở fn |
| `runBlocking_rejects_off_thread_null_fn_and_no_pool` | gọi từ thread test → 0; `fn` rỗng → 0; `WorkerConfig{blockingThreads = 0}` → 0 |
| `runBlocking_pool_full_returns_zero` | `blockingThreads = 1`, `blockingQueueLimit = 1`; job 1 chặn, job 2 nằm hàng đợi, job 3 → 0; không có timer treo (`onJobTimeout` chỉ tới cho job 1, 2 nếu chúng quá hạn) |
| `post_rejects_job_result_event` | `post(ref, Event{type = JobResult})` → false |
| `shutdown_waits_running_job_and_drops_queued` | 1 thread pool; job A ngủ 100 ms; job B đếm; `Shutdown()` trả về sau khi A xong; B không chạy; không callback nào sau `Shutdown()` |
| `shutdown_from_pool_thread_is_rejected` | `fn` gọi `WorkerManagement::Shutdown()` → log ERROR, trả về ngay; hệ thống vẫn chạy; test gọi `Shutdown()` bình thường sau đó |
| `job_ids_are_per_worker_and_nonzero` | 3 `runBlocking` liên tiếp trên một command → 1, 2, 3 (worker mới) |

### 6.3 `tests/worker_config_test.cpp` (mới)

| Test | Kiểm tra |
|---|---|
| `config_defaults` | `WorkerConfig{}`: 1 worker, 4 thread pool, limit 10000, không nhóm |
| `load_config_reads_all_keys` | Ghi file ini tạm (thư mục `tests/build/`), đọc → `numberWorker 6`, `blockingThreads 2`, `blockingQueueLimit 50`, `groups["io"] == {1,2}`, `groups["realtime"] == {0}` |
| `load_config_missing_file_keeps_cfg` | đường dẫn không tồn tại → false, `cfg` không đổi |
| `load_config_bad_value_keeps_cfg` | `count = abc` → false, `cfg` không đổi |
| `createIn_uses_only_group_workers` | 4 worker, nhóm `g = {2,3}`; 6 lần `createIn<ProbeCmd>("g", ...)` → mọi `ref.worker ∈ {2,3}`, phân đều (3/3) |
| `createIn_unknown_group_returns_invalid` | `createIn("nope")` → `!valid()`; `initial` được giải phóng (`TestMsg::destroyed`) |
| `group_with_out_of_range_index_ignored` | nhóm `{1, 99}` với 2 worker → chỉ dùng worker 1 |

### 6.4 Test có sẵn

Mọi test của bước 1–3 (98 test) phải vẫn qua.

---

## 7. Bàn giao và kiểm tra

```bash
make -C tests test && make -C tests asan && make -C tests tsan && make -C tests apps-check
for i in 1 2 3 4; do tests/build/run_tests_tsan | tail -1; done
grep -rn "std::thread\|std::mutex\|std::condition_variable\|pthread_\|usleep" platform/worker platform/command platform/messaging   # không ra dòng nào
grep -rn "#include.*\(transport\|messaging\)/" platform/worker platform/command                              # không ra dòng nào
```

Commit trên nhánh `feature/worker-event-step4`:
1. `Worker: BlockingPool, runBlocking, onJobResult/onJobTimeout`
2. `Worker: WorkerConfig (ini), groups and createIn`
3. `Docs: design step 4`

## 8. Checklist review

| # | Mục |
|---|---|
| R1 [B] | Đủ test §6; test, asan, tsan (5/5) qua |
| R2 [B] | C2: `dispatchJobResult` và nhánh `JobTimeout` xoá `mPendingJobs` trước callback; `stopCommand`/`destroyAllCommands` dọn job |
| R3 [B] | C5: không giữ lock khi chạy job hay huỷ job; `stop()` huỷ job bị bỏ ngoài lock |
| R4 [B] | C6, C7: thứ tự Shutdown; từ chối Shutdown trên thread pool |
| R5 [B] | C3, C4 |
| R6 | `loadWorkerConfig` không đổi `cfg` khi lỗi; nhóm sai chỉ số bị bỏ có WARN |
| R7 | Line ending; không sửa file ngoài phạm vi |
