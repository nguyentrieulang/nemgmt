# Đề xuất kiến trúc hệ thống: ba lớp worker / command / sổ giao dịch

| | |
|---|---|
| Mã | KT-20261215-01 |
| Người viết | Quân lập bản nháp theo hướng Lang nêu ngày 15/12/2026. Hội đồng (Tú, Dũng, Hưng, Long, Vân) đánh giá 15/12/2026, xem mục 7. Dũng sửa thân đề xuất (mục 0–6, 8, 9) theo mục 7 ngày 15/12/2026 (phiếu GV-20261215-09). Tú đã đọc lại 15/12/2026: đạt, sau khi sửa TB-1 và T-1..T-5 (mục 7). |
| Ngày | 15/12/2026 |
| Liên quan | Hướng của Lang sau `docs/BAO-CAO-review-layer-worker.md`. Code nền `main` tại `bae4a33`. Chưa có nhánh code. Câu hỏi Q-001 trong `00_quan-ly/CAN-PO-CHOT.md`. |
| Trạng thái | **đã duyệt nấc (b1)** — Lang (PO) 15/12/2026, Q-001, QĐ-002. Các nấc (b2), (b3), (c) không được duyệt. Chưa sửa `DESIGN` / `ARCHITECTURE` / code; làm theo mục 6.1 và 6.3. |

## 0. Hình để review

Xem các hình này trước. Chữ phía dưới để đối chiếu với code `bae4a33`.

Tên gọi trong bài:
- **Sổ giao dịch**: phần "đang chờ" của **một worker**: request đang chờ reply (tx) và việc chặn đang chờ kết quả (job). Không khóa, chỉ thread worker đụng. Hôm nay nằm trong class `Worker` (`worker.h:149-157`).
- **`TidTable`**: bảng định tuyến **toàn tiến trình**, có mutex, thread nhận đọc nó. Giữ nguyên chỗ và vai.
- **Framework khớp trước**: reply, reply-timeout, kết quả job, job-timeout đều được framework kiểm "còn chờ không" và xóa **trước** khi gọi bất kỳ `on*` nào của command. Đây là bất biến, mọi nấc đều giữ.

### Hình 1. Hiện tại — một class ôm hết

```mermaid
flowchart TB
  subgraph hop["Class Worker"]
    loop["Vòng lặp: lấy event, rồi timer đến hạn"]
    branch["Phân nhánh Start, Reply, JobResult, Message, loại timer"]
    tx["Sổ tx và job: gọi TidTable cấp TID, gọi ISender, giữ đang chờ, gỡ timer"]
    loop --> branch --> tx
  end
  cmd["Command: gọi ctx.sendRequest trong callback"]
  router["MessageRouter: encode và đưa byte đi"]
  cmd --> tx
  tx --> router
  router -->|"post event Reply"| loop
```

`Worker::run` lấy event (`worker.cpp:141-173`). `dispatch` phân nhánh (`worker.cpp:226-242`). `sendRequest` gọi `TidTable::allocAndInsert` rồi gọi gửi (`worker.cpp:492`, `498`). `dispatchReply` gỡ giao dịch rồi mới gọi command (`worker.cpp:328-340`).

### Hình 2. Đích nấc (b1) — sổ giao dịch thành class riêng, Worker gọi sổ

```mermaid
flowchart TB
  subgraph wt["Thread worker, không khóa"]
    W["Worker<br/>hàng đợi, vòng lặp<br/>bảng command, guarded, cờ đang dừng"]
    H["TimerHeap<br/>Worker sở hữu"]
    S["Sổ giao dịch<br/>tx đang chờ, job đang chờ"]
    C["Command của app<br/>onStart, onMessage, onTimeout<br/>onReplyTimeout, onJobResult, onJobTimeout"]
    X["Context<br/>chữ ký giữ nguyên"]
  end
  T[("TidTable<br/>toàn tiến trình, có mutex")]
  R["ISender<br/>hôm nay là MessageRouter"]
  P["BlockingPool"]
  W -->|"hỏi: khớp reply, khớp timeout, khớp job"| S
  S -->|"trả: khớp hay không, không gọi callback"| W
  W -->|"gọi callback onX"| C
  C -->|"sendRequest, sendReply, runBlocking"| X
  X -->|"chuyển tiếp"| W
  W -->|"kiểm thread, cờ dừng, rồi giao việc gửi"| S
  W -->|"báo command dừng, xóa hết khi dừng hệ thống"| S
  W -->|"sở hữu: chờ deadline, thu và take timer, timer User"| H
  S -->|"đặt và gỡ timer của giao dịch"| H
  S -->|"cấp TID, xóa TID"| T
  S -->|"send"| R
  W -->|"submit job"| P
  R -->|"thread nhận: find TID"| T
  R -->|"post Reply"| W
  P -->|"post JobResult"| W
```

Worker không còn giữ map giao dịch, không tự gọi `TidTable` hay `ISender`. Nhưng Worker **vẫn là bên gọi sổ** trước khi gọi command, nên vòng lặp vẫn nhận ra event Reply và timer ReplyTimeout. Timer vẫn nằm trong `TimerHeap` của Worker; sổ mượn heap để đặt và gỡ timer của giao dịch nó giữ.

### Hình 3. Đích nấc (b2) — thêm lớp điều phối của framework

```mermaid
flowchart TB
  subgraph wt2["Thread worker, không khóa"]
    W2["Worker<br/>hàng đợi, vòng lặp, TimerHeap"]
    D["Bộ điều phối<br/>class không ảo của framework<br/>bảng command, guarded"]
    S2["Sổ giao dịch"]
    C2["Command của app"]
  end
  W2 -->|"mọi event, mọi timer đã take"| D
  D -->|"khớp reply, timeout, job"| S2
  D -->|"gọi callback onX"| C2
```

Ở (b2) vòng lặp chỉ lấy event và timer rồi đưa hết cho bộ điều phối; vòng lặp không còn phân nhánh reply/timer. Phân nhánh không mất đi: nó chuyển sang bộ điều phối, vẫn trên thread worker, vẫn "framework khớp trước".

### Hình 4. Event đi vào command — framework khớp trước

```mermaid
flowchart TD
  subgraph fw["Framework: Worker và sổ giao dịch"]
    E["Event trong batch, hoặc timer đã take thành công"]
    K{"Loại"}
    MR{"Sổ: tid còn chờ và đúng command?"}
    MJ{"Sổ: job còn chờ và đúng command?"}
    MT{"Sổ: tid của timer còn chờ và đúng command?"}
    MJT{"Sổ: job của timer còn chờ và đúng command?"}
    DROP["Bỏ: trễ, trùng, sai command, hoặc orphan"]
    E --> K
    K -->|"Reply"| MR
    K -->|"JobResult"| MJ
    K -->|"Timer ReplyTimeout"| MT
    K -->|"Timer JobTimeout"| MJT
    MR -->|"không"| DROP
    MJ -->|"không"| DROP
    MT -->|"không"| DROP
    MJT -->|"không"| DROP
  end
  subgraph app["Command của app"]
    S["onStart"]
    M["onMessage"]
    MRp["onMessage với reply"]
    TO["onTimeout"]
    RT["onReplyTimeout"]
    JR["onJobResult"]
    JT["onJobTimeout"]
    G{"Trả CMD_STOP?"}
  end
  K -->|"Start: Worker tạo command"| S
  K -->|"Message"| M
  K -->|"Timer User"| TO
  MR -->|"có: sổ đã xóa tx, TID, timer"| MRp
  MJ -->|"có: sổ đã xóa job, timer"| JR
  MT -->|"có: sổ đã xóa tx, TID"| RT
  MJT -->|"có: sổ đã xóa job"| JT
  S --> G
  M --> G
  MRp --> G
  TO --> G
  RT --> G
  JR --> G
  JT --> G
  G -->|"có"| STOP["Worker dừng command, xem Hình 8"]
  G -->|"không"| KEEP["Giữ command"]
```

Trong mọi callback trên, command được gọi `ctx.sendRequest`, `ctx.sendReply`, `ctx.startTimer`, `ctx.runBlocking` như hôm nay. Command không thấy `Event` và không hỏi sổ.

### Hình 5. Gửi một request (b1)

```mermaid
sequenceDiagram
  participant Cmd as Command
  participant Ctx as Context
  participant W as Worker
  participant So as Sổ giao dịch
  participant T as TidTable
  participant R as ISender
  participant H as TimerHeap của Worker
  Cmd->>Ctx: sendRequest(req, to, timeoutMs)
  Ctx->>W: sendRequest(cmd, req, to, timeoutMs)
  W->>W: kiểm thread worker, kiểm req là request, lấy sender
  W->>So: gửi request, kèm cờ chờ reply bằng không đang dừng
  So->>T: allocAndInsert(owner)
  T-->>So: tid, hoặc 0 nếu bảng đầy
  alt tid bằng 0, bảng đầy
    So-->>W: 0, không send
  end
  So->>R: send(to, req đã gắn tid)
  Note over So,R: Reply về trong lúc send chỉ nằm trong hàng đợi, xử lý ở lượt sau
  alt send lỗi
    So->>T: erase(tid)
    So-->>W: 0
  else đang dừng hệ thống
    So->>T: erase(tid)
    So-->>W: tid, không chờ reply
  else bình thường
    So->>H: add ReplyTimeout(tid)
    So->>So: ghi tx chờ: tid, cmd, timerId
    So-->>W: tid
  end
  W-->>Ctx: tid
  Ctx-->>Cmd: tid
```

Thứ tự `allocAndInsert` → (tid = 0 thì trả 0, không send: `worker.cpp:493-496`) → `send` → (lỗi thì xóa TID; đang dừng thì xóa TID; không thì đặt timer và ghi chờ) giữ đúng `worker.cpp:492-509`.

### Hình 6. Reply quay về (b1)

```mermaid
sequenceDiagram
  participant RX as Thread nhận MessageRouter
  participant T as TidTable
  participant Q as Hàng đợi worker
  participant W as Worker
  participant So as Sổ giao dịch
  participant H as TimerHeap của Worker
  participant Cmd as Command
  RX->>T: find(tid)
  T-->>RX: owner, không xóa
  RX->>Q: deliverReply: post event Reply
  Note over Q: Hàng đợi đầy thì drop, reply-timeout sẽ cho kết quả
  W->>Q: lấy batch, event trước timer
  W->>So: khớp reply(tid, cmd)
  alt tid còn chờ và đúng command
    So->>So: xóa tx
    So->>T: erase(tid)
    So->>H: take(timerId)
    So-->>W: khớp
    W->>Cmd: onMessage(reply), bọc guarded
    Cmd-->>W: CMD_CONTINUE hoặc CMD_STOP
  else trễ, trùng, hoặc sai command
    So-->>W: không khớp
    W->>W: bỏ, bản tin tự giải phóng
  end
```

Sổ xóa "đang chờ" trước khi trả về, nên reply thứ hai và timeout đến sau đều bị bỏ. Một request cho đúng một kết quả.

### Hình 7. Reply-timeout (b1)

```mermaid
sequenceDiagram
  participant W as Worker
  participant H as TimerHeap của Worker
  participant So as Sổ giao dịch
  participant T as TidTable
  participant Cmd as Command
  W->>H: collectExpired(now), sau khi xử lý hết batch
  loop từng timer đến hạn
    W->>H: take(timerId)
    alt take trả false
      W->>W: bỏ, đã hủy hoặc reply đã khớp trong lượt này
    else ReplyTimeout
      W->>So: khớp timeout(tid, cmd)
      alt tid còn chờ và đúng command
        So->>So: xóa tx
        So->>T: erase(tid)
        So-->>W: khớp
        W->>Cmd: onReplyTimeout(tid), bọc guarded
      else không còn, hoặc sai command
        So-->>W: không khớp
        W->>W: log orphan, bỏ
      end
    end
  end
```

Timer **không** đi qua hàng đợi. `take()` là trọng tài duy nhất giữa reply và timeout cùng lượt. JobTimeout đi đúng đường này với "khớp job-timeout".

### Hình 8. Command dừng khi còn giao dịch chờ, và dừng hệ thống (b1)

```mermaid
flowchart TD
  A["Callback trả CMD_STOP hoặc ném exception"] --> B["Worker: TimerHeap.cancelAll(cmd)"]
  B --> C["Sổ: báo command dừng(cmd)"]
  C --> C1["Xóa mọi tx của cmd, TidTable.erase từng tid"]
  C --> C2["Xóa mọi job của cmd, job vẫn chạy, kết quả về sau bị bỏ"]
  C1 --> D["Worker: xóa command khỏi bảng, giảm tải"]
  C2 --> D
  S0["Dừng hệ thống: Worker đặt cờ đang dừng"] --> S1["onShutdown từng command, sendRequest gửi không chờ"]
  S1 --> S2["Bỏ event còn trong hàng đợi"]
  S2 --> S3["Sổ: xóa hết, TidTable.erase mọi tid còn chờ"]
  S3 --> S4["Worker: làm mới TimerHeap, hủy mọi command"]
```

Sổ không gọi callback trong lúc duyệt map. Mọi `on*` do Worker gọi, sau khi sổ đã trả về.

## 1. Bối cảnh

Lang muốn kiến trúc nhìn thành ba lớp:

1. **Worker** thực thi command dựa trên event.
2. **Command** thực thi dựa trên đầu vào event. Event có message thì xử lý message.
3. Trong xử lý message, command có thể **gửi message** và **send reply**.

Nói thẳng về khoảng cách thật: điểm (2) và (3) **đã đúng** trên code hôm nay. Command nhận event qua các `on*` (`ICommand.h:19-44`) và gửi trong callback qua `Context` (`SampleRequestCommand.cpp:12`, `HeartbeatCommand.cpp:45`). Khoảng cách nằm ở điểm (1) và ở chỗ class `Worker` vừa là vòng lặp vừa ôm sổ giao dịch: người đọc `worker.cpp` thấy cùng một class lấy event, phân loại event, gọi `TidTable` cấp TID, gọi `ISender`, giữ tx và job đang chờ, dọn chúng khi command dừng.

Hiện trạng đã kiểm trên `bae4a33`:

| Việc | Đang nằm ở | Chỗ |
|---|---|---|
| Vòng lặp: lấy batch, event trước, timer sau | `Worker::run` | `platform/worker/worker.cpp:141-173` (`170-172`) |
| Dừng trong vòng lặp: `onShutdown`, bỏ event, hủy command | `Worker::run` | `worker.cpp:174-186` |
| Đặt cờ đang dừng, gọi `onShutdown` | `Worker::shutdownCommands` | `worker.cpp:189-202` (`mShuttingDown = true` ở `190`) |
| Xóa mọi tx (kèm `TidTable::erase`), mọi job, làm mới heap, hủy command | `Worker::destroyAllCommands` | `worker.cpp:210-224` |
| Phân nhánh Start / Reply / JobResult / Message | `Worker::dispatch` | `worker.cpp:226-242` |
| Gọi `onStart` / `onMessage` | `Worker::invoke` | `worker.cpp:311-326` |
| Reply: kiểm còn chờ và đúng command, xóa tx, `take` timer, rồi mới `onMessage` | `Worker::dispatchReply` | `worker.cpp:328-340` (kiểm command ở `330`) |
| JobResult: như trên với job, rồi `onJobResult` | `Worker::dispatchJobResult` | `worker.cpp:342-354` |
| Timer đến hạn: `take()` rồi rẽ ba nhánh | `Worker::dispatchTimers` | `worker.cpp:356-406` (`take` ở `361`) |
| — nhánh ReplyTimeout: còn chờ thì xóa tx, `onReplyTimeout`, không thì log orphan | `dispatchTimers` | `worker.cpp:369-382` |
| — nhánh JobTimeout: như trên với job, `onJobTimeout` | `dispatchTimers` | `worker.cpp:383-396` |
| — nhánh User: `onTimeout` | `dispatchTimers` | `worker.cpp:397-404` |
| Xóa một tx (luôn gọi `TidTable::erase`) / một job | `Worker::eraseTx` / `eraseJob` | `worker.cpp:408-422` / `424-434` |
| Command dừng: hủy timer, xóa tx (kèm `TidTable::erase`) và job của nó, xóa command | `Worker::stopCommand` | `worker.cpp:436-453` |
| Gửi request: kiểm thread, kiểm loại, lấy sender, `TidTable::allocAndInsert` cấp TID, `send`, nếu đang dừng thì xóa TID, không thì đặt ReplyTimeout và ghi tx | `Worker::sendRequest` | `worker.cpp:472-511` (`492`, `498`, `502-505`, `506-509`) |
| Send reply: kiểm thread, kiểm loại, gắn tid, `send` | `Worker::sendReply` | `worker.cpp:513-531` |
| Việc chặn: cấp jobId, submit pool, đặt JobTimeout, ghi job | `Worker::runBlocking` | `worker.cpp:533-574` (`547`, `565`, `569-572`) |
| Thành viên tx, job, cờ dừng | `class Worker` | `worker.h:146-159` |
| Kiểm thread bằng biến thread-local | `tCurrentWorker` | `worker.cpp:16` |
| `post()` của app từ chối Start / Reply / JobResult | `WorkerManagement::post` | `worker.cpp:799-801` |
| Hàng đợi đầy thì drop mọi loại event như nhau | `Worker::post` | `worker.cpp:72-88` |
| `Context` chỉ chuyển tiếp sang `Worker` | `Context` | `platform/worker/Context.cpp:14-34` |
| Thread nhận: `TidTable::find` rồi `deliverReply`, không gọi command, không xóa TID | `MessageRouter` | `platform/messaging/MessageRouter.cpp:268-270` |
| Bảng định tuyến toàn tiến trình, có mutex; ghi chú "erase() chỉ gọi từ worker.cpp" | `TidTable` | `platform/worker/TidTable.h:9-10` |
| Timer một worker, không khóa; ba loại User / ReplyTimeout / JobTimeout | `TimerHeap` | `platform/worker/TimerHeap.h:12-16` |

Ghi chú: TID do `TidTable::allocAndInsert` cấp (`worker.cpp:492`); Worker chỉ gọi.

`docs/DESIGN-worker-event.md` §4.6 ghi "Worker là bên quyết định", §5.3 tả đường khớp reply/timeout, §4.8 tả `mPendingJobs`, §6 ghi `mPendingTx` thuộc thread worker. `docs/ARCHITECTURE.md` vẫn mô tả kiến trúc cũ hơn (commit `9bbbcaf`).

Include hiện đã cắt một phần: `worker.h` không include `messaging` hay `transport`. `MessageRouter` là chỗ ghép duy nhất.

## 2. Vì sao đây là thay đổi kiến trúc mức hệ thống

- [x] Ranh giới module/lớp hoặc phụ thuộc giữa các module `platform/*` — tách lớp bên trong `platform/worker`; không đổi include giữa các module
- [ ] Mô hình luồng/đồng thời — mọi nấc khuyến nghị giữ nguyên: cùng thread worker, timer không qua hàng đợi, luật callback giữ
- [ ] Mô hình tiến trình
- [ ] Cơ chế transport/IPC/messaging — `ISender`, `MessageRouter`, `TidTable`, UDP/FIFO giữ nguyên; chỉ đổi chỗ gọi `ISender` bên trong `platform/worker`
- [ ] Định dạng bản tin trên dây và giao thức — không đổi header 12 byte, MsgID, TID
- [x] Thêm/bỏ/tách thành phần hoặc thư viện — tách sổ giao dịch khỏi class `Worker` (b1); thêm bộ điều phối (b2)
- [ ] Cấu trúc build — file mới trong `platform/worker/` được `SOURCES := $(wildcard ...)` của `platform/worker/Makefile` và `tests/Makefile` tự gom; không đổi `SUBDIRS`
- [x] Quyết định thiết kế đã ghi trong `docs/DESIGN-*.md` — §4.3, §4.6, §4.8, §5.3, §5.4, §6
- [x] Nấc (b3) còn là đổi API công khai không tương thích (`ICommand`, G2b)

## 3. Các phương án (theo nấc)

Bất biến mọi nấc (trừ (b3), (c)) đều giữ:
1. Khớp reply, reply-timeout, kết quả job, job-timeout là việc của framework, chạy trên thread worker, **trước** mọi `on*`.
2. `ICommand` và chữ ký public của `Context` không đổi.
3. Timer không đi qua hàng đợi; `take()` là trọng tài; event trước timer trong một lượt.
4. Thứ tự `allocAndInsert` → (tid = 0 thì trả 0, không gửi) → `send` → (gửi lỗi thì xóa TID trả 0; đang dừng thì xóa TID; không thì đặt timer và ghi chờ) (`worker.cpp:492-509`).
5. `TidTable` giữ nguyên chỗ, vai và mutex.
6. Khớp = kiểm **còn chờ và đúng command** (`worker.cpp:330`, `371`, `385`; với JobResult `344`), rồi xóa tx/job, xóa TID, gỡ timer **trước** callback.
7. Job: submit pool **trước**; đặt JobTimeout và ghi job chờ **chỉ sau khi** submit thành công (`worker.cpp:563-572`).
8. Dọn đủ khi command dừng hoặc dừng hệ thống, không rò TID trong `TidTable`. Khi dừng hệ thống, sổ xóa hết **trước** khi Worker làm mới heap: heap mới đánh timerId lại từ 1 (`TimerHeap.h:78`, `worker.cpp:216`), nên timerId cũ còn trong sổ sẽ trỏ nhầm timer mới.
9. `WorkerManagement::post` của app vẫn từ chối Start / Reply / JobResult (`worker.cpp:799-801`).
10. Kiểm thread (`tCurrentWorker`) và cờ `mShuttingDown` nằm ở Worker. Sổ không gọi callback, chỉ trả giá trị.

Mục 6.1 bước 5 dùng mười bất biến này làm cổng review.

| Nấc | Mô tả | Ưu | Nhược / rủi ro |
|---|---|---|---|
| (a) Giữ nguyên | `Worker` tiếp tục ôm vòng lặp, sổ tx/job, gọi `TidTable` và `ISender` | Không đụng hành vi đang chạy | Class vẫn trộn. Khó bảo trì như Lang nhận xét |
| (b1) Tách sổ giao dịch | Sổ tx + job thành class riêng trong `platform/worker/`. `Worker` sở hữu sổ và là bên gọi sổ trước callback. Sổ gọi `TidTable` và `ISender`, mượn `TimerHeap` của Worker | Lấy hết map, `TidTable`, `ISender` ra khỏi class vòng lặp. Sổ test được không cần thread. Lưới test hiện có đủ để bắt hồi quy. Hưng ước 1–1,5 ngày, 4 commit | Vòng lặp **vẫn** phân nhánh Reply/JobResult và loại timer để hỏi sổ |
| (b2) (b1) + bộ điều phối | Thêm class không ảo của framework (tên LLD chốt) giữ bảng command, `guarded`, và việc hỏi sổ rồi gọi `on*`. Worker chỉ còn hàng đợi, thread, heap, thống kê | Vòng lặp không còn nhận ra reply/timer. Ba lớp hiện rõ nhất mà không đổi API | Phân nhánh chỉ chuyển chỗ. `guarded` dính thống kê callback chậm và `Context(Worker&, id)`, `subLoad` dính chọn worker: phải tách cẩn thận. Cần thêm test (monitor, callback chậm). Lợi ích chủ yếu là dễ đọc |
| (b3) Command tự nhận event thô | Command nhận `Event` (hoặc `onEvent`) và tự hỏi sổ còn chờ không | Khớp nguyên văn điểm (1) nhất | **Đổi API `ICommand` (G2b)**: command viết thẳng từ `ICommand` sẽ nhận cả reply lẫn timeout; trách nhiệm "đúng một kết quả" chuyển sang người viết app; `Event` lộ ra loại Reply/JobResult mà `post()` đang chặn (`worker.cpp:800-801`); phải sửa `HeartbeatCommand`, `SampleRequestCommand`, app `server/`, `m2m/`. Không khuyến nghị |
| (c) Đưa gửi sang thread khác | Worker không gọi gửi đồng bộ trong callback | Callback không chờ `send` | Phá luật thread. Hội đồng đã nêu race, reply bị bỏ rồi timeout nổ, dùng bản tin sau khi hủy, kẹt `stop` (`docs/BAO-CAO-review-layer-worker.md`). **Loại** |

### 3.1 Mức đạt hướng Lang của từng nấc

| Nấc | (1) Worker thực thi command theo event | (2) Command xử lý theo event | (3) Command gửi / reply trong xử lý |
|---|---|---|---|
| (a) | Có, nhưng class Worker ôm cả sổ | Đã đạt hôm nay | Đã đạt hôm nay |
| (b1) | Một phần: Worker không còn giữ map, không gọi `TidTable`/`ISender`. **Vòng lặp vẫn nhận ra Reply và ReplyTimeout** để hỏi sổ | Giữ | Giữ; phần thực hiện gửi nằm ở sổ |
| (b2) | Đạt ở mức class: **vòng lặp không nhận ra reply/timer**, chỉ giao cho bộ điều phối | Giữ | Giữ |
| (b3) | Đạt nguyên văn: command thấy event thô | Command tự phân nhánh | Giữ, nhưng command tự lo "đúng một kết quả" |

## 4. Khuyến nghị

**Dũng khuyến nghị (b1)**, sổ gồm cả tx và job. Không làm (b3). Loại (c).

Về (b2): Dũng **cùng hướng với Quân** ("b1 trước, b2 xét sau"), nói rõ thêm một điểm: (b2) **không tự động là bước tiếp**. Lợi ích của (b2) chỉ là vòng lặp không còn phân nhánh; logic không bớt đi. Chỉ nên làm (b2) nếu Lang xem xong (b1) mà thấy điểm (1) chưa đủ, và khi Vân đã bổ sung test ở mục 5.2. (b2) vẫn là thay đổi kiến trúc mức hệ thống, cần Lang duyệt riêng.

Lý do chọn (b1):
- Lấy ra khỏi class vòng lặp đúng phần làm nó khó đọc: hai cặp map, mọi lời gọi `TidTable`, mọi lời gọi `ISender`, ba chỗ dọn dẹp.
- Giữ trọn các bất biến ở mục 3; không đổi API; không đổi thread.
- Sổ là class đơn luồng, không callback, test đơn vị được mà không cần dựng worker.
- (b2) xây được trên (b1) mà không phải sửa sổ.

### 4.1 Ba lớp ở nấc (b1)

Hình 2 ở mục 0 là bản vẽ.

**Worker.** Một thread, một hàng đợi, một `TimerHeap`, bảng command. Việc:
- lấy batch event, xử lý event trước, timer sau;
- với Start: tạo command; với Message: gọi `onMessage`;
- với Reply, JobResult, timer ReplyTimeout, timer JobTimeout: **hỏi sổ** trước; sổ trả "khớp" thì mới gọi `on*` tương ứng;
- với timer User: `onTimeout`;
- command trả `CMD_STOP` thì dừng command (Hình 8);
- giữ kiểm thread (`tCurrentWorker`), kiểm loại bản tin, cờ đang dừng, `guarded`, thống kê, `BlockingPool`.

Worker không còn giữ `mPendingTx`, `mTxByCmd`, `mPendingJobs`, `mJobsByCmd`, `mNextJobId`; không tự gọi `TidTable` hay `ISender`.

**Command.** Không đổi. Nhận các `on*` như bảng:

| Event | Command nhận | Ai khớp trước |
|---|---|---|
| Start | `onStart` (message khởi tạo nếu có) | — |
| Message | `onMessage` | — |
| Reply đã khớp | `onMessage` | Worker hỏi sổ |
| Timer User | `onTimeout` | `take()` |
| Timer ReplyTimeout | `onReplyTimeout` | `take()`, rồi Worker hỏi sổ |
| JobResult | `onJobResult` | Worker hỏi sổ |
| Timer JobTimeout | `onJobTimeout` | `take()`, rồi Worker hỏi sổ |
| Dừng hệ thống | `onShutdown` | — |

Trong callback command gọi `ctx.sendRequest` / `ctx.sendReply` / `ctx.runBlocking`. Command không thấy `Event` (`Event` không lộ ra API command).

**Sổ giao dịch.** Class đơn luồng của từng worker, trong `platform/worker/` (tên class LLD chốt). Việc:
- giữ tx chờ (`tid → cmd, timerId`, kèm chỉ mục theo cmd) và job chờ (`jobId → cmd, timerId`, kèm chỉ mục theo cmd), cấp jobId;
- gọi `TidTable::allocAndInsert` / `erase`;
- gọi `ISender::send` cho request và reply. Sender lấy bằng `WorkerManagement::GetSender()` **mỗi lần gửi**, như hôm nay (`worker.cpp:482`, `524`); sổ **không cache** sender, vì `MessageRouter::Close` gọi `SetSender(nullptr)` (`MessageRouter.cpp:115`). Ai gọi `GetSender()` (Worker rồi truyền vào, hay sổ tự gọi) LLD chốt;
- đặt / gỡ timer ReplyTimeout và JobTimeout trên `TimerHeap` mượn của Worker;
- trả kết quả khớp cho Worker; **không bao giờ gọi callback của command**.

### 4.2 Phạm vi sổ: tx và job

Chốt: **sổ gồm cả tx và job.** Lý do:
- Hai cơ chế giống hệt: map chờ + chỉ mục theo cmd + một timer riêng + "xóa trước callback" (`worker.cpp:328-340` so với `342-354`; `369-382` so với `383-396`).
- Cùng chỗ dọn: `stopCommand` (`436-453`) và `destroyAllCommands` (`210-216`) dọn cả hai. Tách một nửa thì hai cơ chế giống nhau nằm ở hai lớp, và chỗ dọn vẫn phải biết cả hai.
- Bất biến J1 (`worker.h:152-153`) chuyển nguyên vào sổ.

Khác biệt cần giữ: job không có `TidTable`; job được submit lên pool **trước** khi đặt timer (`worker.cpp:563-572`). Việc submit pool ở lại Worker (Worker có `mPool`); sổ cấp jobId trước khi submit và ghi job chờ sau khi submit thành công. LLD chốt chi tiết.

### 4.3 Sổ giao dịch khác `TidTable`

| | Sổ giao dịch | `TidTable` |
|---|---|---|
| Phạm vi | Một worker | Toàn tiến trình |
| Ai đụng | Chỉ thread worker | Thread nhận (`find`) và mọi worker (`allocAndInsert`, `erase`) |
| Khóa | Không | Mutex riêng (`TidTable.h:9`) |
| Vai | **Quyết định** kết quả: còn chờ hay không | **Chỉ định tuyến**: reply về worker nào |
| Sau (b1) | Class mới, tách từ `Worker` | Giữ nguyên chỗ, vai, API |

Sổ là bên duy nhất gọi `TidTable::erase` sau (b1). Ghi chú `TidTable.h:10` ("erase() is only called from worker.cpp") phải sửa theo tên file sổ; LLD ghi.

### 4.4 Giao diện Worker ↔ sổ (mức đề xuất)

Tên việc, chưa phải chữ ký C++. LLD chốt chữ ký. Hai ràng buộc chung:
- Sổ **trả giá trị** (khớp hay không, tid, jobId), không trả iterator hay tham chiếu vào map của sổ: callback chạy sau đó có thể gọi `sendRequest` / `runBlocking` làm sổ ghi map.
- Sender lấy mới mỗi lần gửi, không cache (mục 4.1).

| Việc | Ai gọi | Sổ làm | Ghi chú |
|---|---|---|---|
| Gửi request | Worker (từ `Context::sendRequest`), sau khi đã kiểm thread và loại bản tin | `allocAndInsert` → tid = 0 (bảng đầy) thì trả 0, không send (`worker.cpp:493-496`) → `send` → lỗi thì xóa TID trả 0; "không chờ reply" thì xóa TID trả tid; còn lại đặt ReplyTimeout, ghi tx, trả tid | Worker truyền "có chờ reply" = `!mShuttingDown`. Sổ không giữ cờ dừng |
| Gửi reply | Worker (từ `Context::sendReply`), sau khi đã kiểm thread và loại | gắn tid, `send` | Không có trạng thái; đặt ở sổ để mọi lời gọi `ISender` của worker nằm một chỗ |
| Cấp jobId / ghi job chờ | Worker (từ `Context::runBlocking`), quanh việc submit pool | cấp jobId ≠ 0; sau submit thành công: đặt JobTimeout, ghi job | Submit pool ở Worker |
| Khớp reply | Worker khi gặp event Reply | còn chờ và đúng cmd thì xóa tx, `TidTable::erase`, `take(timerId)`, trả "khớp" | Không khớp thì trả "không". Trả giá trị, không trả tham chiếu vào map |
| Khớp kết quả job | Worker khi gặp event JobResult | như trên với job, không có `TidTable` | |
| Khớp reply-timeout | Worker, sau khi `take()` timer ReplyTimeout thành công | còn chờ và đúng cmd thì xóa tx, `TidTable::erase`, trả "khớp" | Không khớp: Worker log orphan như `worker.cpp:372` |
| Khớp job-timeout | Worker, sau `take()` timer JobTimeout | như trên với job | |
| Command dừng | Worker trong việc dừng command, sau `cancelAll(cmd)` | xóa mọi tx của cmd (kèm `TidTable::erase`) và mọi job của cmd | Không gọi callback |
| Dừng hệ thống | Worker trong `destroyAllCommands`, trước khi làm mới heap | `TidTable::erase` mọi tid còn chờ, xóa hết tx và job | |
| Cờ đang dừng | Worker giữ (`mShuttingDown`) | Không giữ | `startTimer`, `runBlocking`, `create` cũng dùng cờ này |
| Kiểm thread | Worker giữ (`tCurrentWorker`) | Không kiểm | Sổ chỉ được gọi từ Worker |
| `TimerHeap` | **Worker sở hữu** (cần cho `nextDeadline`, `collectExpired`, timer User, `cancelAll`) | Mượn tham chiếu, chỉ `add` ReplyTimeout/JobTimeout và `take` timer của giao dịch nó giữ | `mTimers = TimerHeap()` (`worker.cpp:216`) là gán vào cùng object nên tham chiếu vẫn đúng. Phương án khác: sổ không chạm heap, trả timerId cho Worker; Dũng không chọn vì thứ tự gửi bị chia ở hai nơi. LLD chốt |

### 4.5 Luồng request và reply

Hình 5, 6, 7 ở mục 0.

Callback vẫn chạy trên thread worker. `sendRequest` vẫn từ chối khi gọi từ thread khác (`worker.cpp:474-477`, phần kiểm ở lại Worker). Sổ không khóa vì chỉ một thread đụng.

Thứ tự giữ để khỏi mất đúng một kết quả: TID có trong `TidTable` trước lúc gửi; tx chờ được ghi trước khi callback gửi trả về; reply tới trong lúc gửi (kể cả loopback đồng bộ `ISender.h:8`) chỉ nằm trong hàng đợi và được xử lý ở lượt sau. Hàng đợi đầy làm rơi Reply hay JobResult thì timer vẫn nổ vì timer không qua hàng đợi (DESIGN §11 mục 2).

### 4.6 Cái chuyển chỗ, cái giữ chỗ (b1)

| Việc | Sau khi duyệt (b1) |
|---|---|
| `Worker::run`, hàng đợi, giới hạn hàng đợi, chọn worker, monitor, `guarded` | Ở lại `Worker` |
| `TimerHeap`, `dispatchTimers` (thu và `take` timer) | Ở lại `Worker`; nhánh ReplyTimeout/JobTimeout gọi sổ |
| `dispatchReply`, `dispatchJobResult` | Ở lại `Worker`, phần kiểm/xóa giao (khớp) sang sổ |
| `mPendingTx`, `mTxByCmd`, `mPendingJobs`, `mJobsByCmd`, `mNextJobId`, `eraseTx`, `eraseJob` | Sang sổ |
| Phần sau kiểm của `sendRequest`, `sendReply`; phần ghi job của `runBlocking` | Sang sổ |
| `stopCommand`, `destroyAllCommands` | Ở lại `Worker`, phần tx/job gọi sổ |
| `mShuttingDown`, `tCurrentWorker`, submit pool | Ở lại `Worker` |
| `ICommand`, chữ ký `Context` | Không đổi. `Context.cpp` vẫn gọi `Worker` |
| `ISender`, `MessageRouter`, `TidTable` | Không đổi |
| MQTT/oneM2M | Ngoài phạm vi (phần này đã bỏ khỏi dự án này) |

## 5. Ảnh hưởng

- **File sẽ đụng (b1)**, khi được duyệt và có LLD: `platform/worker/worker.h`, `worker.cpp`, thêm một cặp `.h/.cpp` sổ trong `platform/worker/` (tên LLD chốt), sửa ghi chú `TidTable.h:10`. Không đụng `Context.h`, `Context.cpp` (trừ khi LLD thấy cần), `ICommand.h`, `messaging/`, `transport/`, app.
- **(b2)** đụng thêm: class bộ điều phối mới; phần `guarded`, bảng command, `subLoad` của `Worker`.
- **API công khai:** (b1), (b2) giữ `ICommand`, `Context`, `WorkerManagement`, `ISender`. (b3) đổi `ICommand` (G2b).
- **Hành vi:** giữ đúng một kết quả cho request và job; event trước timer; thứ tự dừng `MessageRouter::Stop()` → `WorkerManagement::Shutdown()` → `MessageRouter::Close()`; `onShutdown` gửi không chờ reply; drop mọi loại event như nhau.
- **Hiệu năng:** thêm một lời gọi hàm không ảo mỗi giao dịch; không thêm khóa, không thêm thread.
- **Bảo mật:** F17 (reply không kiểm nguồn) giữ nguyên. Không nới cửa sổ đoán TID; `TidTable` không đổi.
- **Tài liệu sau khi Lang duyệt:** xem mục 6.3.

### 5.1 Kế hoạch test — lưới có sẵn

Chưa chạy trong đợt này. Lưới hiện có (tên test, đã kiểm có trong `tests/` tại `bae4a33`):
- `tests/worker_tx_test.cpp`: `send_request_off_thread_returns_zero`, `send_request_rejects_non_request`, `send_request_without_sender_returns_zero`, `send_failure_erases_tid_immediately`, `no_reply_calls_onReplyTimeout_once`, `default_onReplyTimeout_stops_command`, `duplicate_reply_is_dropped`, `late_reply_after_timeout_is_dropped`, `reply_wins_over_expired_timeout_same_turn`, `post_rejects_reply_and_null_deliver`, `shutdown_erases_pending_tids`, `reply_with_wrong_random_part_dropped`, `stop_with_pending_request_cleans_up`, `cancelTimer_cannot_cancel_reply_timeout`, `independent_requests_resolve_independently`, `exception_in_onReplyTimeout_cleans_up`.
- `tests/worker_job_test.cpp`: `job_result_delivered_once_on_worker_thread`, `slow_job_times_out_then_result_dropped`, `result_and_timeout_same_turn_result_wins`, `stop_command_with_running_job_drops_result`, `cancelTimer_cannot_cancel_job_timeout`, `runBlocking_pool_full_returns_zero`, `post_rejects_job_result_event`, `shutdown_waits_running_job_and_drops_queued`, `job_ids_are_per_worker_and_nonzero` và các test khác trong file.
- `tests/worker_limits_test.cpp`: `dropped_reply_becomes_reply_timeout`, `dropped_job_result_becomes_job_timeout` (hàng đợi đầy mà timer vẫn nổ — đã có).
- `tests/worker_shutdown_test.cpp`: `on_shutdown_can_send_request_without_waiting`, `pending_request_at_shutdown_no_reply_timeout`, `on_shutdown_timer_and_job_return_zero`.
- `tests/worker_timer_test.cpp` (thứ tự event trước timer, hủy chính xác), `tests/tid_table_test.cpp`, `tests/timer_heap_test.cpp`, `tests/router_test.cpp`, `tests/stress_test.cpp`.

### 5.2 Test còn thiếu (Vân viết trước bước tách)

| Test | Kiểm gì | Ghi chú |
|---|---|---|
| Reply đúng tid nhưng sai command | `deliverReply` với ref cùng worker nhưng id command khác: bị bỏ, command thật vẫn nhận reply đúng sau đó | Phủ nhánh kiểm command `worker.cpp:330`. Chưa thấy test nào gửi ref sai id |
| Stop khi cùng command có cả tx và job chờ | Command trả `CMD_STOP`: `TidTable::find` không thấy tid, không `onReplyTimeout`, không `onJobTimeout`, kết quả job về sau bị bỏ | Hôm nay chỉ có test riêng tx (`stop_with_pending_request_cleans_up`) và riêng job (`stop_command_with_running_job_drops_result`) |
| Shutdown khi cùng command có cả tx và job chờ | Sau `Shutdown()`: `TidTable::size()` về như trước, không callback nào sau `onShutdown` | |
| Test đơn vị của sổ | Không dựng worker: khớp reply một lần; khớp timeout sau reply trả "không"; command dừng xóa đủ TID; dừng hệ thống xóa hết; gửi lỗi xóa TID; "không chờ reply" xóa TID | Viết cùng commit thêm sổ. Test của class mới, không "fail trên code cũ" được |
| Kiểm cấu trúc thay cho test "worker không gọi `ISender`" | Lời gọi `->send(` và `TidTable::erase` / `allocAndInsert` chỉ còn trong file sổ, không còn trong phương thức `Worker::`; `worker.h` không còn `mPendingTx`, `mPendingJobs` | Kiểm bằng grep, không phải test hành vi. LLD chốt chạy ở đâu (mục trong báo cáo bước hoặc đích trong `tests/Makefile`) |

Ba test hành vi đầu là test hồi quy: chúng **qua** trên code cũ và phải tiếp tục qua sau khi tách. Đó là chủ đích (bước tách không đổi hành vi).

**Đường cơ sở:** trước commit đầu tiên của bước tách, Vân chạy `make -C tests test`, `asan`, `tsan` (5/5) trên `bae4a33` và ghi số test. `[CẦN XÁC NHẬN: số test và kết quả test/asan/tsan trên bae4a33 — chưa chạy trong đợt này]`.

## 6. Kế hoạch chuyển đổi

Chỉ chạy sau khi: Tú đọc lại bản sửa này, Lang chọn nấc ở Q-001, Lan viết LLD và Dũng duyệt. Nhánh `feature/worker-ledger-step1` (Quân đặt tên cuối). Mỗi commit build được và `make -C tests test` qua.

### 6.1 Nấc (b1)

0. **Đường cơ sở và test thiếu** (Vân): chạy đường cơ sở; commit các test mục 5.2 (trừ test đơn vị sổ và kiểm cấu trúc). Test qua trên code cũ.
1. **Thêm class sổ, chưa dùng** (Hưng): sổ tx + job, kèm test đơn vị. Worker chưa đổi.
2. **Chuyển tx**: `sendRequest`, `sendReply`, `dispatchReply`, nhánh ReplyTimeout, `eraseTx` dùng sổ. Xóa `mPendingTx`, `mTxByCmd` khỏi `Worker`. `stopCommand` / `destroyAllCommands` gọi sổ cho phần tx.
3. **Chuyển job**: `runBlocking` (phần cấp jobId, ghi job), `dispatchJobResult`, nhánh JobTimeout, `eraseJob`. Xóa `mPendingJobs`, `mJobsByCmd`, `mNextJobId`.
4. **Dọn và kiểm cấu trúc**: gom phần dọn còn lại; sửa ghi chú `TidTable.h:10`; chạy kiểm cấu trúc mục 5.2.
5. **Kiểm thử** (Vân): `test` → `asan` → `tsan` 5/5 → `apps-check`; báo cáo bước. **Review** (Tú, Dũng): đối chiếu các bất biến mục 3 (1–10).

Sau bước 5, (b1) là một kết quả đứng riêng. **Dũng: (b2) không tự động là bước tiếp sau (b1)**; chỉ mở khi Lang chọn (mục 6.2).

Commit 1–4 theo ước tính của Hưng (1–1,5 ngày).

### 6.2 Nấc (b2) — chỉ khi Lang chọn

Sau khi (b1) đã merge. Đề xuất bổ sung nêu rõ bộ điều phối (chủ sở hữu bảng command, `guarded`, `subLoad`, thống kê callback chậm); LLD riêng; Vân thêm test cho monitor và callback chậm trước. Không làm chung nhánh với (b1).

### 6.3 Tài liệu sửa sau khi Lang duyệt

`docs/DESIGN-worker-event.md`:
- §4.3: danh sách thành viên `Worker` (bỏ `mPendingTx`, `mPendingJobs`, thêm sổ); giả mã `dispatch`.
- §4.6: "Worker là bên quyết định" thành "sổ giao dịch của worker quyết định, Worker gọi sổ trước callback"; `TidTable` giữ.
- §4.8: `mPendingJobs` thuộc sổ.
- §5.3, §5.4: giả mã khớp reply/timeout và dọn khi command dừng theo sổ.
- §6: bảng luật thread thêm sổ (chỉ thread worker, không khóa).
- §7 và §11: không đổi.

`docs/ARCHITECTURE.md`: phần worker cho khớp. Tài liệu này hôm nay còn kiến trúc cũ hơn; kéo cả tài liệu về mô hình hiện tại là việc riêng, Quân xếp.

### 6.4 Quay lui

Mỗi bước là commit riêng trên nhánh feature. Chưa merge `main` thì bỏ nhánh. Không sửa `main` trong lúc chờ.

## 7. Review của Tú và hội đồng (15/12/2026)

Hội đồng: Tú (đồng thời, bảo mật), Dũng (soát kiến trúc), Hưng (khả thi), Long (giao tiếp), Vân (test). Phiếu `00_quan-ly/giao-viec/20261215-08-hoi-dong.md`. Mọi người chỉ đọc, đối chiếu code `main` tại `bae4a33`. Chưa ai chạy build hay test. Quân đã đọc lại các dòng code được trích trước khi ghi bảng này.

**Kết luận chung (5/5): nên triển khai (b), có điều kiện.** Tách sổ giao dịch khỏi class `Worker`, vẫn trên thread worker, là an toàn và làm được. Loại (c) là đúng. Bản nháp đầu ở mục 0, 4.1 và 6 đã tả một thiết kế làm mất "đúng một kết quả". **Dũng đã sửa thân đề xuất (mục 0–6, 8, 9) theo các phát hiện dưới đây ngày 15/12/2026 (GV-20261215-09); Tú đã đọc lại, đạt (xem cuối mục).** Bảng dưới giữ nguyên làm hồ sơ; số dòng và trích dẫn trong bảng là của bản nháp đầu.

| # | Mức | Ai nêu | Điểm | Vì sao | Cần sửa trong đề xuất |
|---|---|---|---|---|---|
| H1 | Cao | Tú, Dũng, Hưng, Long (×4) | Hình 3, Hình 5, mục 4.1 "Worker không phân biệt request với reply", mục 6 bước 2 | `ICommand` (`ICommand.h:19-44`) là interface thuần ảo do app cài, không có `onEvent`. Hôm nay framework gỡ giao dịch và timer **trước** khi gọi command (`worker.cpp:330-333`, `369-376`). Nếu command tự hỏi sổ thì command nào viết thẳng từ `ICommand` sẽ nhận cả `onReplyTimeout` lẫn `onMessage`. Muốn command tự phân nhánh thì phải đổi `ICommand` (G2b). DESIGN §4.6 ghi "Worker là bên quyết định". | Khớp reply và reply-timeout là việc của framework, chạy trước mọi `on*`. Nêu rõ ai gọi sổ: `Worker`, hoặc một lớp điều phối không ảo trong `platform/worker/`. Sửa Hình 3, Hình 5 và câu ở 4.1. |
| H2 | Cao | Tú, Dũng, Hưng (×3) | Mục 4.1 "Timer đến hạn cũng được đưa vào command như một event" | Timer hôm nay chạy ngay trong lượt, sau `take()` (`worker.cpp:356-406`). Nếu thành event qua hàng đợi thì giới hạn hàng đợi có thể drop reply-timeout; reply cũng đã bị drop thì command không nhận kết quả nào (DESIGN §11 mục 2 dựa vào điều này). Thứ tự "event trước timer" và hủy timer chính xác cũng đổi. | Ghi rõ: timer không đi qua hàng đợi, `take()` là trọng tài duy nhất. |
| H3 | TB | Tú, Dũng, Hưng, Vân (×4) | Mục 4.1 "Worker không giữ map giao dịch"; 4.3 chỉ nêu `mPendingTx` | Job chặn có cùng cơ chế "đúng một kết quả": `mPendingJobs`, JobTimeout (`worker.cpp:342-354`, `383-396`). Tách tx mà để job lại thì hai cơ chế giống nhau nằm ở hai lớp. | Chọn rõ: sổ gồm cả tx và job (Dũng, Hưng khuyến nghị), hoặc job ở lại `Worker` kèm lý do. |
| H4 | TB | Tú, Dũng, Hưng, Long (×4) | Bảng mục 1 và 4.3 thiếu các chỗ khó tách | `stopCommand` (`worker.cpp:436-453`) và `destroyAllCommands` (`210-216`) dọn timer, tx, job và `TidTable` cùng lúc. Timer reply nằm trong heap của worker (`506`). Cờ `mShuttingDown` đổi `sendRequest` thành gửi không chờ (`502-505`). Dọn thiếu một bên thì rò TID trong bảng toàn cục. | Bổ sung bảng hiện trạng. Nêu giao diện Worker ↔ sổ: báo command dừng, xóa hết khi dừng hệ thống, cờ đang dừng, ai sở hữu heap. Hình 2 thêm mũi tên Worker → sổ. |
| H5 | TB | Long, Dũng, Tú (×3) | Mục 4.1 "Sổ … ghi bảng định tuyến" | `TidTable` là bảng toàn tiến trình có mutex, thread nhận đọc nó (`MessageRouter.cpp:268`). Sổ theo worker chỉ là phần "đang chờ". Đề xuất gộp hai thứ vào một chữ "sổ". | Tách hai khái niệm. `TidTable` giữ nguyên chỗ và vai. |
| H6 | TB | Tú | Mục 4.1 "đưa nguyên event vào command"; 4.2 | `post()` từ chối Reply/JobResult/Start từ app (`worker.cpp:800-801`), `dispatchReply` kiểm đúng command sở hữu (`330`). Kiểm thread dùng biến trong `worker.cpp`. | `Event` không lộ ra API command. Sổ nhận kiểm thread và cờ dừng từ `Worker`. Sổ không tự gọi callback khi đang duyệt map. |
| H7 | TB | Vân | Mục 5, hai test nêu ra | "Worker không gọi `ISender`" không fail được trên code cũ bằng test hành vi. "Reply trễ vẫn một kết quả" đã có: `late_reply_after_timeout_is_dropped`, `duplicate_reply_is_dropped`, `reply_wins_over_expired_timeout_same_turn` (`tests/worker_tx_test.cpp:150-197`). | Đổi test thứ nhất thành kiểm cấu trúc. Thêm test còn thiếu: reply sai command; stop/shutdown khi cùng command có cả tx và job chờ; hàng đợi đầy mà timer vẫn nổ. |
| H8 | Thấp | Long, Dũng (×2) | Tên "lớp Message", "sổ message" | Lẫn với `platform/message` (khung bản tin) và `platform/messaging` (router). | Đổi thành "sổ giao dịch". |
| H9 | Thấp | Tú, Dũng (×2) | Bảng mục 1: `invoke` ghi `311-318` | Thực tế `311-326`. Các dòng khác khớp. "Worker cấp TID": đúng ra `TidTable::allocAndInsert` cấp (`worker.cpp:492`), worker chỉ gọi. | Sửa số dòng và câu chữ. |

**Đã xử lý ở mục nào (Dũng, 15/12/2026):**

| # | Đã xử lý ở | Cách xử lý |
|---|---|---|
| H1 | Mục 0 (tên gọi, Hình 2, 4, 6), mục 3 (bất biến 1, nấc b1/b2/b3), 3.1, 4.1, 6.1 | Framework khớp trước mọi `on*`. Ở (b1) Worker gọi sổ; ở (b2) bộ điều phối không ảo gọi sổ. Command tự phân nhánh tách thành nấc (b3), ghi rõ G2b, không khuyến nghị |
| H2 | Mục 0 (Hình 7), mục 3 (bất biến 3), 4.5 | Timer không qua hàng đợi, `take()` là trọng tài, event trước timer |
| H3 | Mục 4.2 | Chốt sổ gồm cả tx và job, kèm lý do; submit pool ở lại Worker |
| H4 | Mục 1 (bảng hiện trạng), mục 0 (Hình 2, Hình 8), 4.4, 4.6 | Bổ sung `dispatchTimers` hai nhánh, `stopCommand`, `destroyAllCommands`, `eraseTx`/`eraseJob`, `mShuttingDown`. Bảng giao diện Worker ↔ sổ; Worker sở hữu `TimerHeap`, sổ mượn |
| H5 | Mục 0 (tên gọi, Hình 2), 4.3 | Bảng so sánh sổ theo worker và `TidTable` toàn cục; `TidTable` giữ nguyên |
| H6 | Mục 0 (Hình 4, 8), 4.1, 4.4 | `Event` không lộ ra command; Worker giữ kiểm thread và cờ dừng, truyền "có chờ reply"; sổ không gọi callback |
| H7 | Mục 5.1, 5.2 | Liệt kê lưới có sẵn; kiểm cấu trúc thay test hành vi; thêm test sai command, stop/shutdown có cả tx và job, test đơn vị sổ; đường cơ sở trước bước 1. "Hàng đợi đầy mà timer vẫn nổ" đã có sẵn (xem dưới) |
| H8 | Toàn bài, tiêu đề | Đổi thành "sổ giao dịch" |
| H9 | Mục 1 | `invoke` 311-326; `sendRequest` 472-511; `sendReply` 513-531; TID do `TidTable::allocAndInsert` cấp |

**Dũng không đồng ý một phần với H7 (Thấp):** test "hàng đợi đầy mà timer vẫn nổ" đã có: `dropped_reply_becomes_reply_timeout` (`tests/worker_limits_test.cpp:139`) và `dropped_job_result_becomes_job_timeout` (`tests/worker_limits_test.cpp:169`). Không cần viết thêm; đưa vào lưới có sẵn ở mục 5.1.

**Đã kiểm và đúng:** F17 không bị nới (Tú). Thứ tự `Stop` → `Shutdown` → `Close` không bị đụng (Tú, Long). `MessageRouter`, `ISender`, `HeartbeatCommand`, app `server/` và `m2m/` không phải sửa nếu giữ chữ ký `SetSender`/`GetSender`/`deliverReply` (Long). Đặt sổ trong `platform/worker/` hợp layering (Dũng). Lưới test hiện có đủ cho bước 1 (Vân, chưa chạy).

**Phương án hội đồng bổ sung — (b1):** chỉ làm bước 1. Sổ giao dịch (tx, có thể cả job) thành class riêng trong `platform/worker/`, `Worker` sở hữu và vẫn là bên gọi sổ trước callback. `ICommand` và `Context` không đổi. Hưng ước 1–1,5 ngày, chia được thành 4 commit build và test được. Dũng, Tú, Hưng, Long đều nêu phương án này độc lập. Bước 2 (vòng lặp không còn phân nhánh) là nấc sau: cần một lớp điều phối của framework, lợi ích thấp hơn, và lưới test chưa đủ (Vân).

**Câu hỏi cho Lang (Dũng nêu):** anh muốn ba lớp hiện ra ở mức class trong framework (đạt được bằng (b1), hoặc (b) có lớp điều phối), hay muốn command của app tự nhận event thô và tự phân nhánh? Cách sau là đổi API `ICommand` (G2b) và đưa trách nhiệm "đúng một kết quả" về phía người viết command.

**Còn thiếu:** chưa có đường cơ sở test trên `bae4a33` trong đợt này (Vân chưa chạy). Tú hỏi thêm: với FIFO, reply có luôn về đúng peer đã gửi không — chỉ cần nếu sau này muốn kiểm nguồn reply (G5), không chặn đề xuất.

**Tú đọc lại 15/12/2026: đạt.** H1–H9 đã xử lý đủ. Tú rút yêu cầu viết thêm test "hàng đợi đầy mà timer vẫn nổ", vì `dropped_reply_becomes_reply_timeout` và `dropped_job_result_becomes_job_timeout` (`tests/worker_limits_test.cpp:139`, `169`) đã khóa hành vi này. Một điểm TB và năm điểm Thấp, Dũng đã sửa:

| # | Mức | Điểm | Đã sửa ở |
|---|---|---|---|
| TB-1 | TB | Năm bất biến chưa đủ làm cổng review | Mục 3: thêm bất biến 6–10 (khớp còn chờ và đúng command; job submit trước; dọn đủ, sổ xóa hết trước khi làm mới heap; `post` từ chối Start/Reply/JobResult; kiểm thread và cờ dừng ở Worker, sổ chỉ trả giá trị). Mục 4 và 6.1 bước 5 đổi thành "các bất biến mục 3" |
| T-1 | Thấp | Thiếu nhánh tid = 0 (bảng đầy) | Hình 5, câu dưới Hình 5, bất biến 4, bảng 4.4 hàng "Gửi request" (`worker.cpp:493-496`) |
| T-2 | Thấp | Nhãn khớp timeout thiếu "đúng command" | Hình 4 (nút ReplyTimeout, JobTimeout), Hình 7 |
| T-3 | Thấp | Sổ không được cache sender | Mục 4.1 và đầu 4.4 (`worker.cpp:482`, `524`; `MessageRouter.cpp:115`) |
| T-4 | Thấp | Hình 2 thiếu `TimerHeap` | Hình 2: nút TimerHeap (Worker sở hữu), mũi tên sổ → TimerHeap |
| T-5 | Thấp | Sổ không trả iterator/tham chiếu vào map | Đầu 4.4 và hàng "Khớp reply" |

**Ngoài phạm vi, cho backlog (Tú nêu):** nếu `send` hoặc encode ném exception trong `sendRequest` (`worker.cpp:492-498`) thì TID đã cấp không được xóa khỏi `TidTable`. Lỗi có sẵn trên code hôm nay, không do đề xuất này; xử lý riêng.

## 8. Quyết định của Lang (PO)

**Duyệt nấc (b1)** — Lang (PO), 15/12/2026, Q-001 (`00_quan-ly/quyet-dinh.md` QĐ-002). Lời của Lang: "chọn b1, chỉ tách sổ giao dịch trước". Phạm vi được duyệt: mục 4 (sổ giao dịch thành class riêng trong `platform/worker/`, `Worker` sở hữu và gọi sổ trước callback; `ICommand` và chữ ký public của `Context` không đổi), các bất biến mục 3, kế hoạch mục 6.1 và 6.3. Nấc (b2) chưa duyệt: chỉ xét sau khi (b1) xong và phải trình Lang riêng (mục 6.2). (b3), (c) không làm.

## 9. Module khác trong platform (rà 15/12/2026)

Chỉ module do dự án viết trong `platform/`. Không review mã nguồn mở: `platform/json/json.hpp` (nlohmann), `platform/ini/inicpp.h` (inicpp). (Các module MQTT/oneM2M/REST có trong lượt rà này đã bỏ khỏi dự án này và đã gỡ khỏi bảng dưới.)

`platform/Makefile` đang gom: thread, utils, log, lock, command, worker, message, transport, messaging, node, state, json, ini.

| Module | Nhận xét | Việc |
|---|---|---|
| thread, lock, log, utils | Hạ tầng, include ít | Để nguyên |
| transport | Chỉ include lock, log, thread. UDP/FIFO/RxThread là một lớp | Để nguyên |
| message | Khung bản tin nhị phân, header 12 byte | Để nguyên. Không đổi định dạng dây |
| worker, command | Class `Worker` ôm vòng lặp và sổ giao dịch | Đúng đề xuất này (nấc b1, xem mục 3–4) |
| messaging / `MessageRouter` | Cố ý là một lớp ghép: include worker, command, message, transport (`MessageRouter.h:34-36`) | Giữ một lớp. Chưa tách "mở endpoint" ra khỏi "định tuyến" |
| node | Sổ node và vòng trạng thái, file nhỏ | Để nguyên |
| state | `LoadingState` vừa là trạng thái vừa đọc file ini | Việc nhỏ, không mở lớp mới trong đợt này |

Không thêm ứng viên nào vào Q-001. Đợt đang chờ duyệt chỉ là ba lớp worker / command / sổ giao dịch.
