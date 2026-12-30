# Thiết kế: Worker hướng sự kiện, command định danh bằng ID

> Trạng thái: **Đã hiện thực.** Các bước 1–7 và nấc (b1) (bước 8) ở §10 đã làm và merge vào `main` (cập nhật 2026-12-17, `main` tại `ef8cb56`). Các câu hỏi mở chốt ngày 2026-12-11, xem §11.
> Phạm vi: `platform/worker` (kể cả timer heap trong `platform/worker`; `platform/timer` cũ đã bị xoá ở bước 2), `platform/command`, phần transaction trong `platform/transport`.
> Tài liệu liên quan: [ARCHITECTURE.md](ARCHITECTURE.md). Các số "lỗi N" bên dưới là số thứ tự trong ARCHITECTURE.md §7.
> Cập nhật 2026-12-15 — kiến trúc nấc **(b1)** (QĐ-002, Lang duyệt): tách **sổ giao dịch `TxLedger`** khỏi `Worker`. Sổ là class riêng trong `platform/worker/`, giữ tx chờ và job chờ của một worker; `Worker` sở hữu sổ, hỏi sổ trước mọi callback và vẫn là bên duy nhất gọi `on*`. Không thêm thread, không đổi định dạng trên dây, `ICommand` và `Context` không đổi; §7, §11 không đổi. Nấc (b2), (b3), (c) **không** thuộc thiết kế này. Căn cứ: [DE-XUAT-KT-worker-layer.md](DE-XUAT-KT-worker-layer.md), [LLD-worker-ledger-step1.md](LLD-worker-ledger-step1.md). Các mục đã sửa: §4.2, §4.3, §4.6, §4.8, §4.10, §5.2–§5.5, §6.
> Code: `TxLedger` đã có trên `main` (nhánh `feature/worker-ledger-step1` merge ngày 2026-12-16, Lang duyệt); `Worker` không còn `mPendingTx`/`mPendingJobs`.
> Cập nhật 2026-12-18 (X15): mã giả và tên biến ở §4.2, §4.3, §4.4, §5.4, §6 sửa cho khớp code tại `main` `14bf56c` (`ILock`/`ICondition` thay `std::mutex`/`std::condition_variable`; `TimerHeap::mActive`/`mByCmd` thay `mActiveTimers`; thêm `Event::factory`, `mFired`, `TimerKind::JobTimeout`). Chỉ mô tả cái đang có, không đổi quyết định thiết kế.
> Cập nhật 2026-12-18 (X14, code trên nhánh `feature/worker-ledger-x14-x15`): hành vi khi hết bộ nhớ ở các chỗ cấp phát ngoài `guarded` trên thread worker (§4.4, §5.1, §5.4), luật destructor của command (§4.5) và thứ tự mới ở bước 3 của `stopCommand` (§5.4). Không đổi luật thread, vòng lặp, API hay quyết định ở §11.
> Cập nhật 2026-12-23 (QĐ-038): luật ghi log ở §5.4, §5.5, §6, §7 và quyết định 6 ở §11, theo thiết kế log mới ([ARCHITECTURE.md](ARCHITECTURE.md) §4.8, có hình lớp và hình luồng).
> Cập nhật 2026-12-24 (QĐ-039, Lang quyết 2026-12-23): log ghi qua **một thread riêng của spdlog**, thay cho ghi đồng bộ. Sửa §5.4, §5.5, §6, §7 và quyết định 6 ở §11 cho khớp code trên `main` (commit `8fa9504`).
> Cập nhật 2026-12-25 (QĐ-063): module `platform/performancemgmt` ([ARCHITECTURE.md](ARCHITECTURE.md) §4.10). §5.5: `PerformanceMgmt::Stop()`/`Reset()` trong thứ tự dừng. §6: khóa và thread thu thập. §7: `latest()`, `history()` gọi được trong callback. Các quyết định ở §11 không đổi.
> Cập nhật 2026-12-25 (QĐ-066): hàm load, stop, unload cho mỗi chức năng ở `platform/messaging` ([ARCHITECTURE.md](ARCHITECTURE.md) §3, [DE-XUAT-KT-module-load.md](DE-XUAT-KT-module-load.md)). §5.5: tên hàm trong thứ tự dừng. Thứ tự dừng, luật thread và các quyết định ở §11 không đổi.
> Cập nhật 2026-12-28 (QĐ-071, Lang duyệt `KT-20261226-02`; code `acab153`..`f04d42c`): module `platform/peermgmt` ([ARCHITECTURE.md](ARCHITECTURE.md) §4.11, [DE-XUAT-KT-peermgmt.md](DE-XUAT-KT-peermgmt.md)) và cách command trả lời request. §4.2, §4.3: nguồn gốc của request nằm trong mục của command. §4.5: chữ ký mới, `ctx.reply`, `ctx.requestPeer`, `ctx.sendNotify`. §4.7, §4.9: đường nhận tạo đối tượng peer, `createFromRequest`. §5.2, §5.4, §5.5, §6, §7, §8, §10 bước 6 sửa theo. Các quyết định ở §11 không đổi.
> Cập nhật 2026-12-28 (QĐ-071, Lang duyệt `KT-20261226-01`; code tới `98be8dc`): nâng cấp firmware version 2 ([ARCHITECTURE.md](ARCHITECTURE.md) §4.9, [DE-XUAT-KT-fw-update-v2.md](DE-XUAT-KT-fw-update-v2.md)), thay các đoạn về version 1 đã gỡ. §5.5: `stopFirmware`, `unloadFirmware` trong thứ tự dừng. §6: khóa, quyền dùng kho, thread dọn. §7: hàm nào của `FirmwareMgmt` gọi được trong callback. Các quyết định ở §11 không đổi.
> Cập nhật 2026-12-30 (QĐ-102, Lang duyệt `KT-20261230-01`): luật thread và callback của API công khai `platform/api` ([ARCHITECTURE.md](ARCHITECTURE.md) §4.12, [DE-XUAT-KT-api-cmdline.md](DE-XUAT-KT-api-cmdline.md)). Thêm vào §6, §7 và quyết định 7 ở §11. **Đã duyệt, chưa có trong code.**

## 1. Bối cảnh

### 1.1 Vấn đề gốc

Hiện tại **nhiều thread cùng giữ con trỏ thô `ICommand*`**:

| Thread | Giữ con trỏ ở đâu | Làm gì với nó |
|---|---|---|
| Thread timer (`TimerManagement`) | `ITimer::mAction` | `expired(CMD_COMMAND_EXPIRED)` |
| Thread transaction (`ConnectionManagement`) | `mTransaction` (`ActionInfo`) | `expired(CMD_TRANSACTION_EXPIRED)` |
| Thread nhận (khi làm phần chuyển reply) | tra từ `mTransaction` | `exec(msg)` |

Nhưng việc `delete` command lại do **thread worker** quyết định (`DESTROY_JOB`). Không có gì bảo đảm rằng khi command bị xoá thì các thread kia đã bỏ con trỏ. Hệ quả:

- Timer hoặc transaction gọi vào command đã bị xoá (use-after-free). Đây là lỗi 3 và 5.
- `destroy()` bị gọi hai lần, dẫn tới `delete` hai lần (double free), khi job Expired và Exec cùng nằm trong hàng đợi.
- Job bị đẩy vào **sau** `DESTROY_JOB`: worker đọc vùng nhớ đã giải phóng, hoặc trúng nhầm một command mới được cấp lại đúng địa chỉ đó.
- Không rõ ai sở hữu bản tin trong job Exec, nên bản tin bị rò.

Các bản vá trong lần sửa gần đây (gọi `stopTimer()` trong `destroy()`, cờ `mDestroyed`) mới chặn được từng nguồn một. Mỗi khi có thêm một nguồn sự kiện mới, lỗi lại quay về. Thiết kế này **loại bỏ nguyên nhân gốc** thay vì vá từng chỗ.

### 1.2 Các lỗi khác được giải quyết luôn

- Lỗi 1, 2: timer lệch đơn vị µs/ns, quét theo chu kỳ cố định.
- Lỗi 4: `findAndDeleteTransaction` đảo điều kiện. Thiết kế mới bỏ hẳn hai map transaction.
- Lỗi 6: reply chưa được chuyển về command.
- Lỗi 9: chưa có bộ sinh TID.
- Lỗi 10, 11: đọc hàng đợi worker ngoài lock, các thread polling bằng `usleep`.
- Lỗi 12: `stop()` không `join` thread (với worker).

## 2. Mục tiêu

**Mục tiêu**
1. Vòng đời của mỗi command nằm gọn trong **một thread duy nhất**, là thread của worker sở hữu nó.
2. Không thread nào ngoài worker giữ `ICommand*`. Bên ngoài chỉ giữ ID.
3. Sự kiện đến trễ (reply hay timeout) **luôn vô hại**: tự rơi nếu command không còn.
4. Với mỗi request, command nhận **đúng một** trong hai: reply hoặc reply-timeout.
5. Quyền sở hữu bản tin rõ ràng, không cần nhớ `delete` thủ công.
6. Timer chính xác ở mức ms. Không polling: rảnh là ngủ.
7. Code command không cần lock, không cần cờ trạng thái vòng đời.

**Không phải mục tiêu**
- Ngắt ngang một callback đang chạy (C++ không làm được an toàn).
- Thời gian thực cứng (hard real-time).
- Chuyển command giữa các worker sau khi đã tạo.
- Thay đổi định dạng bản tin hay giao thức trên dây.

## 3. Nguyên tắc

1. **Mỗi command thuộc về một worker.** Worker giữ `std::unique_ptr<ICommand>`. Chỉ thread của worker được gọi vào command.
2. **Bên ngoài gọi command bằng ID.** Mọi thứ gửi tới command (start, reply, timeout, kết quả việc nặng) đều là một `Event` mang `CmdId`. Worker tra ID trong bảng của nó. **Không thấy nghĩa là command đã kết thúc: bỏ sự kiện.**
3. **Command kết thúc bằng giá trị trả về.** Callback trả `CMD_STOP` thì worker xoá command ngay trên thread của nó. Không còn `destroy()`, `DESTROY_JOB` hay cờ `mDestroyed`.
4. **Timer nằm trong worker.** Mỗi worker có một min-heap timer riêng và tự chờ tới deadline gần nhất. Bỏ thread timer toàn cục.
5. **Callback phải ngắn và không chặn.** Worker chỉ chạy logic điều khiển. I/O chặn và tính toán nặng chạy ở pool riêng, kết quả quay về như một sự kiện.

## 4. Thành phần

### 4.1 `CmdId` và `CommandRef`

```cpp
using CmdId = uint64_t;                          // 0 = không hợp lệ

struct CommandRef {
    uint16_t worker;                             // chỉ số worker trong WorkerManagement
    CmdId    id;
};
```

- Framework cấp ID từ **một bộ đếm atomic 64 bit toàn cục**: `gNextCmdId.fetch_add(1, std::memory_order_relaxed)`.
- **Không trùng giữa các command đang sống**, kể cả ở các worker khác nhau.
- **Không bao giờ dùng lại** trong một lần chạy. Dù tạo 10⁹ command mỗi giây cũng phải khoảng 584 năm mới quay vòng. Nhờ vậy sự kiện đến trễ không thể trúng nhầm command mới.
- Ứng dụng không tự đặt ID. Bỏ `ICommand::setID()` và `mCommandID` (hiện chưa chỗ nào gán giá trị cho chúng).
- `CmdId` khác `TID`: TID nằm trong header bản tin để ghép request với reply, còn `CmdId` chỉ dùng nội bộ (xem §4.6).

### 4.2 `Event`

```cpp
enum class EventType { Start, Message, Reply, JobResult };   // dừng: CmdId::stop / CMD_STOP

struct Event {
    EventType                  type;
    CmdId                      cmd;
    std::unique_ptr<IMessage>  msg;      // Start (bản tin khởi tạo, có thể null) / Message
    RequestOrigin              origin;   // chỉ Start: request đến từ đâu, để trả lời (§4.3)
    CommandFactory             factory;  // Start: dựng command trên thread worker (§4.9)
    uint64_t                   tid;      // Reply: TID để sổ giao dịch TxLedger của worker khớp (§4.6)
    uint64_t                   jobId;    // JobResult
    std::unique_ptr<JobResult> result;   // JobResult
};

struct RequestOrigin {                   // nguồn gốc của bản tin đã tạo ra command
    PeerPtr  from;                       // null: command không tạo từ bản tin nhận được
    uint64_t tid;                        // TID của bản tin đó; 0 là giá trị hợp lệ từ mạng
    uint16_t replyId;                    // MsgID duy nhất reply() chấp nhận; 0: không có reply (vd notify)
    bool     replied;                    // đã trả lời thành công
};
```

- `RequestOrigin` do `WorkerManagement::createFromRequest` điền (§4.9), đi theo event `Start` rồi chuyển vào mục của command. Các loại event khác không mang nguồn gốc.
- `Event` chỉ move, không copy. Hàng đợi là `std::deque<Event>`.
- Bản tin đi kèm event dưới dạng `unique_ptr`. Event bị bỏ (vì command không còn) thì bản tin tự được giải phóng.
- Timer **không** đi qua hàng đợi, vì timer vốn đã nằm trong worker (§4.4).

### 4.3 `Worker`

```cpp
class Worker {
    // Thread khác được dùng (có lock). Lock và condition qua ILock/ICondition (platform/lock),
    // dựng bằng LockFactory::createLock(STD_MUTEX_LOCK) và LockFactory::createCondition().
    std::unique_ptr<ILock>      mLock;
    std::unique_ptr<ICondition> mCond;
    std::deque<Event>           mQueue;
    bool                        mRunning;
    // ... trạng thái drop dưới mLock: mQueueHighWater, mDropByMsgId, mOverloaded, cảnh báo drop (§4.10)
    // Bộ đếm drop/callback/timer (mDropped*, mLastDropUnixMs, mDropWarnings...) là std::atomic, đọc ngoài lock

    // CHỈ thread của worker được dùng (không lock)
    struct CommandSlot { std::unique_ptr<ICommand> cmd; RequestOrigin origin; };
    std::unordered_map<CmdId, CommandSlot>               mCmds;       // command và nguồn gốc của nó
    TimerHeap                                            mTimers;     // §4.4
    std::vector<TimerHeap::Fired>                        mFired;      // bộ đệm dùng lại cho collectExpired
    TxLedger                                             mLedger;     // sổ giao dịch: tx chờ + job chờ, §4.3.1
                                                                      // khai SAU mTimers: mượn TimerHeap& lúc dựng
public:
    bool post(Event ev);    // gọi từ thread bất kỳ: push dưới mLock rồi mCond->notifyOne(); false nếu bị drop (§4.10)
};
```

**Vòng lặp:**

```text
while running:
    LockGuard(*mLock)
      nếu không có timer:  mCond->wait(*mLock)                       đến khi queue có hàng hoặc dừng
      nếu có timer:        mCond->waitUntil(*mLock, timer gần nhất)  như trên, hoặc hết giờ
      batch ← lấy hết queue                                          (swap, nhả lock sớm)
    nhả mLock

    for ev in batch:            dispatch(ev)                 ← sự kiện TRƯỚC
    dispatchTimers():                                        ← timer SAU
        mTimers.collectExpired(now, mFired)                  (chụp một lần mỗi vòng)
        for f in mFired: nếu mTimers.take(f.timerId): gọi callback theo f.kind
```

**Xử lý sự kiện trước timer** là có chủ đích. Khi worker vừa bận xong mà cả reply lẫn timeout đều đã đến, reply được xử lý trước nên thắng (§5.3).

**`dispatch`:**

```text
nếu ev.type == Reply:     nếu !mLedger.matchReply(ev.tid, ev.cmd):         return   ← trễ, trùng, hoặc không phải của cmd
nếu ev.type == JobResult: nếu !mLedger.matchJobResult(ev.jobId, ev.cmd):   return   ← job-timeout đã xử lý, hoặc cmd đã dừng
it = mCmds.find(ev.cmd)
nếu không thấy: return                 ← command đã kết thúc; ev.msg tự giải phóng
ret = gọi callback tương ứng trên *it->second.cmd với Context   (onMessage / onJobResult / ...)
nếu ret == CMD_STOP: cleanup(ev.cmd)   ← mTimers.cancelAll(id), mLedger.commandStopped(id), mCmds.erase(id) (§5.4)
```

Giá trị `ret` quyết định vòng đời command (đã làm ở bước 1: trước đây `worker.cpp` bỏ qua nó). Sổ chỉ trả `bool`; mọi callback `on*` do `Worker` gọi **sau khi** sổ đã trả về.

**Nguồn gốc của request nằm ngay trong mục (`CommandSlot`) của command**, không phải một bảng thứ hai. Xóa mục khi command dừng hoặc khi dừng hệ thống là xóa luôn nguồn gốc, nên không có gì để rò và không cần hạn xóa. `Worker::reply` đọc nguồn gốc ở đây và quyết:

- **Chỉ trả lời một lần.** Đã gửi được thì lần sau trả `false` và log lỗi. Gửi thất bại thì được gọi lại.
- **Đúng mã.** MsgID của reply phải bằng `replyId`, tức `(mã request & 0x0FFF) | 0x2000`. Sai thì không gửi, trả `false` và log lỗi; command vẫn trả lời đúng lại được.
- **Phải tạo từ request.** Command tạo bằng `create`/`createIn`, hoặc từ một notify, thì `reply` luôn trả `false`.

#### 4.3.1 Sổ giao dịch `TxLedger` (nấc b1)

`CCWorker::TxLedger` (`platform/worker/TxLedger.{h,cpp}`) là **sổ giao dịch của một worker**: những gì worker đang chờ, gồm **tx** (request chờ reply, khóa theo `tid`) và **job** (việc chặn chờ kết quả, khóa theo `jobId`). Chi tiết chữ ký: `docs/LLD-worker-ledger-step1.md` §4.1.

- **Sở hữu:** `Worker` sở hữu một `TxLedger mLedger`, dựng bằng `mLedger(index, mTimers)`. Sổ **mượn** `TimerHeap&` của worker; `Worker` vẫn sở hữu heap (timer User, `nextDeadline`, `collectExpired`, `cancelAll`).
- **Sổ làm:** cấp `jobId` (`newJobId`, không bao giờ 0, không dùng lại); gọi `TidTable::allocAndInsert`/`erase`; gọi `ISender::send` cho request, reply và notify (`sendReply` gắn TID của request, `sendNotify` luôn gắn TID 0; `Worker` lấy sender bằng `WorkerManagement::GetSender()` mỗi lần gửi rồi truyền `ISender&`, sổ không cache); đặt và gỡ timer `ReplyTimeout`/`JobTimeout` của các entry nó giữ; khớp (`matchReply`, `matchJobResult`, `matchReplyTimeout`, `matchJobTimeout`); dọn (`commandStopped`, `clearAll`).
- **Sổ không làm:** không gọi callback và không biết `ICommand`; không giữ nguồn gốc của request và không kiểm luật trả lời (`Worker::reply` làm, §4.3); không có thread, không có khóa (chỉ thread worker chạm); không biết cờ đang dừng (`Worker` truyền `awaitReply = !mShuttingDown`) và không kiểm thread (`tCurrentWorker` ở lại `Worker`); không `cancelAll` timer; không nhận `Event`; chỉ trả giá trị (`bool`, `uint64_t`, `size_t`), không trả tham chiếu vào map của nó, vì callback chạy ngay sau khớp có thể gọi lại `sendRequest`/`runBlocking`.
- **Ở lại `Worker`:** hàng đợi, vòng lặp, phân nhánh theo loại event và loại timer để hỏi sổ, `guarded` và thống kê, bảng `mCmds`, submit lên `BlockingPool`, log "orphan reply-timeout/job-timeout" (khi `match*Timeout` trả `false`).
- **Khi cấp phát thất bại (`bad_alloc`):** `TimerHeap::add`, `TxLedger::sendRequest` và `TxLedger::armJob` cho **bảo đảm mạnh**: hoàn tác sạch mọi trạng thái quan sát được (timer còn hiệu lực, entry trong sổ, `tid` trong `TidTable`) rồi ném lại; một entry đã huỷ có thể còn trong heap như mọi timer bị huỷ, bị bỏ qua lười và được nén sau (§4.4). Phần hoàn tác chỉ xoá, không cấp phát. Với `sendRequest`, nếu lỗi xảy ra sau khi `ISender::send` đã gửi (lúc đặt reply-timeout hoặc ghi sổ) thì bản tin đã lên dây; `tid` đã bị xoá nên reply về sau bị bỏ như reply muộn. Exception đi qua `Context` ra callback; command không tự bắt thì `guarded` ghi log và dừng command (như mọi exception trong callback; đường dừng command khi hết bộ nhớ: §5.4). Riêng `runBlocking`: xem §4.8.
- `TidTable` **giữ nguyên** chỗ, API, mutex và vai định tuyến toàn tiến trình (§4.6). Layering: `TxLedger.h` chỉ include `TimerHeap.h`, `ISender.h`, header của `platform/command`; trong hai file của sổ, chỉ `TxLedger.cpp` include `TidTable.h` (`TxLedger.h` không include); cả hai không include `messaging/`, `transport/`, `worker.h`, `Context.h`, `ICommand.h`. Kiểu nơi gửi là `IPeer` (`peermgmt/IPeer.h`, qua `ISender.h`); header này không kéo theo `transport`.

```mermaid
flowchart TB
  subgraph wt["Thread worker, không khóa"]
    W["Worker<br/>hàng đợi, vòng lặp, guarded, thống kê<br/>bảng command, mShuttingDown, kiểm thread<br/>submit BlockingPool"]
    H["TimerHeap<br/>Worker sở hữu"]
    L["TxLedger: sổ giao dịch<br/>tx chờ, job chờ, cấp jobId<br/>trả bool, không gọi callback"]
    C["Command của app<br/>onMessage, onReplyTimeout<br/>onJobResult, onJobTimeout"]
    X["Context<br/>chỉ sống trong callback"]
    O["Nguồn gốc của request<br/>trong mục của command:<br/>peer, TID, mã reply, đã trả lời"]
  end
  T[("TidTable<br/>toàn tiến trình, có mutex")]
  S["ISender<br/>hôm nay là MessageRouter"]
  P["BlockingPool"]
  W -->|"matchReply, matchJobResult<br/>matchReplyTimeout, matchJobTimeout"| L
  L -->|"true hoặc false"| W
  W -->|"gọi on... sau khi khớp"| C
  C -->|"sendRequest, reply, sendNotify,<br/>runBlocking"| X
  X --> W
  W -->|"Worker::reply kiểm một lần, đúng mã"| O
  W -->|"gửi request, reply, notify<br/>newJobId, armJob<br/>commandStopped, clearAll"| L
  W -->|"sở hữu, cho sổ mượn tham chiếu"| H
  L -->|"add, take ReplyTimeout và JobTimeout"| H
  L -->|"allocAndInsert, erase"| T
  L -->|"send, ISender& do Worker truyền"| S
  W -->|"submit"| P
```

### 4.4 Timer trong worker

```cpp
class TimerHeap {                                // platform/worker/TimerHeap.{h,cpp}; chỉ thread worker dùng
    struct Entry { steady_clock::time_point deadline; uint64_t timerId; CmdId cmd; TimerKind kind; uint64_t arg; };
    struct Owner { CmdId cmd; TimerKind kind; uint64_t arg; };
    std::priority_queue<Entry, std::vector<Entry>, Later>       mHeap;     // min-heap theo (deadline, timerId)
    std::unordered_map<uint64_t, Owner>                         mActive;   // timerId → chủ: timer còn hiệu lực
    std::unordered_map<CmdId, std::unordered_set<uint64_t>>     mByCmd;    // chủ → các timerId
    uint64_t                                                    mNextId = 1;
};
// TimerKind: User (do command đặt) | ReplyTimeout (sổ đặt khi sendRequest, arg = tid)
//          | JobTimeout (sổ đặt khi armJob, arg = jobId)
```

- Dùng **`std::chrono::steady_clock`**: chỉ tăng, không bị ảnh hưởng khi chỉnh giờ hệ thống, một đơn vị duy nhất. Lỗi 1 không thể lặp lại.
- Heap chứa các entry. Bảng `mActive: timerId → Owner{cmd, kind, arg}` chứa các timer còn hiệu lực.
- **Huỷ timer** chỉ là xoá khỏi `mActive` (và `mByCmd`). Entry trong heap tới hạn mà không còn trong bảng thì bị bỏ qua (`nextDeadline` gỡ lười các entry đó khỏi đỉnh heap, `collectExpired` không trả chúng). Không cần tìm và xoá giữa heap.
- Timer tới hạn: `collectExpired(now, out)` lấy khỏi heap mọi entry có `deadline <= now` theo thứ tự (deadline, timerId) và chép những entry còn trong `mActive` ra `out`; chúng **vẫn còn hiệu lực** tới khi `Worker` gọi `take(timerId)`, nên một `cancel` chen giữa (do callback trước đó trong cùng vòng) vẫn thắng.
- `timerId` là số 64 bit đếm tăng trong từng worker, không dùng lại.
- Đặt timer bên trong callback không cần lock và không cần notify. Vòng lặp tự tính lại deadline gần nhất sau khi dispatch.
- Command kết thúc thì `cleanup` gọi `mTimers.cancelAll(id)`: xoá các timer của nó khỏi `mActive`. `TimerHeap` giữ thêm `mByCmd: CmdId → tập timerId` để làm việc này nhanh.
- `cancel(cmd, timerId)` chỉ huỷ timer `User` của đúng `cmd`; `ReplyTimeout`/`JobTimeout` chỉ được gỡ bằng `take` hoặc `cancelAll`. `take` do `Worker::dispatchTimers` gọi khi timer bắn, và do sổ giao dịch gọi khi khớp reply/kết quả job hoặc khi hoàn tác (`matchReply`, `matchJobResult`, nhánh `catch` của `sendRequest`/`armJob`).
- Timer đặt trong `onTimeout` (kể cả 0 ms) chỉ được xét ở vòng sau, nên một chuỗi timer 0 ms không bỏ đói event đang chờ. Timer 0 ms đặt trong lúc xử lý event thì `dispatchTimers` của chính vòng đó thấy.
- `ms` lớn hơn `kMaxTimerMs` (`2^40`, khoảng 34,8 năm) bị kẹp về mức đó, không tràn số thành bắn ngay.
- Heap tự dựng lại khi số entry đã huỷ quá nhiều (ngưỡng khoảng `2 × đang sống + 1024`).
- **Hết bộ nhớ khi gom timer tới hạn (X14):** `collectExpired` chép entry ra `out` (`mFired`, bộ đệm dùng lại) **trước** rồi mới lấy nó khỏi heap, nên `push_back` ném `bad_alloc` thì entry đó vẫn nguyên trong heap. `dispatchTimers` bắt `bad_alloc`: xử lý các timer đã gom được trong vòng này, phần còn lại ở lại heap và bắn ở vòng sau (deadline đã qua nên vòng lặp không ngủ). Timer không mất, giữ thứ tự (deadline, timerId), mỗi request/job vẫn đúng một kết quả; độ trễ được tính vào `lateTimers`/`maxTimerLagUs` như mọi timer trễ. Có một dòng `WARN`, giới hạn tối đa một dòng mỗi `dropWarnIntervalMs`; không có bộ đếm riêng trong `WorkerStats`. Không có backoff: nếu hết bộ nhớ kéo dài, vòng lặp chạy liên tục (vẫn xử lý event) cho tới khi cấp phát được. `mFired` chỉ phải cấp phát khi số timer tới hạn trong một vòng lớn hơn mức lớn nhất từng gặp.

### 4.5 `ICommand` và `Context`

```cpp
class ICommand {
public:
    virtual ~ICommand() = default;

    // Trả về CMD_CONTINUE hoặc CMD_STOP
    virtual int onStart       (Context& ctx, const IMessage* initial) = 0;  // initial: null nếu tự khởi tạo
    virtual int onMessage     (Context& ctx, const IMessage& msg) = 0;
    virtual int onTimeout     (Context& ctx, uint64_t timerId) = 0;
    virtual int onReplyTimeout(Context& ctx, uint64_t tid)      { return CMD_STOP; }
    virtual int onJobResult   (Context& ctx, uint64_t jobId, std::unique_ptr<JobResult> r) { return CMD_STOP; }
    virtual int onJobTimeout  (Context& ctx, uint64_t jobId)    { return CMD_STOP; }
    virtual void onShutdown   (Context& ctx)                    {}   // §5.5: được gửi bản tin, không chờ reply
};

// Worker tạo và truyền vào. CHỈ hợp lệ trong lúc callback đang chạy, không được lưu lại.
class Context {
public:
    CommandRef self() const;

    uint64_t startTimer (uint64_t ms);
    void     cancelTimer(uint64_t timerId);

    // Cấp TID, đăng ký vào bảng TID, gửi đi, đặt reply-timeout. Trả về tid (0 nếu gửi lỗi).
    // Trả về tid 64-bit, hoặc 0 nếu không gửi được. Phải trả về khỏi callback trước khi hết timeoutMs.
    uint64_t sendRequest(std::unique_ptr<IIPBaseMessage> req, const PeerPtr& to, uint64_t timeoutMs);
    // Trả lời request đã tạo ra command này: về đúng nơi gửi, đúng TID. Tối đa một lần, đúng mã (§4.3).
    bool     reply      (std::unique_ptr<IIPBaseMessage> rsp);
    // Bên gửi request đó (peerId() bằng 0); null nếu command không tạo từ bản tin nhận được.
    PeerPtr  requestPeer() const;
    // Một notify (0x3xxx), gửi một lần với TID 0, không chờ trả lời.
    bool     sendNotify (std::unique_ptr<IIPBaseMessage> msg, const PeerPtr& to);

    // Chạy fn trên blocking pool. Kết quả quay về onJobResult, hoặc onJobTimeout nếu quá timeoutMs. Trả về jobId.
    uint64_t runBlocking(std::function<std::unique_ptr<JobResult>()> fn, uint64_t timeoutMs);
};
```

**Command và địa chỉ** (QĐ-071). Command không cầm địa chỉ:
- **Command phía trả lời** không giữ gì về bên gửi. Nó gọi `ctx.reply(rsp)` từ callback bất kỳ, kể cả `onJobResult`, `onTimeout`, `onShutdown`. Nó phải được tạo từ request: qua `MessageRouter::registerCommand<T>` hoặc `WorkerManagement::createFromRequest<T>`.
- **Command chủ động gửi** giữ một `CCPeer::PeerPtr` (`shared_ptr<const IPeer>`), lấy từ danh sách peer hoặc từ `MessageRouter::udpPeer`/`fifoPeer`.
- **`onMessage` không có tham số cho biết bên gửi.** Command không biết reply đến từ địa chỉ nào; chỉ TID bảo vệ (F17). Phải xem lại điểm này trước khi mở cổng ra ngoài `127.0.0.1`.
- `requestPeer()` chỉ để in log hoặc so bằng `sameAddress`. **Không phải xác thực.**

**Quyền sở hữu bản tin:**
- Callback chỉ **mượn** bản tin (`const IMessage&`). Không được giữ con trỏ sau khi trả về, cần dữ liệu thì copy ra.
- Gửi đi thì **giao** bản tin qua `unique_ptr`.
- `IMessage` **phải có destructor ảo** (hiện đang thiếu ở `IMessage.h:38`).

**Destructor của command** (mô tả code hiện tại, `ICommand` không đổi):
- Chạy trên thread của worker sở hữu command: khi command dừng (§5.4), khi dựng xong mà không đăng ký được (§5.1), và khi dừng hệ thống (`destroyAllCommands`, §5.5).
- Chạy **ngoài `guarded`**: không có `Context`, không được đo thời gian (không tính vào số callback, callback chậm hay `currentCallbackUs`), thread giám sát không thấy nó kẹt.
- `WorkerManagement::Shutdown()` gọi từ destructor hay callback (tức trên thread của một worker, kể cả lúc huỷ command cuối cùng) **bị từ chối**: ghi log `ERROR` rồi trả về, không dừng gì và không join (`tCurrentWorker` được đặt suốt `run()`); tương tự trên thread của blocking pool (§4.8). Dừng hệ thống phải gọi từ thread điều khiển (§5.5).
- Vì vậy destructor phải **ngắn, không chặn, không ném**. `~ICommand` là `virtual ~ICommand() = default`, nên destructor của lớp con ngầm định là `noexcept`: exception thoát khỏi destructor gọi `std::terminate`, cả tiến trình dừng. Worker không bắt được lỗi này.

`SampleCommand` khi đó viết lại như sau:

```cpp
int onStart  (Context& c, const IMessage*)                 { mT = c.startTimer(5000); return CMD_CONTINUE; }
int onMessage(Context&, const IMessage&)                   { return CMD_STOP; }
int onTimeout(Context&, uint64_t)                          { return CMD_STOP; }
```

### 4.6 Bảng TID: ghép request với reply

```cpp
class TidTable {                          // toàn cục, có mutex; CHỈ dùng để định tuyến
    static constexpr size_t kMaxPendingTx = 1u << 20;
    std::unordered_map<uint64_t, CommandRef> mMap;
public:
    uint64_t                  allocAndInsert(CommandRef owner);  // tid ≠ 0, hoặc 0 nếu bảng đầy
    std::optional<CommandRef> find(uint64_t tid);                // chỉ tra, KHÔNG xoá
    void                      erase(uint64_t tid);               // chỉ TxLedger của worker sở hữu gọi
};
```

- **TID** là 64 bit: `(seq << 32) | rnd`. `seq` là bộ đếm 32 bit có quay vòng; `rnd` là 32 bit từ `std::random_device`. Header trên dây là 14 byte (MsgID u16, Len u16, TidSeq u32, TidRnd u32, SEQ u16), mọi trường big-endian (QĐ-032). `Len` là số byte VALUE theo sau header, không tính header; `SEQ` là số thứ tự mảnh dành cho phân mảnh về sau, hiện router luôn gửi 0 và bên nhận không dùng. `rnd` chỉ chặn việc đoán mò TID khi chưa thấy request. Ai đã thấy request thì thấy cả `seq` lẫn `rnd`. Reply **không** kiểm tra peer, và command cũng không được báo reply đến từ địa chỉ nào (§4.5).
- Bảng giữ tối đa `kMaxPendingTx` entry. Hết chỗ thì `allocAndInsert` trả 0 và không gửi.
- **`TidTable` chỉ dùng để định tuyến:** cho thread nhận biết reply phải gửi tới worker nào. Nó **không** quyết định kết quả của request.
- **Sổ giao dịch (`TxLedger`, §4.3.1) của worker sở hữu là bên quyết định.** Sổ giữ tx chờ (`tid → {cmd, timerId}`), là nguồn sự thật duy nhất về request đang chờ, và quyết định kết quả bằng giá trị `bool` trả về. Reply và reply-timeout đều được xử lý trên thread worker: `Worker` hỏi sổ (`matchReply` / `matchReplyTimeout`) **trước** mọi callback, và chỉ nhánh nào được sổ trả `true` mới được giao cho command. `Worker` là bên duy nhất gọi `on*`. Nhờ vậy command nhận **đúng một** trong hai (xem §5.3).
- `TidTable::erase(tid)` **chỉ do `TxLedger` của worker sở hữu gọi**: khi khớp reply, khi khớp timeout, khi gửi lỗi hoặc gửi lúc đang dừng, khi command kết thúc (`commandStopped`) và khi dừng hệ thống (`clearAll`). `TidTable` giữ nguyên chỗ, API, mutex và vai định tuyến toàn tiến trình; thread nhận chỉ gọi `find`.

### 4.7 Thread nhận

- **Transport đã được tách khỏi command và worker (bước 1).** Transport chỉ gửi và nhận bytes. Địa chỉ của transport là một số `uint64_t` do transport tự đặt nghĩa. Phía trên transport, đầu kia được biểu diễn bằng `CCPeer::IPeer` (`platform/peermgmt`, lớp cụ thể `UdpPeer`, `FifoPeer`); worker và command chỉ mang `PeerPtr` đi, không đọc được địa chỉ: `channel()` và `sendAddress()` là `protected`, chỉ `MessageRouter` gọi được. Nhờ vậy transport (UDP, FIFO...) có thể viết lại mà không phải sửa worker hay command.
- `ConnectionManagement` đã bị xoá. Thread nhận nằm ở `MessageRouter` (`platform/messaging`), tầng duy nhất được include cả worker, command, message và transport. Transport không include những tầng đó.
- Thread UDP **không gọi command**. `MessageRouter::onReceive`:
  1. bỏ gói dài hơn `MessageRouter::maxMsgSize()` (giới hạn lúc chạy, mặc định bằng trần `kMaxMsgSize = 2048`, `setMaxMsgSize` kẹp trong [14, 2048]; đếm `droppedTooLong`) hoặc ngắn hơn 14 byte (`droppedShort`); bỏ gói có `len != 14 + Len` (`droppedBadLength`), trên mọi transport; `decode` chỉ `memcpy` header, getter đổi byte order một lần. Khi gửi, router đóng dấu `Len = n - 14` và `SEQ = 0` lên bộ đệm đã mã hóa,
  2. phân loại theo nibble cao của MsgID (`0x1` request, `0x2` reply, `0x3` notify). `0x0002` không còn là request,
  3. nếu là **reply**: `TidTable::find(tid)`. Thấy thì `deliverReply` (event `Reply`, không phải `Message`), không thấy thì bỏ. Thread nhận không xoá TID,
  4. nếu là **request hay notify**: handler đã đăng ký, thường là `registerCommand<T>` → `createFromRequest<T>(msg, peer)`. Ngoại lệ: heartbeat được trả lời ngay trên thread nhận, kèm một lời gọi `RemotePeerMgmt::heartbeatSeen` (ARCHITECTURE §4.11).
- **Tạo đối tượng peer.** `makePeer(loại, kênh, địa chỉ)` là chỗ duy nhất dựng peer từ địa chỉ. Nó chạy trên thread nhận, **ngoài khóa của router**, và chỉ khi gói là request hoặc notify **có handler**. Gói reply và gói không ai nhận thì không tốn lần cấp phát này. Loại peer do `IChannel::peerType()` cho biết, hỏi một lần lúc `addChannel`.
- **Gửi.** `MessageRouter::send(peer, msg)` từ chối, trả -1 và đếm `RouterStats::droppedNotSendable` khi peer không có địa chỉ gửi được hoặc loại peer không khớp loại kênh.
- **Exception trên đường nhận** (X23, `4bf4baf`): `onReceive` bắt mọi exception từ factory, `decode`, handler của app và `create`. Gói đó bị bỏ, đếm ở `RouterStats::droppedException`, log tối đa một dòng mỗi 5 giây; thread nhận chạy tiếp. Phía gửi thấy như mất gói. ⚠️ Chưa phủ `FifoEndpoint`: nó cấp phát trên thread nhận trước khi vào router, `bad_alloc` ở đó vẫn dẫn tới `std::terminate` (backlog X26).
- Lỗi 7 và lỗi 8 được sửa ở bước này: notify không còn bị coi là request, và MsgID/Len/TID không bị đổi byte order hai lần.
- **Transport mới (bước 7).** `CCTransport::IEndpoint` (`platform/transport/IEndpoint.h`): `open(RxCallback)`, `sendTo(buf, len, addr)`, `close()`, `kind()`; callback là `std::function<void(const uint8_t*, int, uint64_t fromAddr)>`. Hai loại:
  - Các hàm đổi địa chỉ nằm ở `platform/transport/PeerAddress.h`, để `peermgmt` dùng được mà không thấy endpoint.
  - `UdpEndpoint` (`createUdpEndpoint(ip, port)`): địa chỉ `udpAddress(ip, port)` = `(IPv4 network order << 16) | port`. Datagram > 2048 byte (trần biên dịch `kMaxPayload`) bị bỏ khi nhận, `sendTo` trả -1 khi gửi.
  - `FifoEndpoint` (`createFifoEndpoint(path)`): named pipe Linux. Mỗi khung (`u16 frameLen`, `u16 pathLen`, path người gửi, payload ≤ 2048) ghi bằng một lần `write` ≤ `PIPE_BUF`, nên nguyên tử. Địa chỉ `fifoAddress(path)` là id toàn process của path; bên nhận trả lời về path người gửi có trong khung.
  - Thread nhận chung `RxThread`: `poll()` trên fd dữ liệu và một self-pipe, không timeout định kỳ. `close()` idempotent, đánh thức bằng self-pipe, `join`; khi trả về thì callback không còn chạy và không bao giờ được gọi nữa. Gọi từ chính callback thì chỉ đánh dấu dừng (log ERROR), không join. `open()` không `abort`: lỗi (ví dụ cổng bận) trả `false`.
  - `MessageRouter`: `IChannel::sendBytes(buf, len, uint64_t addr)`; `openEndpoint(unique_ptr<IEndpoint>)` đăng ký kênh trước rồi mới `open`, callback gắn id kênh nên không còn giới hạn 8 kênh UDP; loại endpoint chưa có lớp peer tương ứng thì `openEndpoint` thất bại; `openUdp`/`openFifo`; `udpPeer`/`fifoPeer` trả `PeerPtr` (null khi IP sai hoặc đường dẫn rỗng). Các lớp cũ (`IConnection`, `UDPConnection`...) đã xóa khỏi dự án này.

### 4.8 Blocking pool

- Một pool thread cố định cho các việc chặn: database, đọc file lớn.
- Kích thước mặc định **4 thread**, chỉnh được trong file cấu hình.
- **Không huỷ việc đang chạy.** Command kết thúc trong lúc việc của nó còn chạy thì việc vẫn chạy xong, kết quả gửi về worker và tự rơi vì command không còn.
- `ctx.runBlocking(fn, timeoutMs)`: pool chạy `fn`, rồi `post(Event{JobResult, cmdId, jobId, result})` về worker. Nếu command đã kết thúc trước đó thì event tự rơi.
- Đồng thời một timer **JobTimeout** được đặt, theo cùng cơ chế với reply-timeout. **Sổ giao dịch (`TxLedger`, §4.3.1)** giữ các job đang chờ (`jobId → {cmd, timerId}`), cấp `jobId` (`newJobId`) và đặt/gỡ timer `JobTimeout` trên `TimerHeap` mượn của worker. Việc submit lên `BlockingPool` ở lại `Worker`; job chỉ được ghi vào sổ (`armJob`) **sau khi** submit thành công (submit lỗi: `jobId` đã tiêu thụ, không có timer, không có entry). Kết quả về trước thì huỷ timer và gọi `onJobResult`. Timer nổ trước thì gọi `onJobTimeout`, và kết quả đến sau bị bỏ. Command nhận **đúng một** trong hai, kể cả khi event `JobResult` bị drop (§4.10).
- **`armJob` ném sau khi submit thành công** (cấp phát thất bại, §4.3.1): sổ đã hoàn tác sạch (không có timer, không có entry), `runBlocking` ném ra callback và không trả `jobId`. Job đã ở trong pool vẫn chạy như mọi job khác (không huỷ được); kết quả về bị `matchJobResult` trả `false` và bỏ như kết quả muộn. Command **không** nhận `onJobResult` hay `onJobTimeout` cho job đó.
- **Luật:** `fn` không được bắt (capture) `this`, tham chiếu tới command hay `Context`. Chỉ bắt **giá trị**, vì `fn` chạy trên thread khác.
- Mọi lời gọi blocking trong `fn` **phải có timeout**, để pool không cạn thread khi server treo.
- Đã làm ở bước 4 (chi tiết: `docs/LLD-blocking-pool-step4.md`):
  - `BlockingPool` (`platform/worker/BlockingPool.{h,cpp}`): số thread cố định, hàng đợi có giới hạn (`blockingQueueLimit`, mặc định 10 000). Hàng đợi đầy hoặc pool không có thread thì `runBlocking` trả 0 và không đặt timer.
  - Kết quả là `std::unique_ptr<JobResult>`: `onJobResult(ctx, jobId, std::unique_ptr<JobResult>)`, command nhận quyền sở hữu, kết quả có thể null. `fn` ném exception thì command nhận `JobError{what}`.
  - Event `JobResult` chỉ vào worker qua `WorkerManagement::deliverJobResult`; `post()` từ chối loại này. `cancelTimer` không huỷ được timer `JobTimeout`.
  - Dừng pool: không nhận job mới, **bỏ** job còn trong hàng đợi, **chờ** job đang chạy xong rồi join. `Shutdown()` dừng pool trước các worker, và bị từ chối khi gọi trên thread của pool.

### 4.9 `WorkerManagement`

```cpp
template <class T, class... Args>
CommandRef WorkerManagement::create(std::unique_ptr<IMessage> initial, Args&&... args);
template <class T, class... Args>
CommandRef WorkerManagement::createIn(const std::string& group, std::unique_ptr<IMessage> initial, Args&&... args);
template <class T, class... Args>
CommandRef WorkerManagement::createFromRequest(std::unique_ptr<IIPBaseMessage> req, PeerPtr from, Args&&... args);
```

- **`createFromRequest`** giống `create`, thêm một việc: ghi `from`, TID và mã reply của `req` làm nguồn gốc của command (§4.2). `req` null thì trả ref không hợp lệ. `from` null thì command vẫn chạy nhưng `reply` trả `false`. Không có bản chọn nhóm worker.

- Cấp `CmdId`, chọn worker, rồi `post(Event{Start, id, ...})`.
- **Chọn worker:** mặc định là worker có ít command nhất trong toàn bộ worker, như `getLWLWorker()` hiện nay. `createIn(group, ...)` chọn worker ít command nhất **trong một nhóm**. Nhóm được khai báo trong cấu hình, ví dụ một worker riêng cho command cần đúng giờ. Không khai báo nhóm thì chỉ có một nhóm mặc định chứa mọi worker.
- Nếu event Start bị drop (§4.10), `create` trả về `CommandRef` có `id == 0`. Bên gọi phải kiểm tra.
- Đã làm ở bước 4: nhóm khai báo **bằng tên** trong `WorkerConfig::groups` (đọc từ file ini bằng `loadWorkerConfig`, mục `[worker.groups]`, ví dụ `io = 1,2`). Chỉ số worker ngoài phạm vi bị bỏ, có WARN. `createIn` với nhóm không có hoặc rỗng: log ERROR, trả `CommandRef` không hợp lệ, `initial` được giải phóng. `Init(const WorkerConfig&)` nhận số worker, kích thước pool và các nhóm; `Init(uint16_t)` vẫn giữ.
- Command được **dựng ngay trên thread của worker** khi xử lý Start (dựng bằng factory gói trong event). Nhờ vậy `mCmds` chỉ có một thread đụng tới.
- Gọi được từ thread bất kỳ: `main()`, thread nhận, hay callback của command khác.

### 4.10 Giới hạn hàng đợi và drop

Mỗi worker có **ngưỡng hàng đợi**, mặc định 10 000 event, chỉnh được trong file cấu hình. Vượt ngưỡng thì event mới bị **drop**, có cảnh báo và được thống kê.

**Chính sách: một ngưỡng chung, áp dụng như nhau cho mọi loại event.** Không phân biệt ưu tiên.

Drop bất kỳ loại event nào cũng **không làm sai** và **không làm command bị treo**, vì mọi việc đang chờ đều có timer trong worker. Ngoại lệ là bản tin điều khiển không có timer đứng sau, hiện chỉ có `StopHeartbeat`: bị drop thì `HeartbeatCommand` chạy tiếp, `stopHeartbeat()` trả `false` để bên gọi gọi lại:

| Event bị drop | Hệ quả |
|---|---|
| `Start` (request mới từ mạng) | Không tạo command. Phía gửi tự timeout |
| `Start` (`create()` từ code) | `create()` trả `CommandRef{..., 0}`, bên gọi tự xử lý |
| `Reply` (reply đã khớp TID) | `tid` vẫn còn trong sổ giao dịch (`TxLedger`) của worker, nên reply-timeout nổ, gọi `onReplyTimeout` |
| `JobResult` | `jobId` vẫn còn trong sổ giao dịch (`TxLedger`) của worker, nên job-timeout nổ, gọi `onJobTimeout` |

**Khi drop:** `post` trả `false`, bản tin hoặc kết quả trong event tự giải phóng.

**Cảnh báo:**
- Ghi log `WARN` ngay lần drop đầu tiên, sau đó tối đa một `WARN` mỗi `dropWarnIntervalMs`. Số drop sau `WARN` cuối được ghi trong dòng `INFO` khi hàng đợi hết quá tải.
- Sau đó ghi tối đa một dòng mỗi 5 s, kèm số event bị drop trong khoảng đó. Cách này tránh làm ngập log đúng lúc hệ thống đang quá tải.
- Khi hàng đợi xuống dưới 80% ngưỡng, ghi một dòng `INFO` báo đã hết quá tải.

**Thống kê, mỗi worker** (biến `std::atomic`, đọc được từ thread bất kỳ):
- tổng số event bị drop, tách theo loại (`Start` từ mạng theo MsgID, `Start` từ `create()`, `Message`, `JobResult`),
- độ dài hàng đợi hiện tại và mức cao nhất từng đạt,
- thời điểm drop gần nhất.

`WorkerManagement::getStats()` trả về thống kê của mọi worker. Có thể ghi định kỳ ra log, ví dụ mỗi 60 s.

**Thực hiện ở bước 5** (chi tiết: `docs/LLD-monitoring-shutdown-step5.md`):
- Cấu hình trong `WorkerConfig` và mục `[worker]` của file ini: `queue_limit` (mặc định 10 000, `0` = không giới hạn), `drop_warn_interval_ms` (5000), `slow_callback_ms` (100), `late_timer_ms` (50), `monitor_interval_ms` (1000, `0` = không có thread giám sát), `stuck_worker_ms` (1000), `stats_log_interval_ms` (60 000, `0` = không ghi).
- `Worker::post` drop khi `mQueue.size() >= queueLimit`. Event bị drop được huỷ **sau khi nhả** `mLock`; dòng `WARN` cũng ghi sau khi nhả lock. Hết quá tải được phát hiện ngay sau `swap` hàng đợi trong vòng lặp worker (hàng đợi lúc đó rỗng), ghi một dòng `INFO`.
- Worker không biết `Start` đến từ mạng hay từ `create()`: đếm `droppedStart` chung, cộng bảng `droppedStartByMsgId` cho `Start` có bản tin ban đầu là `IIPBaseMessage`. Reply bị drop đếm riêng (`droppedReply`).
- `WorkerStats` còn có: số callback, số callback chậm (`> slowCallbackMs`, cảnh báo có giới hạn tần suất), thời gian callback dài nhất, thời gian callback **đang chạy** (`currentCallbackUs`), số timer đã bắn, số timer trễ (`> lateTimerMs`) và độ trễ lớn nhất.
- **Thread giám sát** trong `WorkerManagement` (chu kỳ `monitorIntervalMs`): cảnh báo worker kẹt khi một callback chạy quá `stuckWorkerMs` (một lần cho mỗi lần kẹt), và gọi `logStats()` mỗi `statsLogIntervalMs`. Nó không gọi vào command.

## 5. Luồng xử lý

### 5.1 Tạo và khởi động

```text
main / thread nhận        WorkerManagement               Worker k
   create<T>(...)  ───►  id = next++; chọn k
                         post(Start{id, factory}) ─────► dựng T, mCmds[id] = ...
                                                         onStart(ctx, initial)
                                                         CMD_STOP? → cleanup
```

`create` đã cộng tải cho worker k (`addLoad`) trước khi `post`; mọi nhánh không tạo được command đều trừ lại đúng một lần (`subLoad`):
- `post` thất bại (hàng đợi đầy, worker đã dừng) hoặc ném: `create` trừ tải và trả ref không hợp lệ (ném thì ném lại cho bên gọi).
- Factory ném, hoặc trả null, hoặc `CmdId` không hợp lệ/trùng: worker huỷ command nếu đã dựng, trừ tải, không gọi `onStart`; có log `ERROR` khi factory ném hoặc khi command đã dựng mà `CmdId` không hợp lệ/trùng (factory trả null thì không log).
- **Đăng ký vào `mCmds` thất bại** (`emplace` ném `bad_alloc`, X14): worker ghi log `ERROR` "cannot register command", huỷ command (destructor chạy ngoài `guarded`, §4.5), trừ tải, không gọi `onStart`. Command có thể bị huỷ ngay trong lúc `emplace` ném (node đã dựng rồi mới thất bại khi rehash) hoặc trong nhánh xử lý lỗi; trong cả hai trường hợp nó bị huỷ đúng một lần và tải trừ đúng một lần.

Ở hai nhánh sau, bên gọi đã nhận `CommandRef` hợp lệ nhưng command không tồn tại: mọi event gửi tới `id` đó rơi như gửi tới một command đã kết thúc (§3 nguyên tắc 2, bảng ở §5.4).

### 5.2 Request và reply bình thường

```text
Worker (onStart)              TxLedger (sổ)                    TidTable          Thread nhận
 sendRequest(req, to, 3000)
   ──► mLedger.sendRequest(id, sender, req, to, 3000, awaitReply = !mShuttingDown)
                               tid = allocAndInsert({k,id}) ──► [tid → {k,id}]
                               sender.send (UDP)
                               timer ReplyTimeout(tid) 3 s
                               ghi tx chờ: tid → {id, timer}
   ◄── tid
                                                                                   nhận reply(tid)
                                                               find(tid) ◄──────── → {k,id}
 ◄──────────────────────────────────────────────────────────── deliverReply: post(Reply{id, tid, msg})
 dispatch: mLedger.matchReply(tid, id)
                               còn chờ và đúng id → xoá tx, TidTable.erase(tid), take(timer) → true
           true → onMessage(ctx, msg) → CMD_STOP → cleanup
```

Hình luồng chính (gửi request, rồi reply hoặc reply-timeout):

```mermaid
sequenceDiagram
  participant Cmd as Command
  participant W as Worker
  participant L as TxLedger
  participant T as TidTable
  participant S as ISender
  participant H as TimerHeap
  participant R as Thread nhận
  Cmd->>W: sendRequest(req, to, timeoutMs) qua Context
  W->>W: kiểm thread, kiểm loại bản tin, GetSender
  W->>L: sendRequest(cmd, sender, req, to, timeoutMs, awaitReply = !mShuttingDown)
  L->>T: allocAndInsert(owner)
  T-->>L: tid (0 nếu bảng đầy: trả 0, không gửi)
  L->>S: send(to, req đã gắn tid)
  alt gửi lỗi hoặc awaitReply = false
    L->>T: erase(tid)
    L-->>W: 0 (gửi lỗi) hoặc tid (đang dừng)
  else bình thường
    L->>H: add ReplyTimeout(tid)
    L->>L: ghi tx chờ
    L-->>W: tid
  end
  W-->>Cmd: tid
  alt reply về trước
    R->>T: find(tid)
    R->>W: post Reply(cmd, tid, msg)
    Note over W: lượt sau, sự kiện trước timer
    W->>L: matchReply(tid, cmd)
    L->>T: erase(tid)
    L->>H: take(timerId)
    L-->>W: true (trễ, trùng, sai command: false, bỏ)
    W->>Cmd: onMessage(reply), bọc guarded
  else timer tới hạn trước
    W->>H: take(timerId)
    W->>L: matchReplyTimeout(tid, cmd)
    L->>T: erase(tid)
    L-->>W: true (false: log orphan, bỏ)
    W->>Cmd: onReplyTimeout(tid), bọc guarded
  end
```

**Phía trả lời.** Mỗi request tạo một command, worker thực hiện rồi gửi ra luôn:

```mermaid
sequenceDiagram
  participant N as Mạng
  participant R as MessageRouter (thread nhận)
  participant W as Worker
  participant C as Command
  participant L as TxLedger
  N->>R: request, TID = t
  R->>R: giải mã, tìm handler, makePeer ngoài khóa
  R->>W: createFromRequest: post Start(request, nguồn gốc)
  W->>W: dựng command, chuyển nguồn gốc vào mục của nó
  W->>C: onStart(ctx, request)
  C->>W: ctx.reply(rsp)
  W->>W: đúng thread, tạo từ request, đúng mã, chưa trả lời?
  alt không đạt
    W-->>C: false, log ERROR, không gửi
  else đạt
    W->>L: sendReply(rsp, peer, t)
    L->>R: ISender::send(peer, rsp có TID = t)
    R-->>N: reply về đúng nơi gửi
    W->>W: gửi được thì đánh dấu đã trả lời
    W-->>C: true, hoặc false nếu gửi lỗi
  end
  C-->>W: CMD_STOP
  W->>W: cleanup: nguồn gốc mất cùng command
```

Command được trả lời muộn, ví dụ sau `runBlocking`: nguồn gốc còn tới khi command kết thúc. Peer bị xóa khỏi danh sách online trong lúc đó không ảnh hưởng, vì command giữ đối tượng peer riêng.

### 5.3 Reply và timeout tranh nhau

Cả reply lẫn reply-timeout đều được xử lý **trên thread worker**, và `Worker` đều hỏi sổ giao dịch `mLedger` (§4.3.1) **trước** khi gọi callback. Sổ chỉ trả `true` khi `tid` còn chờ **và** thuộc đúng command; khi trả `true` nó đã xoá tx, gọi `TidTable::erase(tid)` và (với reply) gỡ timer:

```text
Worker nhận Reply(tid, cmd):
    mLedger.matchReply(tid, cmd) == true  → (sổ đã xoá tx, TidTable.erase(tid), take timer) → onMessage
    false                                 → timeout đã xử lý rồi, trùng, hoặc không phải của cmd → bỏ reply

Timer ReplyTimeout(tid) tới hạn (Worker đã take() được timer):
    mLedger.matchReplyTimeout(tid, cmd) == true → (sổ đã xoá tx, TidTable.erase(tid)) → onReplyTimeout
    false                                       → reply đã xử lý rồi → log orphan, bỏ qua
```

Hai nhánh chạy trên cùng một thread nên không thể chen nhau. **Mỗi request cho ra đúng một kết quả**, không cần lock hay cờ. Ngoài ra:
- **Reply bị drop** (§4.10) hoặc bị mất trên mạng thì `tid` vẫn còn trong sổ, timeout sẽ xử lý. Command không bao giờ treo.
- **Reply trùng lặp hoặc đến trễ** thì `tid` không còn trong sổ, `matchReply` trả `false`, nên bị bỏ.
- Worker xử lý sự kiện trước timer. Nếu worker vừa bận xong mà cả reply lẫn timeout đều đã tới, reply thắng.

Kết quả của blocking pool (`JobResult` / `JobTimeout`, §4.8) dùng đúng cơ chế này với job chờ trong sổ: `mLedger.matchJobResult(jobId, cmd)` (gỡ timer) trước `onJobResult`, `mLedger.matchJobTimeout(jobId, cmd)` trước `onJobTimeout`.

### 5.4 Command kết thúc

`cleanup(id)`, chạy trên thread worker:
1. `mTimers.cancelAll(id)`: xoá mọi timer của `id` khỏi `mActive` của `TimerHeap` (kể cả `ReplyTimeout`/`JobTimeout`).
2. `mLedger.commandStopped(id)`: sổ xoá mọi tx chờ của `id` (kèm `TidTable::erase(tid)` từng cái) và mọi job chờ của `id` (job vẫn chạy xong trên pool, kết quả về sau bị `matchJobResult` trả `false`). Không gọi callback.
3. Gỡ command khỏi bảng rồi mới huỷ (X14): chuyển `unique_ptr` ra khỏi `mCmds`, `mCmds.erase(id)` (nguồn gốc của request mất cùng lúc), trừ tải (`subLoad`), sau cùng mới `reset()` để destructor chạy trên thread worker. Destructor vì vậy chạy khi `mCmds` và tải của worker đã nhất quán (cùng thứ tự với `destroyAllCommands`). Destructor chạy ngoài `guarded`; luật destructor: §4.5.

Cả ba bước không cấp phát bắt buộc nên không ném `bad_alloc` khi hết bộ nhớ: `commandStopped` duyệt thẳng tập tid/job của command, không chép ra; lần nén heap trong `cancelAll`/`cancel` (§4.4) cấp phát trước khi đụng heap và bị bỏ qua nếu cấp phát thất bại, heap giữ nguyên; bước 3 chỉ tìm, chuyển con trỏ và xoá. Riêng destructor là code của app (§4.5).

**Cấp phát ngoài `guarded` trên thread worker (X14).** Exception thoát khỏi vòng lặp worker sẽ ra khỏi hàm thread và gọi `std::terminate` (cả tiến trình dừng), nên mọi chỗ có thể cấp phát ngoài `guarded` trên thread worker đều được xử lý:

| Chỗ | Khi `bad_alloc` |
|---|---|
| Lô event của vòng lặp | Là thành viên `mBatch` của `Worker`, dựng sẵn trong constructor (trên thread gọi `Init`); vòng lặp và pha dừng chỉ `swap`/`clear`, không cấp phát |
| Đăng ký command mới vào `mCmds` | Bỏ command, log `ERROR`, trừ tải (§5.1) |
| Gom timer tới hạn (`collectExpired`) | Phần chưa gom ở lại heap, bắn ở vòng sau, `WARN` có giới hạn tần suất (§4.4) |
| Chép danh sách `CmdId` để gọi `onShutdown` (§5.5) | Duyệt thẳng `mCmds`; an toàn vì trong pha này không gì thêm hay xoá command. Mỗi command vẫn nhận `onShutdown` đúng một lần |
| Dọn command (`stopCommand`) | Không cấp phát (ở trên) |
| Lấy lock/chờ condition (`ILock::lock`, `ICondition::wait`/`waitUntil` trên `mLock`; mutex của `TidTable` trong `TidTable::erase`) | Không cấp phát, nhưng về lý thuyết có thể ném `std::system_error` khi mutex hỏng; không xử lý riêng: exception đó vẫn dẫn tới `std::terminate` |

Phần còn lại trên thread worker không cấp phát: `guarded` (dựng `Context`, đo thời gian), tra `mCmds`, các hàm khớp và dọn của `TxLedger`, `cancel`/`cancelAll`/`take`/`nextDeadline` của `TimerHeap`, và `destroyAllCommands` (`mLedger.clearAll()` chỉ xoá; `mTimers = TimerHeap()` dựng mặc định và gán move không cấp phát với thư viện chuẩn GCC). Những gì command gọi qua `Context` (`startTimer`, `sendRequest`, `runBlocking`, `create`) chạy bên trong `guarded`: exception về `guarded`, command bị dừng (§4.3.1).

**Ghi log khi hết bộ nhớ:** `LogPrint` định dạng vào bộ đệm trên stack và không bao giờ ném exception, nên dùng được trong mọi nhánh xử lý `bad_alloc` ở trên. Sau `LogInit`, dòng log được chép vào hàng đợi của thread log; bản chép có thể cấp phát khi dòng dài hơn khoảng 250 byte.

- **Cấp phát thất bại trên thread gọi:** `SpdLog::write` trả `false`, `logWrite` ghi dòng đó thẳng ra stdout bằng `StdoutLog` trên stack, không cấp phát. Bảo đảm của X12–X14 vì vậy giữ nguyên.
- **Thất bại trên thread log** (định dạng, ghi file): exception bị bắt tại chỗ, không thoát khỏi thread. Dòng ra stdout nếu chưa đích nào ghi được.
- ⚠️ **Không bảo đảm dòng nào cũng ra.** Hàng đợi đầy thì dòng mới bị bỏ và `write` vẫn trả `true`, nên đường dự phòng không chạy. Tiến trình chết ngay sau đó (`std::terminate`, crash) thì các dòng còn trong hàng đợi mất, kể cả dòng vừa ghi trong nhánh `bad_alloc`.

Sau bước 3, mọi thứ còn tham chiếu tới `id` đều vô hại:

| Đến trễ | Kết quả |
|---|---|
| Event còn trong hàng đợi (trừ Reply, JobResult) | `mCmds.find` không thấy, bỏ, bản tin tự giải phóng |
| Timer còn trong heap | không có trong `mActive`, bỏ |
| Reply từ mạng | `find(tid)` không thấy, bỏ ở thread nhận; nếu event Reply đã vào hàng đợi thì `mLedger.matchReply` trả `false` (tx đã bị xoá ở bước 2), bỏ trước khi tra `mCmds` |
| Kết quả từ blocking pool | event JobResult tới, `mLedger.matchJobResult` trả `false` (job đã bị xoá ở bước 2), bỏ trước khi tra `mCmds` |

### 5.5 Dừng hệ thống

Thứ tự:
1. Dừng thread nhận: không còn event mới từ mạng.
2. Dừng blocking pool: chờ hoặc huỷ việc đang chạy, `join`.
3. Dừng các worker. Mỗi worker, trên chính thread của nó:
   1. Gọi `onShutdown(ctx)` cho từng command còn sống. Command được gửi bản tin, ví dụ huỷ đăng ký, nhưng **không chờ reply**: `sendRequest` lúc này chỉ gửi đi, không đặt reply-timeout. Không cho đặt timer mới. Mặc định của callback là không làm gì.
   2. Bỏ các event chưa xử lý: phần còn trong lô đang cầm và phần còn trong hàng đợi (event Start bị bỏ thì trừ tải của worker).
   3. Huỷ mọi command, xoá các TID của chúng khỏi `TidTable`, rồi thoát. Thứ tự trong `destroyAllCommands`: `mLedger.clearAll()` (`TidTable::erase` mọi tid chờ, xoá hết tx và job) chạy **trước** `mTimers = TimerHeap()`, vì heap mới đánh `timerId` lại từ 1 nên `timerId` cũ còn trong sổ sẽ trỏ nhầm timer mới; sau đó mới huỷ các command. Thread điều khiển `join` worker.

**Thực hiện ở bước 5:**
- Bước 1 là `MessageRouter::Stop()`: từ đó `onReceive` bỏ mọi gói (đếm `droppedStopped`). `Stop()` **không** đóng endpoint: gửi vẫn chạy, nên `onShutdown` gửi được bản tin (quyết định 5 ở §11).
- Bước 7 thêm `MessageRouter::Close()`, gọi **sau** `WorkerManagement::Shutdown()`: idempotent, bao gồm `Stop()`, chép các kênh ra dưới lock rồi đóng mọi endpoint ngoài lock (thread nhận được `join`). Kênh vẫn nằm trong bảng tới `Reset()`, nhưng `send()` qua endpoint đã đóng trả lỗi. Gọi `Close()` hay `Reset()` từ thread nhận (handler của `registerHandler`) chỉ áp dụng `Stop()` và log ERROR: join thread nhận khác từ một thread nhận có thể deadlock (hai handler cùng `Close()`), còn `Reset()` sẽ huỷ endpoint mà thread đang chạy trong đó. `Init()` xoá cờ `Stop()`, nên `Close(); Init();` nhận gói lại được.
- Thứ tự trong app: `MessageRouter::Stop(); WorkerManagement::Shutdown(); MessageRouter::Close();`.
- **Log:** `LogInit()` gọi trước `WorkerManagement::Init`. `LogClose()` gọi **sau cùng**, sau `MessageRouter::Close()`, khi mọi thread khác của platform đã `join`. Nó chờ thread log ghi hết hàng đợi rồi `join` thread đó, nên log của cả quá trình dừng được giữ lại. Các nhánh thoát sớm của app cũng phải gọi `LogClose()`, nếu không thì mất các dòng còn trong hàng đợi; ba app mẫu đã làm vậy.
- ⚠️ `LogClose()` chờ không giới hạn: đĩa treo hoặc stdout là pipe không ai đọc thì app không thoát được. Dòng log gọi sau `LogClose()` ra thẳng stdout.
- `WorkerManagement::Shutdown()`: dừng thread giám sát trước (`join`), rồi lấy instance ra (`create` từ đây trả ref không hợp lệ), dừng pool, rồi dừng từng worker.
- Trong `onShutdown`: `sendRequest` gửi đi và trả tid ≠ 0, nhưng TID bị xoá khỏi `TidTable` ngay và không có reply-timeout; `startTimer` và `runBlocking` trả 0; `reply` và `sendNotify` chạy bình thường; `create` trả ref không hợp lệ. Mỗi command sống được gọi đúng một lần, bọc `guarded` (exception chỉ ghi log). Sau `onShutdown` command không nhận callback nào nữa, chỉ bị huỷ.
- `server.cpp` và `client/client.cpp` bắt `SIGINT`/`SIGTERM`, rồi gọi `MessageRouter::Stop()`, `WorkerManagement::Shutdown()`, (từ bước 7) `MessageRouter::Close()` và `LogClose()` trước khi `main` trả về. Đối số dòng lệnh thứ nhất, nếu có, là file ini cấu hình worker và log.

**Module có thread riêng (`performancemgmt`, `firmwaremgmt`, `peermgmt`)** dừng thread của mình giữa `MessageRouter::Stop()` và `WorkerManagement::Shutdown()`, và xóa dữ liệu sau `MessageRouter::Close()`. Bảng khởi động và dừng đầy đủ: [ARCHITECTURE.md](ARCHITECTURE.md) §4.7. Thứ tự hiện nay:
- `server`: `MessageRouter::Stop()`, `stopPerformance()`, `stopFirmware()`, `stopPeerMgmt()`, `WorkerManagement::Shutdown()`, `MessageRouter::Close()`, `unloadPerformance()`, `unloadFirmware()`, `unloadPeerMgmt()`, `LogClose()`. Nhánh thoát sớm khi không mở được cổng cũng theo thứ tự này. Chức năng không bật thì hàm của nó không làm gì.
- `client`: như trên, không có các hàm `…Performance`, `…Firmware`.
- `PerformanceMgmt::Stop()` (QĐ-063) đánh thức và `join` thread thu thập, chờ lâu nhất bằng một lượt đọc `/proc`. Sau `Stop()` command vẫn gọi `latest()` được; sau `Reset()` thì nhận con trỏ rỗng.
- `PeerMgmt::Stop()` đánh thức và `join` thread kiểm tra. Sau đó `heartbeatSeen` trả `Ignored`, nhưng danh sách **vẫn đọc được** trong `onShutdown`. Handler heartbeat còn chạy dở trên thread nhận vì vậy vô hại. `PeerMgmt::Reset()` xóa danh sách, chỉ gọi khi mọi thread nhận đã `join`.
- Giới hạn: từ `MessageRouter::Stop()` không còn heartbeat mới. `Shutdown()` kéo dài hơn 3 chu kỳ (mặc định 15 giây) thì danh sách online trả rỗng.

**Dừng khi có nâng cấp firmware** (QĐ-071, chỉ ở `server`). `stopFirmware()` gọi `FirmwareMgmt::Stop()`, `unloadFirmware()` gọi `FirmwareMgmt::Reset()`:

```mermaid
sequenceDiagram
  participant M as main
  participant R as MessageRouter
  participant F as FirmwareMgmt
  participant J as Việc firmware (pool)
  participant W as WorkerManagement
  M->>R: Stop()
  M->>F: Stop()
  F-->>J: bật cờ ngắt của việc kiểm CRC
  Note over F: từ chối việc mới, join thread dọn
  F-->>M: xong
  M->>W: Shutdown()
  Note over W: pool: bỏ việc còn trong hàng đợi, chờ việc đang chạy
  J-->>W: việc đang chạy kết thúc
  W->>W: onShutdown: FwApplyCommand gửi notify còn nợ
  W-->>M: xong
  M->>R: Close()
  M->>F: Reset()
  Note over F: bỏ trạng thái, trả kho lưu
```

- **Ngắt việc kiểm CRC là việc của app, qua `Stop()`, không phải của command:** `Shutdown()` chờ việc đang chạy trong pool trước khi gọi `onShutdown`, nên ngắt trong `onShutdown` là quá muộn. Đây không phải cơ chế hủy việc chung của pool: quyết định 3 ở §11 giữ nguyên.
- **Đang ghi khối hoặc kiểm CRC lúc dừng:** kết quả bị bỏ, không trả lời. Ảnh dở bị xóa ở lần khởi động sau.
- **Đang áp dụng lúc dừng:** `Shutdown()` chờ xong, ảnh được áp dụng, `onShutdown` gửi kết quả thật. Không gọi `restartDevice()`.
- **Việc áp dụng còn trong hàng đợi, hoặc bắt đầu sau `Stop()`:** kho không bị chạm, `onShutdown` gửi `ApplyFail`.
- `Stop()` có thể chờ một lần xóa ảnh đang chạy của thread dọn. `Reset()` phải sau `Shutdown()`.
- `client --fw` không có bước riêng: `onShutdown` của `FwUpdateCommand` gửi lệnh hủy một lần rồi báo `Cancelled`.
- Giới hạn: kho treo trong một lời gọi thì `Shutdown()` chờ mãi; kho phải tự có hạn. Áp dụng kéo dài hơn 3 chu kỳ heartbeat sau `MessageRouter::Stop()` thì danh sách online đã rỗng và không gửi được notify.

## 6. Luật về thread

| Dữ liệu | Ai đọc/ghi | Bảo vệ |
|---|---|---|
| `Worker::mQueue`, `mRunning`, `mQueueHighWater`, `mDropByMsgId`, `mOverloaded`, trạng thái cảnh báo drop | mọi thread (`post`, `stats`), worker (lấy ra) | `mLock` (`ILock`) + `mCond` (`ICondition`) |
| Bộ đếm thống kê của `Worker` (`mDropped*`, `mLastDropUnixMs`, `mDropWarnings`, callback, timer) | ghi: thread `post` hoặc worker; đọc: thread bất kỳ (`stats()`) | `std::atomic` |
| `Worker::mCmds`, `mTimers` (kể cả `mActive`, `mByCmd` bên trong), `mFired` | chỉ thread worker | không cần |
| `Worker::mLedger` (`TxLedger`: tx chờ và job chờ của một worker) | chỉ thread worker; không có thread riêng, không gọi callback | không cần |
| Object `ICommand` | chỉ thread worker sở hữu nó | không cần |
| Nguồn gốc của request (`RequestOrigin` trong mục của command) | chỉ thread worker sở hữu command | không cần |
| Đối tượng `IPeer` đã chia sẻ qua `PeerPtr` | thread nhận tạo; worker, danh sách peer, `main` cùng đọc | không đổi sau khi chia sẻ (`shared_ptr` tới hằng) |
| `RemotePeerMgmt`: danh sách peer, cấu hình, cờ dừng, bộ giới hạn log | thread nhận, worker, thread kiểm tra, `main` | khóa riêng của module (`ILock`) |
| `LocalPeerMgmt`: `peer_id`, firmware version của tiến trình | ghi: `main` lúc load, bên gọi `setFwVersion`; đọc: mọi thread | khóa riêng (`ILock`) |
| `Context` | chỉ trong callback đang chạy | không được lưu lại |
| `TidTable` | thread nhận, mọi worker | mutex riêng |
| `gNextCmdId` | mọi thread | `std::atomic` |
| `FirmwareUpdateSession`: trạng thái phiên, version đang chạy, quyền dùng kho, cờ dừng | worker, pool, thread dọn, `main` | khóa riêng của module (`ILock`) |
| `FwStoreJob`: mức và kết quả của việc áp dụng | worker, pool | cùng khóa của module; các trường mô tả việc chỉ ghi một lần lúc cấp |
| Cờ ngắt trong mỗi `FwStoreJob` | ghi: worker, thread dọn hoặc `main`; đọc: việc kiểm CRC trên pool | `std::atomic` |
| Đối tượng `IFirmwareStore` | bên đang giữ quyền dùng kho (pool hoặc thread dọn); `main` lúc `Init` | quyền dùng kho: mỗi lúc một việc, gọi ngoài khóa |
| `PerformanceMgmt`: vòng con trỏ bản chụp, vị trí ghi, cờ dừng | thread thu thập, worker, `main` | khóa riêng của module (`ILock`) |
| Nội dung `PerfSnapshot` | mọi thread đọc | không đổi sau khi công bố |
| Các `ICounterSource` | thread thu thập; `main` lúc `Init`, và lúc `Reset` sau khi đã `join` | không cần |
| [ĐÃ DUYỆT, CHƯA CODE: QĐ-102] `platform/api`: trạng thái vòng đời, số lời gọi đang vào, bảng tay nắm peer | mọi thread của app; `main` (`init`, `deinit`) | khóa riêng của `api` (`ILock`) + `ICondition` |
| [ĐÃ DUYỆT, CHƯA CODE: QĐ-102] Đối tượng bọc callback của một lời gọi API | thread gọi API, worker; thread gọi `deinit` khi dừng | một trạng thái `std::atomic`, đổi thất bại thì đọc lại và thử tiếp |
| `SpdLog`: con trỏ pool, con trỏ logger, `closed` | mọi thread gọi `LogPrint`, `main` (`LogClose`) | khóa log (`ILock`) |
| Hàng đợi log 8192 dòng | mọi thread gọi `LogPrint` (đưa vào), thread log (lấy ra) | mutex riêng bên trong spdlog |
| `BackendSink`: sink stdout, sink file, trạng thái file hỏng | sau `LogInit`, chỉ thread log | không cần |

**Thread log** (QĐ-039) là `std::thread` do spdlog tạo trong `LogInit` và `join` trong `LogClose`, ngoài `IThread`. Đây là ngoại lệ duy nhất của luật "thread chỉ qua `IThread`". Thread này chặn mọi signal, không gọi `LogPrint` và không gọi vào phần nào khác của platform.

**Thread dọn của `firmwaremgmt`** (QĐ-071) tạo qua `ThreadFactory` trong `FirmwareMgmt::Init`, `join` trong `Stop()`. Nó ngủ trên `ICondition`, thức khi có ảnh phải xóa, đúng lúc phiên hết hạn, và chậm nhất 10 giây một lần. Nó đóng phiên quá hạn và xóa ảnh dở khi kho rảnh. Exception trong một lượt bị bắt tại chỗ, thread nghỉ 1 giây rồi chạy tiếp. Nó không chạm command, worker hay transport.

**Thread thu thập của `performancemgmt`** (QĐ-063) tạo qua `ThreadFactory` trong `PerformanceMgmt::Init`, `join` trong `Stop()`. Nó ngủ trên `ICondition`, mặc định 30 giây dậy một lần (lần hai sau 1 giây), đọc `/proc` ngoài khóa rồi công bố một bản chụp. Nó không chạm command, worker hay transport.

**Thread kiểm tra của `peermgmt`** (QĐ-071) tạo qua `ThreadFactory` trong `PeerMgmt::Init`, `join` trong `Stop()`. Nó ngủ trên `ICondition`, 5 giây dậy một lần, xóa các peer quá 3 chu kỳ không có heartbeat. Exception trong một lượt bị bắt tại chỗ, thread chạy tiếp. Nó không chạm command, worker hay transport.

**Luật của `PeerPtr`:** hàm đặt địa chỉ chỉ gọi lúc dựng, trước khi chia sẻ. Đổi địa chỉ là thay đối tượng mới, không sửa đối tượng cũ, nên đọc không cần khóa. Thread nào nhả bản cuối thì thread đó hủy đối tượng. `ctx.requestPeer()`, như mọi hàm của `Context`, chỉ gọi trên thread worker; bản `PeerPtr` nhận về thì giữ và chuyển sang thread khác được.

**Hai khóa của `peermgmt` là khóa lá:** trong khóa chỉ so sánh, chép dòng và sửa danh sách; không `LogPrint`, không gọi vào `transport`, không tạo hay hủy đối tượng peer. `sameAddress` và `sendable` chỉ đọc trường của đối tượng nên gọi được trong khóa.

**Khóa của `firmwaremgmt` là khóa lá**, nằm trong `FirmwareUpdateSession`: mỗi hàm kiểm trạng thái rồi đổi trạng thái trong một lần giữ khóa; trong khóa không gọi kho, `LogPrint` hay module khác. Ngoại lệ là `sameAddress` và `sendable`, chỉ đọc trường không đổi.

**Quyền dùng kho (`FwStoreJob`):** việc chạm đĩa không làm trong khóa. Worker xin quyền dưới khóa, pool làm việc ngoài khóa, rồi trả quyền trong cùng lần giữ khóa ghi nhận kết quả. `FwStoreJob` bị hủy mà chưa trả thì tự trả, và có thể bị hủy trên mọi thread (worker, pool, `main` khi pool bỏ hàng đợi).

**Khóa của `PerformanceMgmt` cũng là khóa lá:** trong khóa chỉ đổi hoặc chép con trỏ; không cấp phát, không đọc file, không `LogPrint`, không hủy bản chụp cũ.

**[ĐÃ DUYỆT, CHƯA CODE: QĐ-102]** **Khóa và cổng đếm của `platform/api`:**

- Hàm lệnh kiểm trạng thái "Chạy" và tăng bộ đếm trong cùng một lần giữ khóa; giảm sau khi đã nhả mọi tham chiếu. `deinit` chuyển sang "Đang dừng", chờ bộ đếm về 0 rồi mới gọi `MessageRouter::Stop()`.
- Khóa này là khóa lá: không giữ khi gọi `create`, `Shutdown`, `Close`, hay khi chạy callback của app.
- Hàm lệnh không bao giờ chờ callback, nên việc chờ bộ đếm luôn kết thúc.

**Thứ tự lock:** ngoài khóa log, không có chỗ nào giữ hai lock cùng lúc. `post` chỉ lấy `mLock` của một worker, còn `TidTable` lấy và nhả trước khi `post`. Vì vậy không thể deadlock.

**Khóa log là khóa cuối cùng.** `LogPrint` có thể lấy khóa của `SpdLog` khi thread gọi đang giữ một lock khác; bên trong khóa đó nó chỉ chép dòng vào hàng đợi (lấy thêm mutex của hàng đợi), không ghi ra stdout hay đĩa. Module log không gọi ngược ra platform khi giữ hai khóa này, nên không tạo vòng chờ.

Dù vậy vẫn **không ghi log khi đang giữ lock**: khi chưa `LogInit`, sau `LogClose` hoặc khi hết bộ nhớ, dòng log được ghi thẳng ra stdout trên thread gọi và có thể chặn. Cách làm: quyết định trong lock, nhả lock rồi mới ghi, như `Worker::post` và `sendTo` của `UdpEndpoint`, `FifoEndpoint` (đã sửa ở bước log). Còn lại, để backlog: `open` của hai endpoint (chỉ lúc mở kênh) và `lookupOrLearn` (một lần mỗi tiến trình).

## 7. Luật callback ngắn

**Worker chỉ chạy logic điều khiển:** nhận sự kiện, quyết định, cập nhật trạng thái, gửi bản tin, đặt hoặc huỷ timer, giao việc nặng. Sau đó trả về.

- Mục tiêu: mỗi callback **dưới 1 ms**.
- **Cấm** trong callback: I/O chặn (gọi mạng đồng bộ, database, `sleep`, `recv` chặn), tính toán nặng (parse hay mã hoá payload lớn), chờ lock của module khác. Ngoại lệ: khóa lá chỉ giữ trong vài phép so sánh và chép, hiện có `TidTable`, `PerformanceMgmt`, `RemotePeerMgmt`, `LocalPeerMgmt` và `FirmwareMgmt` (§6). `PerformanceMgmt::latest()`, `history()` và các hàm công khai của `RemotePeerMgmt`, `LocalPeerMgmt` gọi thẳng được; `listOnline()` chép cả danh sách (mặc định tối đa 256 dòng). Với `FirmwareMgmt`: `acceptOpen`, `acceptBlock`, `acceptApply`, `status`, `abort`, `applyResult`, `finishApply` gọi thẳng được; `open`, `storeBlock`, `apply` chạm đĩa nên phải đi qua `runBlocking`.
- **Gửi notify cho nhiều peer:** mỗi lời gọi `sendNotify` gửi cho một peer; command tự chia lô để callback vẫn ngắn.
- **Command được sống lâu, callback thì không.** Một quy trình nhiều bước kéo dài nhiều phút vẫn được, miễn là chia thành các callback ngắn. Ví dụ một quy trình đăng ký nhiều bước:

  ```text
  onStart      → runBlocking(đăng ký với dịch vụ ngoài, 10 s)
  onJobResult  → gửi request tiếp theo, startTimer(5 s)
  onMessage    → READY
  onJobTimeout / onTimeout → thử lại hoặc CMD_STOP
  ```

**[ĐÃ DUYỆT, CHƯA CODE: QĐ-102]** **Callback của app ngoài, qua `platform/api`**, theo cùng luật: ngắn, không chặn.

- Callback kết quả chạy trên worker; notify firmware chạy trên thread nhận; callback "bị hủy" chạy trên worker, hoặc hiếm khi trên thread đang gọi `deinit`. Callback không bao giờ chạy trên thread đang gọi hàm lệnh.
- Callback có thể chạy trước khi hàm lệnh trả về. Nó gọi lệnh khác được; `init` và `deinit` thì bị từ chối, nhận ra bằng một biến `thread_local` của `api`.
- `api` bắt mọi exception của callback. Giám sát callback chậm không phủ notify và callback chạy từ destructor.
- App không được giữ khóa mà callback cần khi gọi `deinit`.

**`LogPrint` được gọi trong callback.** Sau `LogInit`, nó chỉ định dạng và đưa dòng vào hàng đợi; thread log mới ghi ra stdout và file, nên worker không còn chờ đĩa. Chi phí trên thread gọi chưa đo. Vẫn phải theo các điều kiện sau:

- Chưa `LogInit` (ini không có mục `[log]`) thì `LogPrint` vẫn ghi đồng bộ ra stdout trên thread worker.
- Không ghi log theo từng bản tin ở mức INFO trở lên: log dồn dập làm đầy hàng đợi và đẩy mất dòng quan trọng. ⚠️ `SampleRequestCommand` và `SampleResponderCommand` còn vi phạm, để backlog.
- Log mà bên ngoài kích được (gói hỏng, gửi lỗi) phải giới hạn tần suất tại chỗ gọi, cùng lý do.
- File log nên nằm trên đĩa cục bộ. Đo trên WSL khi còn ghi đồng bộ: ổ Linux tốn 22–56 micro giây một dòng, `/mnt/c` tốn 4,7 ms. Đĩa chậm hoặc treo không còn làm trễ worker, nhưng hàng đợi đầy dần và dòng mới bị bỏ. Chưa đo trên máy triển khai.
- Không dựa vào việc dòng log đã ra file ngay khi `LogPrint` trả về.

**Nếu vi phạm:** sự kiện và timer **không mất**, nhưng cả worker bị trễ. Command khác trên cùng worker phản hồi muộn, và phía bên kia có thể timeout. Tách thread timer riêng cũng **không** cứu được, vì `onTimeout` vẫn phải chạy trên worker (§9).

**Giám sát:**
- Đo thời gian mỗi callback, vượt ngưỡng (mặc định 100 ms, `slowCallbackMs`) thì ghi log cảnh báo, kèm loại command và loại sự kiện.
- Đo độ trễ timer (`now - deadline`) và độ dài hàng đợi, vượt ngưỡng thì cảnh báo.

## 8. Các thành phần bị bỏ hoặc thay

| Hiện tại | Thay bằng |
|---|---|
| `TimerManagement`, thread timer, `ITimer`, `MonoticTimer`, `TimerFactory` | Timer heap trong worker (§4.4) |
| `ConnectionManagement::mTransaction`, `mTransactionTimeout`, thread transaction, `addTransaction`, `findAndDeleteTransaction` | `TidTable` cùng timer ReplyTimeout (§4.6) |
| `Job`, `std::queue<Job>`, các loại `*_JOB_TYPE`, polling bằng `usleep` | `Event`, `std::deque<Event>`, `condition_variable` |
| `ICommand::exec/expired/start/destroy`, `mTimer`, `mTimerState`, `mDestroyed`, `setID` | `WorkerManagement::create<T>()`, giá trị trả về `CMD_STOP`, `Context` |
| `IAction` | Gộp vào `ICommand` |
| Transport phụ thuộc command (theo dõi transaction, `IAction`) | Transport chỉ gửi/nhận bytes, địa chỉ là số do transport đặt nghĩa (§4.7); transport có thể viết lại mà không đụng worker/command |
| Truyền bản tin bằng con trỏ thô | `std::unique_ptr<IMessage>` |
| `CCCommand::Peer` (`{channel, addr}`), tham số `from` của `onMessage` (bỏ ở K6, `9ebe9cd`) | `CCPeer::PeerPtr`; `ctx.requestPeer()` khi cần biết bên gửi request (§4.5) |
| `Context::sendReply(rsp, to, tid)` (bỏ ở K5, `8e69e9b`) | `ctx.reply(rsp)`, nguồn gốc nằm trong mục của command (§4.3) |
| `PeerMonitor`, `PeerStatusMsg`, luồng subscribe, `missLimit` (bỏ ở K4, `32ed6e1`) | Module `platform/peermgmt`, `loadPeerMgmt`, `startHeartbeat`; hỏi danh sách online thay cho subscribe (ARCHITECTURE §4.11) |

Ngoài phạm vi tài liệu này:
- `node_management` có vòng quét `expiredProcessing` riêng, sẽ xem xét sau.
- **MQTT và oneM2M (`cmdline`, `mqttclient`, `restapi`)**: chưa đưa vào mô hình mới (§11); phần này đã bỏ khỏi dự án này.

## 9. Đánh đổi và các phương án đã loại

**Đánh đổi chấp nhận**
- Callback chạy lâu làm trễ mọi command trên cùng worker. Không tránh được trong mô hình một command chạy trên một thread. Giảm thiểu bằng luật §7, blocking pool, và tách worker theo nhóm việc nếu cần.
- Thread khác không đặt timer trực tiếp cho command được. Phải gửi event để command tự đặt.
- Command gắn cố định với một worker. Hiện tại cũng vậy.

**Đã loại**
- **Giữ thread timer riêng:** phát hiện timer đúng giờ hơn, nhưng `onTimeout` vẫn phải xếp hàng trên worker, nên không nhanh hơn mà lại đưa race trở lại.
- **`shared_ptr` hoặc `weak_ptr` cho command:** ít phải sửa hơn, nhưng destructor có thể chạy trên thread bất kỳ, và các thread vẫn tranh nhau giữa lúc `lock()` và lúc dùng. Vòng đời command vẫn rải rác.
- **Cờ `mDestroyed`:** chỉ bảo vệ các job nằm trước `DESTROY_JOB`. Job đến sau thì đọc cờ trên vùng nhớ đã giải phóng.
- **Mỗi command một thread:** không mở rộng được, và phải có lock khắp nơi.

## 10. Kế hoạch chuyển đổi

Mỗi bước build và chạy được độc lập, kiểm tra bằng `server`, app phía client và `SampleCommand`.

1. **Đã xong** (nhánh `feature/worker-event-step1`, commit code cuối `5ec2395`). **Hàng đợi sự kiện và vòng đời.** `Event` với `unique_ptr`, `std::deque` cùng `condition_variable`, `CmdId` và `WorkerManagement::create<T>()`, xử lý `CMD_STOP`, bỏ `destroy()` và `DESTROY_JOB`, thêm destructor ảo cho `IMessage`. Ở bước này timer cũ vẫn chạy tạm qua một adapter: timer cũ gọi `post` theo ID thay vì giữ `ICommand*`.
   Ghi chú thực tế của bước 1:
   - Adapter timer (thread timer cũ tick 500 ms, `EventType::CommandTimeout`) đã được thay bằng timer heap trong worker ở bước 2.
   - Làm thêm so với kế hoạch ban đầu: `StdThread`, `StdMutexLock` và `ICondition` portable nằm sau `IThread`/`ILock`.
   - Làm thêm: gỡ hẳn việc theo dõi transaction khỏi transport, xoá `IAction`. Vì vậy `TidTable` của bước 3 sẽ nằm **phía trên** transport.
   - Kiểm thử: `tests/stress_test.cpp` (10000 command, timer cùng message, chạy sạch với ASan/UBSan và TSan).
2. **Đã xong** (nhánh `feature/worker-event-step2`, commit `cff544a`). **Timer trong worker.** Heap theo `steady_clock`, `Context::startTimer/cancelTimer` gọi thẳng worker, `ICondition::waitUntil`. Đã bỏ `TimerManagement` và `ITimer`.
   Ghi chú thực tế của bước 2:
   - Huỷ timer là chính xác, và chỉ huỷ được timer của chính command gọi `cancelTimer`.
   - Có `kMaxTimerMs` (`2^40` ms). Timer đặt trong lúc đang bắn chỉ chạy ở vòng sau.
   - `TimerKind::ReplyTimeout` để sang bước 3.
3. **Đã xong** (nhánh `feature/worker-event-step3`). **Bảng TID và chuyển reply.** `TidTable` 64-bit, `sendRequest/sendReply`, `MessageRouter` định tuyến reply theo TID, factory cho request mới. Đã sửa lỗi 7, 8. Đã xoá `ConnectionManagement`.
   Giám sát peer (heartbeat) làm ở bước 6. TID ngẫu nhiên chỉ chặn đoán mò; reply không kiểm tra peer.
4. **Đã xong** (nhánh `feature/worker-event-step4`). **Blocking pool.** `BlockingPool`, `runBlocking`, `onJobResult`/`onJobTimeout`, `JobResult`/`JobError`, `WorkerConfig` đọc từ file ini, nhóm worker và `createIn`. Thứ tự dừng: pool trước worker.
   Ghi chú thực tế của bước 4:
   - Đúng một kết quả cho mỗi job: `mPendingJobs` được xoá trước callback, giống `mPendingTx` ở bước 3. Job của command đã dừng vẫn chạy xong, kết quả bị bỏ.
   - Không huỷ job đang chạy; khi dừng, job chưa chạy bị bỏ.
   - Chưa làm: giới hạn hàng đợi worker và thống kê (bước 5).
5. **Đã xong** (nhánh `feature/worker-event-step5`). **Giám sát, giới hạn hàng đợi và dừng hệ thống.** Ngưỡng hàng đợi, drop, cảnh báo, thống kê (§4.10). Đo thời gian callback và độ trễ timer. `onShutdown` cùng thứ tự dừng (§5.5).
   Ghi chú thực tế của bước 5:
   - Một ngưỡng chung cho mọi loại event; drop reply hay kết quả job vẫn cho đúng một kết quả (timeout).
   - Thread giám sát trong `WorkerManagement`, dừng đầu tiên khi `Shutdown()`.
   - `MessageRouter::Stop()` chỉ chặn gói ở `onReceive`; thread UDP dừng thật ở bước 7 (đã làm).
   - LLD: `docs/LLD-monitoring-shutdown-step5.md`; báo cáo: `docs/BAO-CAO-buoc5-monitoring-shutdown.md`.
6. **Đã xong** (nhánh `feature/worker-event-step6`). **Giám sát peer (heartbeat).** Heartbeat là một request có timeout dựng trên bước 3: `HeartbeatMsg` (`0x1001`/`0x2001`), `PeerMonitor` (`watch`/`unwatch`, `subscribe`, `info`, `lastSeen`), `HeartbeatCommand`. Bên nhận trả lời ngay trên thread nhận, không tạo command. Trạng thái đổi (Unknown/Online/Offline) thì mỗi subscriber nhận đúng một `PeerStatusMsg`.
   ⚠️ **Đã thay ngày 28/12/2026 (QĐ-071).** Heartbeat nay thuộc module `PeerMgmt` ([ARCHITECTURE.md](ARCHITECTURE.md) §4.11): `PeerMonitor` và luồng subscribe đã xóa, `HeartbeatCommand` dời sang `platform/command`, bản tin mang thêm `peer_id`, online khi còn heartbeat trong 3 chu kỳ. Mô tả ở bước này và các ghi chú dưới là code lúc đó.
   Ghi chú thực tế của bước 6:
   - Trạng thái chỉ do heartbeat quyết định; `lastSeen` (mọi gói nhận được) chỉ để tham khảo.
   - Gửi thất bại tính là một lần miss. Mỗi peer (kênh và địa chỉ) có tối đa một `HeartbeatCommand`.
   - `server` bật trả lời heartbeat; app phía client theo dõi `server` và log khi trạng thái đổi.
   - LLD: `docs/LLD-peer-monitor-step6.md`; báo cáo: `docs/BAO-CAO-buoc6-heartbeat.md`.
7. **Đã xong** (nhánh `feature/worker-event-step7`). **Viết lại transport (UDP, FIFO).** `IEndpoint`, `RxThread`, `UdpEndpoint`, `FifoEndpoint` (§4.7); `MessageRouter` dùng endpoint, bỏ 8 trampoline và giới hạn 8 kênh; `Close()` (mới) và `Reset()` đóng endpoint thật, `Stop()` chỉ chặn gói nhận và vẫn cho gửi.
   Ghi chú thực tế của bước 7:
   - `UdpEndpoint` không đặt `SO_REUSEADDR`: trên Linux cờ này cho hai socket UDP bind cùng cổng, và cổng bận phải làm `open` thất bại.
   - `server` và app phía client: dừng theo `Stop(); Shutdown(); Close();`; `openUdp` trả 0 thì log ERROR và thoát mã 1 (sau cùng thứ tự đó).
   - Một endpoint chỉ mở một lần. Huỷ endpoint (hay `MessageRouter::Reset()`) từ chính thread nhận của nó là không hợp lệ.
   - LLD: `docs/LLD-transport-step7.md`; báo cáo: `docs/BAO-CAO-buoc7-transport.md`.
   - Sửa sau hội đồng review `main..HEAD` (báo cáo: `docs/BAO-CAO-review-buoc3-7.md`): heartbeat coi mọi reply đúng TID là xong lượt (sai msgId là miss); `HeartbeatCommand` tự dừng khi không còn là monitor và báo `PeerMonitor` khi bị huỷ; `Close()`/`Reset()` trên thread nhận chỉ `Stop()`; FIFO chỉ một reader mỗi path, từ chối symlink và FIFO không phải 0600 của mình, giới hạn 4096 path học từ gói nhận; header bản tin khởi tạo bằng 0; `blocking_queue_limit = 0` là không giới hạn.
8. **Đã xong** (nhánh `feature/worker-ledger-step1`, QĐ-002; merge vào `main` ngày 2026-12-16, Lang duyệt). **Tách sổ giao dịch `TxLedger` khỏi `Worker` (nấc b1).** Tx chờ, job chờ, cấp `jobId`, mọi lời gọi `TidTable::allocAndInsert`/`erase` và `ISender::send` chuyển từ `Worker` sang `TxLedger` (§4.3.1); hành vi, `ICommand`, `Context` và định dạng trên dây không đổi. Các ghi chú bước 3, 4 ở trên (`mPendingTx`, `mPendingJobs`) tả code lúc đó. LLD: `docs/LLD-worker-ledger-step1.md`; đề xuất: `docs/DE-XUAT-KT-worker-layer.md`; báo cáo: `docs/BAO-CAO-buoc1-worker-ledger.md`, `docs/BAO-CAO-review-worker-ledger-step1.md`.

Các bản vá tạm trong `ICommand` và `worker.cpp` (cờ `mDestroyed`, `stopTimer()` trong `destroy()`, bỏ qua job của command đã huỷ) đã được gỡ ở bước 1.

**Kiểm thử cho từng bước**
- Unit test: thứ tự event, timer tới hạn đúng, huỷ timer, reply và timeout tới cùng lúc (đúng một kết quả), reply bị drop thì thành timeout, reply trùng lặp, sự kiện đến sau khi command đã `CMD_STOP`.
- Chạy `valgrind --leak-check=full` và ThreadSanitizer (`-fsanitize=thread`) với kịch bản tạo và huỷ hàng nghìn command có timer và request.

## 11. Các quyết định đã chốt

Chốt ngày 2026-12-11.

| # | Câu hỏi | Quyết định | Chi tiết |
|---|---|---|---|
| 1 | Chọn worker | Mặc định chọn worker ít command nhất, có thêm tuỳ chọn chọn theo nhóm worker | §4.9 |
| 2 | Giới hạn hàng đợi | Có ngưỡng (mặc định 10 000, cấu hình được). Vượt ngưỡng thì **drop mọi loại event như nhau** (cách A, không ưu tiên), có cảnh báo khi drop, có thống kê drop. An toàn vì worker là bên quyết định kết quả: reply hay kết quả bị drop thì biến thành timeout | §4.6, §4.10, §5.3 |
| 3 | Blocking pool | Cố định, mặc định 4 thread, cấu hình được. Không huỷ việc đang chạy. Mọi lời gọi chặn bắt buộc có timeout | §4.8 |
| 4 | MQTT và oneM2M | **Chưa đưa** vào mô hình mới (phần MQTT/oneM2M/REST đã bỏ khỏi dự án này) | §8 |
| 5 | Dừng hệ thống | Có `onShutdown(ctx)`, mặc định không làm gì. Được gửi bản tin nhưng không chờ reply | §4.5, §5.5 |
| 6 | Ghi log (chốt 2026-12-23, QĐ-038; cách ghi đổi cùng ngày, QĐ-039) | Giữ `LogPrint` kiểu `printf`; spdlog nằm sau `ILog`; có cấu hình bật/tắt. **Ghi qua một thread riêng của spdlog**, thay cho "ghi đồng bộ, không thêm thread" của QĐ-038. Hàng đợi 8192 dòng; đầy thì bỏ dòng mới và đếm, không chặn thread gọi [GIẢ ĐỊNH Quân, ghi trong QĐ-039]. `LogClose` chờ ghi hết hàng đợi. Chấp nhận mất dòng khi hàng đợi đầy, khi crash hoặc khi không gọi `LogClose` | §5.4, §5.5, §6, §7; ARCHITECTURE §4.8 |
| 7 | API công khai cho app ngoài (chốt 2026-12-30, QĐ-102; **chưa có trong code**) | API C bất đồng bộ ở `platform/api`, đúng một callback cho mỗi lời gọi được nhận, không thêm thread. Cổng UDP được mở ra ngoài `127.0.0.1` với danh sách IP bắt buộc; phải có xác thực trước khi nối phần cứng thật hoặc dùng kho firmware thật | §6, §7; ARCHITECTURE §4.9, §4.12 |
