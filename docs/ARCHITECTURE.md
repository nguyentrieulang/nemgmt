# nemgmt — Tài liệu kiến trúc

> Trạng thái: §2–§4, §6, §8 mô tả code tại commit `ef8cb56` (nhánh `main`, cập nhật 2026-12-17): lõi worker hướng sự kiện (`docs/DESIGN-worker-event.md`, bước 1–7) và nấc (b1) (sổ giao dịch `TxLedger`). §1, §5 và lỗi 12–17 ở §7 đã kiểm lại trên code tại `main` `14bf56c` (2026-12-18, X15); lỗi 1–11 ở §7 giữ nguyên bản đọc tại `9bbbcaf` (thành phần đã bị thay, xem ghi chú đầu §7). Chỗ thiết kế khác hiện trạng, hoặc chưa kiểm được, đánh dấu ⚠️.
> Thiết kế chi tiết của lõi (luật thread, đúng một kết quả, dừng hệ thống, các quyết định đã chốt) nằm ở `docs/DESIGN-worker-event.md`; file này chỉ tóm tắt và không thay thế nó.
> Cập nhật 2026-12-24 (QĐ-038, QĐ-039): §4.8 Ghi log mô tả **code đang có trên `main`** (commit `8fa9504`): spdlog sau `ILog`, ghi qua một thread log riêng. Lỗi 14 ở §7 đã đóng. App `client` đã chuyển sang mô hình worker mới; các chỗ nhắc tới nó ở §2, §3, §5, §6 đã sửa theo.
> Cập nhật 2026-12-25 (QĐ-062, QĐ-063): module mới `platform/performancemgmt` đo CPU và RAM. Thêm §4.10; sửa §2, §3, §4.5, §4.7, §5, §6, §8 cho khớp code tại `f9ac5da`.
> Cập nhật 2026-12-25 (QĐ-065, QĐ-066): mỗi chức năng một hàm load ở `platform/messaging`. Sửa §2, §3, §4.7, §4.10, §5, §6, §8 cho khớp code tại `be3fb1b` và commit chuyển `server`, `client` sang hàm load ngay sau đó.
> Cập nhật 2026-12-28 (QĐ-071, Lang duyệt `KT-20261226-02`): module mới `platform/peermgmt` và cách command trả lời request (`ctx.reply`). Thêm §4.11; sửa §2, §3, §4.3, §4.5, §4.7, §5, §6, §8 cho khớp code tại `f04d42c`.
> Cập nhật 2026-12-28 (QĐ-071, Lang duyệt `KT-20261226-01`): nâng cấp firmware version 2, thay version 1 đã gỡ (`a3c0382`). Viết lại §4.9; sửa §2, §3, §4.5, §4.7, §4.11, §5, §6, §8 cho khớp code tại `98be8dc`.
> Cập nhật 2026-12-30: phần tích hợp MQTT/oneM2M/REST (các thư mục `mqtt*`, `rest*` của `platform/`, app `cmdline` và `mqttclient`, các thư viện ngoài đi kèm) đã bỏ khỏi dự án này. Sửa §1, §2, §3, §4.5, §5, §6, §7 cho khớp cây nguồn; số mục và số lỗi giữ nguyên.
> Cập nhật 2026-12-30 (QĐ-102, Lang duyệt `KT-20261230-01`): API công khai `platform/api`, header trong `include/`, app `cmdline`, cấu hình mạng `[network]`. Tài liệu mô tả **code đang có trên `main`** (tới `6883e8b`). Chưa kiểm: `bitbake` với recipe mới và chạy trên hai board thật (§4.12). Thêm §4.12; sửa §2, §3, §4.5, §4.7, §4.9, §4.11, §6. Cùng lần này sửa hai chỗ sai có sẵn ở §6 (request mẫu của `client`, firmware trong `server.ini` mẫu).
> Cập nhật 2026-12-31 (QĐ-106, QĐ-107): module mới `platform/shell` (bộ khung menu), `cmdline` viết lại trên đó với một menu cho mọi lệnh. Sửa §2, §3, §4.12, §6 cho khớp code tại `d42aac5`. Chi tiết: `docs/LLD-shell-cmdline.md`.

## 1. Mục tiêu

nemgmt là một framework C++17 (Linux/pthread) để xây ứng dụng theo mô hình **client ↔ server**:

1. Client gửi một **yêu cầu (request)** tới server.
2. Server thực thi lệnh và gửi lại **kết quả (reply)**.
3. Mỗi yêu cầu có **timeout**: nếu hết hạn mà chưa có reply thì phía gửi được báo "hết hạn transaction".

Kênh nội bộ giữa các tiến trình là UDP (`UdpEndpoint`) hoặc named pipe FIFO của Linux (`FifoEndpoint`), cùng định dạng bản tin nhị phân (§4.5); trên FIFO mỗi bản tin được bọc thêm một khung (`u16 frameLen`, `u16 pathLen`, path FIFO của người gửi, rồi payload; `platform/transport/FifoEndpoint.h:12`–`16`, `DESIGN-worker-event.md` §4.7).

## 2. Cấu trúc thư mục

```
nemgmt/
├── Makefile, Makefile.inc     # build gốc: platform → client, server, cmdline
├── include/                   # general_define.h (SUCCESS_RT / FAIL_RT), app_log_config.h (chuyển tiếp tới platform/ini/LogIni.h, cho app trong repo)
│                              # nemgmt_api.h, nemgmt_define.h, nemgmt_version.h: header công khai (§4.12)
├── platform/                  # thư viện lõi → libnemgmt.a
│   ├── include/nemgmt.h   # header tổng, ứng dụng chỉ cần include file này
│   ├── thread/   lock/  log/  utils/        # hạ tầng
│   ├── worker/   command/                   # lõi thực thi: worker, timer heap, sổ giao dịch, pool
│   ├── message/  transport/  messaging/     # bản tin nhị phân, endpoint UDP/FIFO, MessageRouter, hàm load chức năng
│   ├── node/     state/   ini/              # quản lý node, state machine, cấu hình
│   ├── peermgmt/                            # peer: thông tin của mình, danh sách peer online, lớp IPeer (§4.11)
│   ├── firmwaremgmt/                        # nâng cấp firmware: trạng thái, luật, kho lưu (§4.9)
│   ├── performancemgmt/                     # đo CPU, RAM định kỳ, giữ các lượt gần nhất (§4.10)
│   ├── api/                                 # API C cho app ngoài (§4.12)
│   ├── shell/                               # bộ khung menu dòng lệnh, không phụ thuộc module nào (§4.12)
│   └── json/                                # nlohmann/json (json.hpp) và hàm tiện ích JSON
├── server/      # app mẫu (mô hình mới): UDP, mặc định 127.0.0.1:3388, nhận nâng cấp firmware
├── client/      # app mẫu (mô hình mới): UDP, mặc định 127.0.0.1:3399, heartbeat, getdeviceinfo, hỏi CPU/RAM và SET_GPIO tới server; --fw để nâng cấp firmware
├── cmdline/     # app menu, mặc định 127.0.0.1:3400, chỉ dùng API công khai và platform/shell (§4.12)
├── tests/       # bộ test: make -C tests test / asan / tsan / apps-check
└── thirdparty/  # spdlog 1.17.0 (chỉ platform/log dùng, §4.8)
```

`platform/timer/` (`TimerManagement`, `ITimer`, `MonoticTimer`) đã bị xoá ở bước 2; timer nay nằm trong worker (§4.4). `platform/Makefile` gom vào `libnemgmt.a` các thư mục: `thread utils log lock command worker message transport messaging node state performancemgmt peermgmt firmwaremgmt json ini api shell`. Phần tích hợp MQTT/oneM2M/REST (các thư mục `mqtt*`, `rest*` của `platform/`, app `cmdline` cũ và `mqttclient`) đã bỏ khỏi dự án này; `cmdline` hiện nay là app khác, viết mới.

Namespace của từng module: `CCThread`, `CCLock`, `CCWorker`, `CCCommand`, `CCMessage`, `CCTransport`, `CCMessaging`, `CCNode`, `CCState`, `CCPeer`, `CCFirmware`, `CCPerformance`, `INICfg` và `CCIni` (cùng ở `ini/`), `CCUtils`, `CCLog` (§4.8). Riêng `shell` không dùng namespace: tên có tiền tố `nemgmt_` như reference (QĐ-106).

## 3. Sơ đồ phân lớp

Hình dưới là các thành phần trên `main` và chiều phụ thuộc (mũi tên: "dùng"). `MessageRouter` (`platform/messaging`) là tầng duy nhất thấy cả worker, command, message và transport. `platform/worker` và `platform/command` không include `transport`/`messaging`; worker gửi bản tin qua giao diện `ISender` do `MessageRouter` cài vào lúc `Init()`. `platform/transport` chỉ gửi/nhận bytes, không include `message`/`command`/`worker`/`messaging`. `platform/peermgmt` chỉ include `lock`, `thread`, `log`, và `transport/PeerAddress.h` (chỉ hàm đổi địa chỉ, chỉ trong `UdpPeer.cpp`, `FifoPeer.cpp`). `platform/performancemgmt` chỉ include `lock`, `thread`, `log`. `platform/firmwaremgmt` include `lock`, `thread`, `log`, `utils/crc32.h`, `message/FwMsgIds.h`, `message/FwVersion.h`, `peermgmt/IPeer.h`, `peermgmt/LocalPeerMgmt.h`. `messaging`, `command` và app dùng các module này, không có chiều ngược lại. `platform/worker` chỉ include `peermgmt/IPeer.h`; header đó không kéo theo `transport`. `platform/message` dùng `json/json.hpp`, chỉ trong `GetDeviceInfoReply.cpp`. `platform/ini` dùng `log` (`IniSection.h`).

Thiết kế theo layer (QĐ-059): mỗi layer làm việc của mình, không làm thay layer khác. Ví dụ đầy đủ ở §4.9, §4.10, §4.11.

`platform/api` là layer trên cùng của thư viện. Nó được include `messaging`, `command`, `worker`, `message`, `peermgmt`, `performancemgmt/PerfCounterIds.h`, `lock`, `log`, `ini`; không include `transport`, `firmwaremgmt`. **Không module nào trong `platform/` include `api`**, và `platform/include/nemgmt.h` cũng không. App ngoài chỉ include header công khai trong `include/`; `cmdline` thêm đúng một header nữa là `platform/shell/nemgmt_shell.h`.

`platform/shell` đứng riêng: không include module platform nào và không module nào include nó, kể cả `api` và `nemgmt.h`.

**Layer `messaging` có ba phần, ở file riêng** (QĐ-066):

| Phần | File | Làm | Không làm |
|---|---|---|---|
| Định tuyến | `MessageRouter`, `PeerMessages`, `PerfMessages`, `FwUpdateMessages`, `DeviceMessages` | giải mã, tạo đối tượng peer của bên gửi, chuyển gói tới đúng command; trả lời heartbeat ngay trên thread nhận (§4.11) | không giữ danh sách peer; không include hai phần dưới |
| Load chức năng | `PeerFeature`, `FirmwareFeature`, `PerformanceFeature`, `FeatureLoad.h` | lắp ráp: `Init` module, đăng ký bản tin, gỡ khi hỏng; `PeerFeature` sinh `peer_id` khi cấu hình không có | không giữ trạng thái nghiệp vụ, không áp luật |
| Đọc cấu hình | `PeerIni`, `FirmwareIni` (server), `FwClientIni` (client), `PerformanceIni`, `NetworkIni` (§4.12) | đọc một mục ini, kiểm giá trị, điền struct | không load gì |

```mermaid
flowchart TB
  subgraph Apps["Ứng dụng"]
    server["server<br/>UDP, mặc định 127.0.0.1:3388"]
    client["client<br/>UDP, mặc định 127.0.0.1:3399"]
    cmdl["cmdline, app ngoài<br/>mặc định 127.0.0.1:3400"]
  end
  api["api: API C công khai (§4.12)"]
  shell["shell: bộ khung menu (§4.12)"]
  subgraph Comm["Giao tiếp"]
    router["messaging<br/>MessageRouter, PeerMessages, PerfMessages,<br/>FwUpdateMessages<br/>load chức năng, đọc cấu hình"]
    transport["transport<br/>IEndpoint, UdpEndpoint, FifoEndpoint, RxThread"]
    msg["message<br/>IMessage, IIPBaseMessage: header 14 byte<br/>GetDeviceInfoReply dùng json.hpp"]
  end
  subgraph Core["Lõi thực thi"]
    wm["worker<br/>WorkerManagement, Worker, Context<br/>TimerHeap, TxLedger, TidTable, BlockingPool<br/>ISender (giao diện)"]
    cmd["command<br/>ICommand, CommandRef<br/>HeartbeatCommand, GetDeviceInfo..., Perf..., Fw..."]
  end
  peer["peermgmt<br/>IPeer, UdpPeer, FifoPeer<br/>LocalPeerMgmt, RemotePeerMgmt, PeerMgmt (§4.11)"]
  fwm["firmwaremgmt<br/>FirmwareMgmt, FirmwareUpdateSession<br/>IFirmwareStore, FileFirmwareStore (§4.9)"]
  perf["performancemgmt<br/>PerformanceMgmt, ICounterSource (§4.10)"]
  subgraph Infra["Hạ tầng và module khác"]
    infra["thread, lock, log, utils<br/>ini, node, state"]
  end
  server --> wm
  server --> router
  client --> wm
  client --> router
  cmdl -->|"include/nemgmt_api.h"| api
  cmdl -->|"nemgmt_shell.h"| shell
  api --> router
  api --> wm
  api --> cmd
  api --> msg
  api -->|"hỏi online"| peer
  api -->|"chỉ id counter"| perf
  api --> infra
  router --> wm
  router --> cmd
  router --> transport
  router --> msg
  router -.->|"cài ISender"| wm
  wm --> cmd
  wm --> msg
  cmd --> msg
  router -->|"load, heartbeatSeen,<br/>tạo UdpPeer, FifoPeer"| peer
  cmd -->|"IPeer, LocalPeerMgmt,<br/>RemotePeerMgmt"| peer
  wm -->|"chỉ IPeer.h"| peer
  client -->|"hỏi server có online"| peer
  peer -->|"chỉ PeerAddress.h"| transport
  peer --> infra
  cmd -->|"chỉ FirmwareMgmt"| fwm
  router -->|"load"| fwm
  server -->|"đọc version để in"| fwm
  fwm -->|"IPeer, LocalPeerMgmt"| peer
  fwm -->|"mã kết quả, version"| msg
  fwm --> infra
  router -->|"load"| perf
  client -->|"chỉ id counter"| perf
  cmd --> perf
  perf --> infra
  Core --> Infra
  Comm --> Infra
```

Phần tích hợp MQTT/oneM2M/REST đã bỏ khỏi dự án này (xem quyết định 4, `DESIGN-worker-event.md` §11).

## 4. Mô hình thực thi (lõi)

Thiết kế đầy đủ: `docs/DESIGN-worker-event.md`. Mục này chỉ tóm tắt cái đang có trên `main`.

### 4.1 Thread & Lock

- Trong `platform/`, thread, lock và condition chỉ dùng qua `IThread`/`ILock`/`ICondition` (`ThreadFactory`, `LockFactory`, `LockGuard`). Ngoại lệ duy nhất: thread log do spdlog tạo và quản lý (§4.8, QĐ-039).
- `ThreadFactory::createThread(STD_THREAD | NORMAL_PTHREAD, fn, userData, …)` → `StdThread` / `NixThread`. Lõi (worker, blocking pool) dùng `STD_THREAD`.
- `LockFactory::createLock(STD_MUTEX_LOCK | MUTEX_LOCK | SPIN_LOCK)` → `StdMutexLock` / `MutexLock` / `SpinLock`; `LockFactory::createCondition()` → `ICondition` (có `waitUntil`). Lõi dùng `STD_MUTEX_LOCK` và `ICondition`.
- `AffinityThread` (ghim CPU) có code nhưng factory chưa trả về loại này.

### 4.2 Worker — vòng lặp sự kiện

- `WorkerManagement::Init(const WorkerConfig&)` (hoặc `Init(n)`) tạo `n` `Worker`, blocking pool và thread giám sát. `WorkerConfig` đọc được từ file ini bằng `loadWorkerConfig` (số worker, `blocking_threads` mặc định 4, `blocking_queue_limit` và `queue_limit` mặc định 10 000, `slow_callback_ms` mặc định 100, các khoá giám sát khác, nhóm worker trong `[worker.groups]`; xem chú thích trong `WorkerConfig.h`).
- Mỗi `Worker` là một thread với hàng đợi `Event` (`Start`, `Message`, `Reply`, `JobResult`) có giới hạn, bảo vệ bằng lock và condition. Rảnh thì ngủ tới khi có event hoặc tới deadline timer gần nhất (không polling). Mỗi vòng xử lý **sự kiện trước, timer sau**.
- Hàng đợi đầy thì event bị drop (mọi loại như nhau), có cảnh báo và thống kê (`WorkerManagement::getStats`, `logStats`).
- Chọn worker: `create<T>()` chọn worker có ít command nhất (đếm cả command đang chờ dựng: `Worker::load()`, `WorkerManagement::leastLoaded`); `createIn(group, …)` chọn trong một nhóm khai báo trong cấu hình. Command được dựng **trên thread của worker** khi xử lý event `Start`.
- Mỗi command thuộc đúng một worker (`unique_ptr` trong bảng của worker). Bên ngoài chỉ giữ `CommandRef {worker, CmdId}`; `CmdId` 64 bit cấp từ bộ đếm atomic toàn cục, không dùng lại. Event tới command đã kết thúc thì tự rơi.
- Mọi callback chạy trong `guarded`: đo thời gian (cảnh báo khi chậm), exception trong callback được ghi log và command bị dừng.

### 4.3 Command — đơn vị nghiệp vụ

```cpp
class ICommand {                                  // platform/command/ICommand.h
    virtual int  onStart       (Context&, const IMessage* initial) = 0;
    virtual int  onMessage     (Context&, const IMessage& msg) = 0;
    virtual int  onTimeout     (Context&, uint64_t timerId) = 0;
    virtual int  onReplyTimeout(Context&, uint64_t tid);                              // mặc định CMD_STOP
    virtual int  onJobResult   (Context&, uint64_t jobId, std::unique_ptr<JobResult>); // mặc định CMD_STOP
    virtual int  onJobTimeout  (Context&, uint64_t jobId);                            // mặc định CMD_STOP
    virtual void onShutdown    (Context&);                                            // mặc định không làm gì
};
```

- Callback trả `CMD_CONTINUE` hoặc `CMD_STOP`. `CMD_STOP` thì worker dọn ngay trên thread của nó: huỷ mọi timer của command, sổ giao dịch xoá tx/job chờ, rồi huỷ object.
- `Context` (chỉ hợp lệ trong callback đang chạy): `self()`, `startTimer`/`cancelTimer`, `sendRequest`, `reply`, `requestPeer`, `sendNotify`, `runBlocking`.
- Tạo command: `WorkerManagement::create<T>(initial, args…)` hoặc `createIn<T>(group, …)`, từ thread bất kỳ; request từ mạng tạo command qua `MessageRouter::registerCommand<T>(msgId)` (`T` dựng được không tham số), bên trong là `WorkerManagement::createFromRequest<T>(req, from)`.
- **Command do app tạo có hàm tĩnh `create(...)`** (29/12/2026): `SetGpioCommand`, `ReadFlashIdCommand`, `GetDeviceInfoCommand`, `FwUpdateCommand`, `PerfPollCommand`, `PerfGetCommand` (hỏi CPU, RAM một lần), `DeviceRequestCommand` (một lớp cho cả 15 lệnh thiết bị, nhận hàm tạo bản tin), `SampleRequestCommand`, `SamplePeriodicRequestCommand`. Tham số giống constructor, ví dụ `SetGpioCommand::create(to, index, timing, onResult)`; bên trong là `WorkerManagement::create<T>(nullptr, …)`. Trả `bool`: `true` là command đã được tạo và giao cho worker, nó chạy ngay (`onStart` gửi request); kết quả của lệnh chỉ đến qua callback (`ResultCallback`, gọi một lần trên thread worker; riêng `PerfPollCommand` là `SampleCallback`, gọi mỗi mẫu một lần). Cần `CommandRef` (để `sendMessage` vào command) thì gọi thẳng `WorkerManagement::create<T>`. Heartbeat dùng `startHeartbeat()`/`stopHeartbeat()`; responder phía server do router tạo, không có `create`.
- **Trả lời request:** `ctx.reply(rsp)`. Worker giữ nguồn gốc của request (bên gửi, TID) trong mục của command, nên command không cầm địa chỉ. Mỗi request trả lời tối đa một lần, và mã của reply phải là `(mã request & 0x0FFF) | 0x2000`; sai thì trả `false`, không gửi. Trả lời muộn được, ví dụ trong `onJobResult`.
- **Command cần trả lời phải được tạo từ request.** Tạo bằng `create<T>` thì `ctx.reply` luôn trả `false`.
- `ctx.requestPeer()` cho biết bên gửi request (để log hoặc so sánh, không phải xác thực). `ctx.sendNotify(msg, to)` gửi một notify `0x3xxx` với TID 0, không chờ trả lời.
- ⚠️ `onMessage` không cho biết reply đến từ địa chỉ nào; chỉ TID bảo vệ (F17). Đã xem lại khi mở cổng ra ngoài `127.0.0.1` (QĐ-102): `MessageRouter` lọc địa chỉ nguồn theo kênh (§4.5, §4.12). Lọc chỉ giảm rủi ro, vì địa chỉ nguồn giả được.
- Callback phải ngắn, không chặn; việc chặn đi qua `runBlocking` (`DESIGN-worker-event.md` §6, §7).

### 4.4 Timer

- Mỗi worker có một `TimerHeap` riêng (`platform/worker/TimerHeap.{h,cpp}`), theo `steady_clock`, mức ms; không còn thread timer. Loại timer: `User` (command đặt), `ReplyTimeout`, `JobTimeout` (sổ giao dịch đặt).
- Huỷ timer chỉ gỡ khỏi bảng timer còn hiệu lực; entry đã huỷ trong heap bị bỏ qua khi tới hạn, heap tự nén khi entry đã huỷ quá nhiều. `ms` lớn quá `2^40` bị kẹp.

### 4.5 Request / reply / timeout

**Bản tin nhị phân** (`IIPBaseMessage`), header 14 byte, big-endian (QĐ-032, bước 1 bản tin thiết bị):

```
| MsgID (u16) | Len (u16) | TidSeq (u32) | TidRnd (u32) | SEQ (u16) | VALUE ... |
```

`Len` là số byte VALUE theo sau header (không tính 14 byte header); bản tin không có VALUE (vd `getdeviceinfo`, `0x1401`) có `Len = 0`. Heartbeat (`0x1001`/`0x2001`) dài 18 byte: VALUE là `peer_id` (u32, khác 0) của bên gửi gói, `Len = 4` (§4.11). `SEQ` là số thứ tự mảnh, dành cho phân mảnh về sau; hiện luôn gửi 0 và bên nhận không dùng.

Quy ước MsgID: nibble cao `0x1` = request, `0x2` = reply, `0x3` = notify; 12 bit thấp là mã bản tin (vd `MSG_SAMPLE_ID = 0x1002`, `MSG_SAMPLE_REPLY_ID = 0x2002`). TID 64 bit = `(seq << 32) | rnd`.

Dải MsgID theo nhóm: `0x11xx`/`0x21xx` là lệnh thiết bị (`platform/message/DeviceMsgIds.h`); `0x12xx`/`0x22xx`/`0x32xx` là nâng cấp firmware (`platform/message/FwMsgIds.h`, §4.9), trong đó `0x3204` là notify đầu tiên của platform; `0x13xx`/`0x23xx` là đo hiệu năng (`platform/message/PerfMsgIds.h`, §4.10); `0x14xx`/`0x24xx` là thông tin thiết bị (`getdeviceinfo`, `platform/message/PeerMsgIds.h`, §4.11).

**Transport** (`platform/transport`): `IEndpoint` (`UdpEndpoint`, `FifoEndpoint`) chỉ gửi/nhận bytes; mỗi endpoint có một `RxThread` (`poll` trên fd và self-pipe). Địa chỉ là một số `u64` do transport đặt nghĩa (`transport/PeerAddress.h`). Các tầng trên cầm đầu kia qua `CCPeer::PeerPtr`, con trỏ dùng chung tới một `IPeer` không đổi (`UdpPeer` hoặc `FifoPeer`, §4.11); chỉ `MessageRouter` đọc được địa chỉ gửi trong đó. Một datagram hoặc payload khung FIFO tối đa 2048 byte (trần biên dịch `kMaxPayload`); gói dài hơn bị bỏ khi nhận, `sendTo` trả -1 khi gửi. Datagram UDP 2048 byte vượt MTU 1500 nên bị phân mảnh IP trên mạng thật (không sao trên loopback/LAN). Các lớp cũ `IConnection`, `UDPConnection`, `ProxyConnection` và `Connection.cpp` đã xóa khỏi dự án này (30/12/2026).

**`MessageRouter`** (`platform/messaging`): mở endpoint (`openUdp`, `openFifo`), nhận gói trên thread nhận, kiểm kích thước, giải mã header, rồi:
- kiểm kích thước: bỏ gói dài hơn `MessageRouter::maxMsgSize()` (đếm `droppedTooLong`) hoặc ngắn hơn 14 byte (đếm `droppedShort`), và bỏ gói có `len != 14 + Len` (đếm `droppedBadLength`), trên mọi transport. `maxMsgSize()` là giới hạn lúc chạy (header + VALUE), mặc định bằng trần biên dịch `kMaxMsgSize = 2048`, đổi bằng `setMaxMsgSize(bytes)` (kẹp trong [14, 2048], gọi trước `openUdp`/`openFifo`); endpoint không bị ảnh hưởng, luôn dùng trần 2048;
- lọc nguồn, làm trước cả bước kiểm kích thước: kênh mở ở chế độ `SourceFilterMode::kAllowList` bỏ gói từ địa chỉ ngoài danh sách (đếm `droppedSource`, log WARN có giới hạn tốc độ); `kAllowAll` thì không lọc. Chế độ và danh sách đầu đưa vào lúc `openUdp`, có hiệu lực trước khi mở cổng; `addAllowedSource`/`removeAllowedSource` đổi danh sách khi đang chạy, thêm bao nhiêu lần thì phải bỏ bấy nhiêu lần (§4.12);
- reply: `TidTable::find(tid)` → `WorkerManagement::deliverReply` (event `Reply` về đúng worker); không thấy thì bỏ;
- request/notify: có handler đã đăng ký thì tạo đối tượng peer của bên gửi (ngoài khóa) rồi gọi handler, thường `registerCommand<T>` tạo command mới; không có handler thì bỏ;
- gửi: cài `ISender` cho worker; `send(peer, msg)` mã hóa trong giới hạn `maxMsgSize()` (quá thì trả -1), đóng dấu `Len = n - 14` và `SEQ = 0` lên bộ đệm rồi gửi qua endpoint của kênh (giá trị `setMsgLen`/`setSeq` của bản tin bị ghi đè). Peer không có địa chỉ gửi được, hoặc loại peer không khớp loại kênh, thì trả -1 và đếm `RouterStats::droppedNotSendable`;
- exception trên đường nhận (hết bộ nhớ, handler của app ném): bỏ gói đó, đếm `droppedException`, log tối đa một dòng mỗi 5 giây; thread nhận chạy tiếp. ⚠️ Chưa phủ phần cấp phát trong `FifoEndpoint` trước khi gói vào router (backlog X26).

**Sổ giao dịch `TxLedger`** (nấc b1, `platform/worker/TxLedger.{h,cpp}`): mỗi worker có một sổ, chỉ thread worker chạm, không khoá. Sổ giữ tx chờ (`tid → {cmd, timer}`) và job chờ (`jobId → {cmd, timer}`), gọi `TidTable::allocAndInsert`/`erase`, gọi `ISender::send`, đặt/gỡ timer `ReplyTimeout`/`JobTimeout`, và trả `bool` cho các lần khớp. Sổ không gọi callback: `Worker` hỏi sổ **trước**, chỉ nhánh được sổ trả `true` mới tới command, nên mỗi request (và mỗi job) cho **đúng một** kết quả. `TidTable` toàn tiến trình, có mutex, chỉ dùng để định tuyến reply về worker.

**Luồng chính:**

```mermaid
sequenceDiagram
  participant Cmd as Command
  participant W as Worker
  participant L as TxLedger
  participant T as TidTable
  participant R as MessageRouter
  participant Peer as Bên kia
  Cmd->>W: ctx.sendRequest(req, to, timeoutMs)
  W->>L: sendRequest(cmd, sender, req, to, timeoutMs)
  L->>T: allocAndInsert, nhận tid
  L->>R: ISender::send(to, req có tid)
  R-->>Peer: request qua endpoint UDP hoặc FIFO
  L->>L: đặt timer ReplyTimeout, ghi tx chờ
  L-->>W: tid
  W-->>Cmd: tid
  alt reply về trước
    Peer-->>R: reply cùng tid (thread nhận)
    R->>T: find(tid), được worker và command
    R->>W: deliverReply: event Reply
    W->>L: matchReply(tid, cmd)
    L-->>W: true (trễ hoặc trùng: false, bỏ)
    W->>Cmd: onMessage(reply)
  else timer tới hạn trước
    W->>L: matchReplyTimeout(tid, cmd)
    L-->>W: true (reply đã xử lý: false, bỏ)
    W->>Cmd: onReplyTimeout(tid)
  end
```

Phía server dùng cùng bộ khung: `registerCommand<T>(msgId)` tạo command cho mỗi request, command trả lời bằng `ctx.reply(rsp)`; worker gắn đúng TID và gửi về đúng nơi (§4.3, hình ở `DESIGN-worker-event.md` §5.2). Heartbeat (`HeartbeatCommand`) dựng trên cùng cơ chế request có timeout; bên nhận trả lời ngay trên thread nhận (§4.11).

### 4.6 Blocking pool

- `BlockingPool` (`platform/worker/BlockingPool.{h,cpp}`): số thread cố định (mặc định 4), hàng đợi có giới hạn. `ctx.runBlocking(fn, timeoutMs)` đưa `fn` lên pool; kết quả về worker thành event `JobResult` → `onJobResult`, hoặc `onJobTimeout` nếu quá hạn (đúng một trong hai, qua sổ giao dịch). Không huỷ việc đang chạy.

### 4.7 Khởi động và dừng hệ thống

Một bảng chung cho cả tiến trình. App không có chức năng nào thì bỏ dòng đó: `firmware` và `performance` hiện chỉ có ở `server`.

| Bước | Khởi động | Vì sao ở đây |
|---|---|---|
| 1 | `WorkerManagement::Init` | Mọi chức năng tạo command cần worker |
| 2 | `MessageRouter::Init` | Các hàm load đăng ký bản tin vào router |
| 3 | `loadPeerMgmt` | Firmware cần thông tin của mình và danh sách peer |
| 4 | `loadFirmware` | Cần blocking pool và `PeerMgmt`; đọc version từ kho rồi ghi vào `LocalPeerMgmt` |
| 5 | `loadPerformance` | Không phụ thuộc hai chức năng trên |
| 6 | Mở cổng UDP hoặc FIFO | Từ đây mới có gói đến, nên không gói nào gặp module chưa nạp |
| 7 | `startHeartbeat` và các command định kỳ | Phía gửi cần kênh đã mở |

| Bước | Dừng | Sau bước này |
|---|---|---|
| 1 | `MessageRouter::Stop()` | Không nhận thêm gói, vẫn gửi được |
| 2 | `stopPerformance()` | Thread đo đã dừng |
| 3 | `stopFirmware()` | Module từ chối việc mới, việc kiểm CRC đang chạy bị ngắt, thread dọn đã dừng |
| 4 | `stopPeerMgmt()` | Thread kiểm tra peer đã dừng. Danh sách vẫn đọc được, không ghi thêm |
| 5 | `WorkerManagement::Shutdown()` | Mọi command đã nhận `onShutdown` rồi bị hủy |
| 6 | `MessageRouter::Close()` | Đóng cổng, mọi thread nhận đã dừng |
| 7 | `unloadPerformance()`, `unloadFirmware()`, `unloadPeerMgmt()` | Xóa dữ liệu của từng module |

Khởi động hỏng giữa chừng (ví dụ cổng bận) thì chạy đủ các bước dừng; hàm stop, unload của chức năng chưa nạp không làm gì. Bước 5 kéo dài hơn 3 chu kỳ heartbeat thì danh sách online trả rỗng, vì từ bước 1 không còn heartbeat mới.

Phần lõi của thứ tự dừng: `MessageRouter::Stop(); WorkerManagement::Shutdown(); MessageRouter::Close();`. `Stop()` chặn gói nhận nhưng vẫn cho gửi; `Shutdown()` dừng thread giám sát, pool, rồi từng worker (gọi `onShutdown` cho mỗi command còn sống, được gửi bản tin nhưng không chờ reply, rồi huỷ command); `Close()` đóng endpoint và `join` thread nhận. App gọi `LogInit` trước `WorkerManagement::Init` và `LogClose` sau `MessageRouter::Close()`; `LogClose` chờ thread log ghi hết hàng đợi (§4.8). Chi tiết: `DESIGN-worker-event.md` §5.5.

`server` có nâng cấp firmware (§4.9): `stopFirmware()` phải đứng **trước** `Shutdown()`. `Shutdown()` chờ việc đang chạy trong pool rồi mới gọi `onShutdown`, nên command không tự ngắt được việc kiểm CRC dài. `client --fw` không có bước dừng riêng: `Shutdown()` gọi `onShutdown` của `FwUpdateCommand`, command gửi lệnh hủy một lần rồi báo kết quả.

`server` có module đo CPU, RAM (§4.10): `stopPerformance()` dừng và `join` thread thu thập. `client` không có module này, `Shutdown()` hủy `PerfPollCommand`. `server`, `client` và `cmdline` (qua API) đều có `PeerMgmt` (§4.11): `stopPeerMgmt()` dừng và `join` thread kiểm tra peer; `HeartbeatCommand` do `Shutdown()` hủy.

App dùng API công khai không tự gọi các hàm trên: `NEMGMT_API_init` và `NEMGMT_API_deinit` làm đúng hai bảng này, có thêm máy trạng thái và cổng đếm lời gọi (§4.12).

### 4.8 Ghi log (`platform/log`)

> **Đã có code** (Lang duyệt 23/12/2026: QĐ-038 cho lớp gói `ILog`, QĐ-039 cho thread log). Lý do chọn và các phương án đã bỏ: `DE-XUAT-KT-log-spdlog.md`; riêng phần "ghi đồng bộ" trong đề xuất đó đã được QĐ-039 thay. ⚠️ Phần thread log chưa được review độc lập và chưa chạy test (QĐ-039: chỉ build).

**Các lớp.** Code platform và app chỉ gọi `LogPrint(LEVEL, fmt, ...)`, cú pháp `printf` giữ như cũ. spdlog nằm sau interface `ILog`, và chỉ `SpdLog.cpp` include nó.

```mermaid
flowchart TB
  subgraph goi["Nơi gọi log"]
    app["App: server, client"]
    plat["platform: worker, transport, messaging, command, message"]
  end
  ini["File ini của app, mục log"]
  subgraph logmod["platform/log (namespace CCLog)"]
    macro["ILog.h: macro LogPrint"]
    facade["Log.cpp: LogInit, LogClose, logWrite. Lọc mức, định dạng trên stack"]
    ilog["ILog: interface"]
    std["StdoutLog: mặc định và dự phòng"]
    spd["SpdLog: đưa dòng vào hàng đợi, một khóa ILock"]
    q["Hàng đợi 8192 dòng và 1 thread log (thread_pool của spdlog)"]
    sink["BackendSink: sink stdout, sink file xoay vòng. Chỉ chạy trên thread log"]
  end
  lock["platform/lock"]
  lib["thirdparty/spdlog-1.17.0/include"]
  ini -->|"app đọc"| app
  app -->|"LogInit với LogConfig, LogClose"| facade
  app --> macro
  plat --> macro
  macro --> facade
  facade --> ilog
  ilog -.->|"hiện thực"| std
  ilog -.->|"hiện thực"| spd
  spd --> lock
  spd --> q
  q --> sink
  sink -.->|"cả hai đích đều lỗi"| std
  spd --> lib
```

`platform/log` chỉ phụ thuộc `platform/lock` và spdlog. Nó không phụ thuộc `platform/ini`: app tự đọc file `ini` rồi truyền giá trị vào `LogInit`.

**Luồng một lần ghi.** Thread gọi chỉ lọc mức, định dạng và đưa dòng vào hàng đợi. Một thread log riêng ghi ra stdout và file, nên đĩa chậm không chặn worker. Thời gian và thread id trong dòng log là của thread gọi, lấy lúc gọi.

```mermaid
sequenceDiagram
  participant T as Thread gọi
  participant F as logWrite
  participant S as SpdLog
  participant L as Thread log
  participant D as StdoutLog
  T->>F: LogPrint(mức, fmt, ...)
  F->>F: một lần đọc atomic: log đang bật và mức này được ghi?
  alt log tắt hoặc mức bị lọc
    F-->>T: trả về ngay
  else được ghi
    F->>F: định dạng vào bộ đệm 1024 byte trên stack
    alt chưa LogInit hoặc đã LogClose
      F->>D: một dòng ra stdout
    else đã LogInit
      F->>S: write
      alt đã đóng hoặc hết bộ nhớ
        S-->>F: false
        F->>D: ghi dòng đó ra stdout ngay trên thread gọi
      else hàng đợi còn chỗ
        S-)L: chép dòng vào hàng đợi
        S-->>F: true
      else hàng đợi đầy
        S->>S: bỏ dòng này, tăng bộ đếm
        S-->>F: true
      end
    end
    F-->>T: trả về, không bao giờ ném exception
  end
  Note over L: Chạy riêng, không ai chờ
  L->>L: ghi stdout, ghi file rồi flush
  opt ghi file lỗi
    L->>L: ngừng dùng file, hẹn giờ thử mở lại
    L->>D: ghi dòng đó ra stdout nếu chưa in
  end
```

**Cấu hình** (`LogConfig`, truyền vào `LogInit`):

| Giá trị | Mặc định | Ý nghĩa |
|---|---|---|
| `enabled` | bật | Công tắc tổng [GIẢ ĐỊNH, QĐ-038]. Tắt thì không ghi gì, kể cả `FATAL_LOG`; không mở file |
| `level` | `INFO_LOG` | Ghi từ mức này trở lên theo độ nặng: FATAL, ERROR, WARN, INFO, DEBUG |
| `toStdout`, `toFile` | bật, tắt | Hai đích, bật tắt riêng |
| `filePath` | rỗng | Đường dẫn file, bắt buộc khi `toFile` bật |
| Kích thước, số file cũ | 10 MB, 3 | Tối đa khoảng 40 MB trên đĩa |
| Quyền file | 0640 | |

**Luật chính:**

- **App không gọi `LogInit`:** mọi mức ra stdout, ghi thẳng trên thread gọi, không có thread log. Muốn tắt log thì phải gọi `LogInit` với `enabled` tắt.
- **`LogInit` trả `false`** khi log đang mở, đường dẫn không an toàn hoặc không mở được file. Khi đó log vẫn ra stdout.
- **Đường dẫn an toàn.** App chạy bằng root nên `LogInit` **từ chối** nếu thư mục log cho nhóm hoặc user khác ghi, hoặc đường dẫn là symlink, FIFO hay file của user khác. Thư mục phải có sẵn. Xét cả các thư mục tổ tiên: symlink ở bất kỳ cấp nào cũng bị từ chối; tổ tiên mà user khác ghi được và không có sticky bit thì từ chối, chỉ nhóm ghi được thì cho qua.
- **Không đặt file log trên `/mnt/c`** khi chạy thử trong WSL: quyền ở đó luôn hiện 0777 nên `LogInit` từ chối. Dùng thư mục riêng ở ổ Linux, ví dụ `mktemp -d`.
- **`LogPrint` không ném exception.** Ghi file lỗi thì dòng đó ra stdout, và thread log thử mở lại file mỗi 10 giây.
- **Hàng đợi đầy thì mất dòng.** Hàng đợi giữ 8192 dòng, cố định trong code. Đầy thì dòng **mới** bị bỏ, không phân biệt mức, kể cả `FATAL_LOG`. Thread log ghi "log queue full, N line(s) dropped" tối đa một lần mỗi giây, cùng lúc với dòng kế tiếp hoặc lúc `LogClose`. N có thể thiếu vài dòng.
- **Vòng đời:** `LogInit` và `LogClose` chỉ gọi từ `main`. `LogInit` tạo thread log; `LogClose` chờ ghi hết hàng đợi rồi `join` thread đó. Backend cũ không bị hủy sau `LogClose`, nên thread ghi muộn vẫn an toàn: dòng đó ra thẳng stdout.
- **Thread log chặn mọi signal**, nên signal của app luôn do thread của app nhận.

**Rủi ro cần biết:**

- ⚠️ **Mất các dòng cuối** nếu tiến trình crash, bị `SIGKILL`, gọi `std::terminate`, hoặc thoát mà không gọi `LogClose`: chúng còn nằm trong hàng đợi. Dòng `FATAL_LOG` ngay trước khi chết cũng có thể mất.
- ⚠️ **`LogClose` không có giới hạn thời gian.** Đĩa treo, hoặc stdout là pipe mà bên kia không đọc, thì `LogClose` treo theo và app không thoát được.
- ⚠️ **Không `fork` rồi chạy tiếp mà không `exec`** khi log đang mở: tiến trình con không có thread log, dòng log không ra và `LogClose` có thể treo.
- Dòng log và `printf` trực tiếp của app có thể ra stdout khác thứ tự gọi.
- Hàng đợi được cấp phát trọn lúc `LogInit`, ước tính trên 2 MB bộ nhớ (8193 phần tử, mỗi phần tử có sẵn 250 byte cho nội dung; chưa đo).

Luật về khóa và về callback: `DESIGN-worker-event.md` §6, §7.

### 4.9 Nâng cấp firmware

> Trạng thái: **đã hiện thực** version 2 (Lang duyệt kiến trúc 28/12/2026, QĐ-071; code `8bbc469`..`98be8dc`), chờ duyệt cuối. Version 1 đã gỡ (`a3c0382`), hai version không nói chuyện được với nhau.
> ⚠️ Chưa có: kho cài đặt thật, khởi động lại thật (chỉ ghi log), xác thực và chữ ký ảnh.
> Chi tiết: `docs/DE-XUAT-KT-fw-update-v2.md`, `docs/LLD-fw-update-v2-server.md`, `docs/LLD-fw-update-v2-client.md` (định dạng từng byte, client, app).

Client gửi một file ảnh tới server theo từng khối. Server kiểm CRC, áp dụng, báo cho mọi peer đang online. Client hỏi version của server để tự kết luận. Mỗi lúc server chỉ có một phiên nâng cấp.

#### Các lớp theo layer

```mermaid
flowchart TB
  subgraph CL["Tiến trình client"]
    CA["App client<br/>tham số --fw, in kết quả, mã thoát"]
    CI["messaging: FwClientIni, FwUpdateMessages<br/>đọc cấu hình, đăng ký notify"]
    CC["command: FwUpdateCommand<br/>đọc ảnh, lái luồng, kết luận"]
  end
  subgraph SV["Tiến trình server"]
    SA["App server<br/>gọi load, stop, unload"]
    subgraph L1["Layer bản tin: message, messaging"]
      R["MessageRouter, FwMessages<br/>giải mã, định tuyến"]
      LD["FirmwareFeature, FirmwareIni<br/>load, stop, unload, đọc cấu hình"]
    end
    subgraph L2["Layer command: một command mỗi request"]
      CO["FwUpdateOpenCommand<br/>FwDataCommand"]
      AP["FwApplyCommand<br/>gửi notify"]
      ST["FwStatusCommand<br/>FwAbortCommand"]
    end
    subgraph L3["Layer firmwaremgmt"]
      F["FirmwareMgmt<br/>cửa vào duy nhất, thread dọn"]
      S["FirmwareUpdateSession<br/>trạng thái, luật, khóa"]
    end
    subgraph L4["Layer kho lưu"]
      I["IFirmwareStore"]
      FS["FileFirmwareStore<br/>chỉ ghi file"]
    end
    subgraph PM["Module peermgmt"]
      LP["LocalPeerMgmt<br/>version của mình"]
      RP["RemotePeerMgmt<br/>peer online"]
    end
  end
  CA --> CI
  CA -->|"create"| CC
  CC <-->|"0x12xx / 0x22xx"| R
  R -.->|"notify 0x3204"| CI
  SA --> LD
  LD -->|"Init, Stop, Reset"| F
  LD -.->|"đăng ký command"| R
  LD -.->|"tạo khi app không đưa kho"| FS
  LD -->|"version lúc khởi động"| LP
  R -->|"tạo từ request"| CO
  R --> AP
  R --> ST
  CO --> F
  AP --> F
  ST --> F
  AP -->|"listOnline"| RP
  F --> S
  F -->|"mỗi lúc một việc"| I
  FS -.->|"hiện thực"| I
  F -->|"version sau khi áp dụng"| LP
```

| Layer | Làm | Không làm |
|---|---|---|
| App | đọc tham số, gọi load, stop, unload đúng thứ tự, in kết quả và notify | không giữ trạng thái phiên, không áp luật firmware |
| `message` | mã hóa, giải mã, bỏ gói sai kích thước | không biết phiên; chỉ đưa lên độ dài khai và độ dài thật |
| `messaging` | định tuyến; ở file riêng: lắp ráp chức năng và đọc cấu hình (§3) | không giữ trạng thái hay luật firmware |
| `command` phía server | gọi `FirmwareMgmt`, đưa việc chặn vào pool, trả lời, gửi notify | không đọc trạng thái rồi tự quyết, không thấy `IFirmwareStore` |
| `command` phía client | lái một lần nâng cấp: hạn chờ, gửi lại, kết luận | không giữ gì sau khi báo kết quả; notify không lái luồng |
| `firmwaremgmt` | giữ trạng thái và mọi luật, hạn của phiên, dọn ảnh dở, cập nhật version, chỗ chờ khởi động lại | không biết worker, socket hay định dạng trên dây; không gửi gì ra mạng |
| Kho lưu | giữ chỗ, ghi, kiểm CRC, áp dụng, xóa | không biết phiên hay client, không tự quyết lúc áp dụng |

`firmwaremgmt` thêm một thread (thread dọn), chỉ có ở tiến trình đã nạp chức năng này. Luật khóa và thread: `DESIGN-worker-event.md` §6.

#### Trạng thái của phiên

```mermaid
stateDiagram-v2
  [*] --> Idle
  Idle --> Receiving: mở phiên được nhận, kho đã mở xong
  Receiving --> Receiving: ghi khối đúng thứ tự, hoặc khối 0 có CRC đúng
  Receiving --> Idle: hủy, CRC sai, kho lỗi, hoặc hết hạn phiên
  Receiving --> Applying: lệnh áp dụng, ảnh đã đủ và đúng CRC
  Applying --> Idle: áp dụng xong, thành công hoặc lỗi
```

#### Luồng nâng cấp

```mermaid
sequenceDiagram
  participant C as FwUpdateCommand (client)
  participant S as Command phía server
  participant F as FirmwareMgmt
  participant K as Kho lưu (blocking pool)
  participant P as Các peer online
  C->>C: đọc cả file ảnh, tính CRC (blocking pool)
  C->>S: FwUpdateRequest 0x1201: version, length, crc
  S->>F: acceptOpen
  F->>K: mở kho, giữ chỗ
  S-->>C: OK, session
  loop khối 1 tới hết ảnh, mỗi lúc một khối
    C->>S: FwDataRequest 0x1202: session, block, data
    S->>F: acceptBlock
    F->>K: ghi khối
    S-->>C: OK, block
  end
  C->>S: FwDataRequest khối 0
  F->>K: đọc lại cả ảnh, kiểm CRC
  S-->>C: OK, 0
  C->>S: FwUpdateApply 0x1204
  S-->>C: OK, trả lời ngay
  F->>K: áp dụng ảnh
  Note over F: đặt version mới, rồi phiên về Idle
  S-)P: FwUpdateApplyNotify 0x3204: kết quả, version
  Note over F: restartDevice: chỉ ghi log
  loop mỗi 2 giây tới khi Idle
    C->>S: FwUpdateStatus 0x1205
    S-->>C: Ongoing hoặc Idle
  end
  C->>S: getdeviceinfo 0x1401
  S-->>C: fwVersion
  Note over C: đúng version vừa gửi thì thành công
```

**Luật chính:**

- **Chỉ nhận version mới hơn.** Version bằng hoặc thấp hơn bản đang chạy bị từ chối bằng `VersionInvalid`.
- **Một phiên có 5 phút**, tính từ lúc mở kho xong; không gói nào làm mới hạn. Hạn áp cho việc truyền, kiểm CRC và chờ lệnh áp dụng; việc áp dụng đang chạy không bị cắt. Khóa `session_timeout_s` đổi được. Client chạy lại giữa chừng phải chờ hết hạn của phiên cũ.
- **Kho mỗi lúc một bên dùng.** Gói tới khi kho đang bận vì việc của cùng phiên thì bị bỏ, client gửi lại.
- **Mất gói:** client gửi lại, tối đa 3 lần mỗi bước. Server chỉ ghi đúng khối đang chờ, và báo khối đó khi nhận khối khác. Gửi lại request mở phiên thì nhận lại cùng `session` nếu chưa có khối nào được ghi.
- **Version được đặt trước khi phiên về Idle**, nên client thấy `Idle` là hỏi được version mới. Nếu riêng việc đặt version bị lỗi sau khi ảnh đã áp dụng thì có dòng log ERROR và `getdeviceinfo` còn trả version cũ.
- **Notify gửi một lần cho mỗi peer online**, không bảo đảm tới nơi và chỉ để hiển thị. Client kết luận bằng version.
- **Khởi động lại là chỗ chờ:** `FirmwareMgmt::restartDevice()` chỉ ghi log. Trước khi làm thật phải xem lại ba điểm ở `DE-XUAT-KT-fw-update-v2.md` §5.5.
- **Dừng hệ thống lúc đang áp dụng:** việc đang chạy được chờ tới xong; việc còn trong hàng đợi bị bỏ và peer nhận `ApplyFail`.

**Giới hạn tốc độ.** Mỗi lúc chỉ một khối trên đường truyền, nên tốc độ bằng cỡ khối chia cho thời gian một lượt gửi và chờ. Đo ngày 28/12/2026 trên WSL, qua `127.0.0.1`, kho ở `/tmp`: khoảng 266 khối mỗi giây.

| Cỡ khối | Trong 5 phút truyền được khoảng | Căn cứ |
|---|---|---|
| 1024 byte (mặc định) | 80 MB | tính từ tốc độ đo |
| 2020 byte (tối đa) | 160 MB | tính, giả định số khối mỗi giây không đổi; chưa đo |

⚠️ Vì vậy với cấu hình mặc định, ảnh gần `max_image_mb = 128` không truyền kịp: client làm lại 3 lần rồi báo thất bại sau khoảng 20 phút. Ảnh lớn thì tăng `session_timeout_s` ở server hoặc `block_size` ở client. Khối trên khoảng 1440 byte bị cắt mảnh IP trên mạng có MTU 1500.

**Rủi ro còn mở (G5).** Lang chấp nhận các rủi ro này khi app mẫu nghe `127.0.0.1` và kho chỉ ghi file (QĐ-071). Đó vẫn là mặc định; nghe ra ngoài thì theo điều kiện của QĐ-102 bên dưới.

- ⚠️ **Không xác thực, ảnh không có chữ ký.** Ai gửi được gói tới cổng đều nạp được ảnh; CRC-32 chỉ phát hiện lỗi truyền.
- ⚠️ **Chiếm phiên.** Một bên mở phiên rồi giữ thì bên khác nhận `Busy` tới 5 phút, và kẻ phá mở lại được phiên mới.
- ⚠️ **Notify giả, reply không kiểm nguồn (F17).** App chỉ hiển thị notify, không dựa vào nó để quyết định.
- Các rủi ro về danh sách peer: §4.11. Bảng đầy đủ: `DE-XUAT-KT-fw-update-v2.md` §12.1.

**Ba điều kiện dừng.** Gặp điều kiện 1 hoặc 2 thì phải đưa lại bảng rủi ro cho Lang và xử lý trước:

1. **Mở cổng ra ngoài `127.0.0.1`.** Lang đã duyệt ngày 30/12/2026 (QĐ-102), chỉ với các biện pháp bắt buộc ở §4.12, khóa `allow_network` bên dưới, và khi hai board nằm trên mạng riêng, IP cố định. Khác điều đó thì điều kiện này còn nguyên.
2. **Dùng kho cài đặt thật**, kể cả khi vẫn chỉ nghe `127.0.0.1`: mọi tài khoản trên cùng máy đều gửi được gói tới cổng.
3. **Nối phần cứng thật, hoặc dùng kho firmware thật: phải có xác thực trước** (QĐ-102). Xác thực gói kèm chống phát lại, mã hóa và chữ ký ảnh là đề xuất riêng, chưa làm.

`server` nghe ngoài loopback thì chỉ nạp chức năng firmware khi `[fwupdate]` có `allow_network = true`; thiếu thì tắt và in lý do.

**Không xếp được việc đọc ảnh ở phía client** (`runBlocking` trả 0: pool đã dừng, đầy hoặc không có) là `FwOutcome::Internal`, không phải lỗi file ảnh. Khi API đang dừng, `platform/api` đổi `Internal` thành `NEMGMT_ERR_CANCELLED`.

⚠️ `FileFirmwareStore` không cài gì vào máy nhưng vẫn báo áp dụng thành công, và có dòng WARN lúc nạp và mỗi lần áp dụng. Thiết bị thật phải đưa kho riêng vào `FirmwareConfig::store`.

Mỗi thư mục kho chỉ cho một tiến trình dùng: `FileFirmwareStore::open()` khóa thư mục bằng `flock`; tiến trình thứ hai không nạp được chức năng firmware và không chạm file nào của tiến trình đầu.

### 4.10 Đo CPU và RAM

> Trạng thái: **đã hiện thực** (QĐ-062, QĐ-063; code `32828b9`, `f9ac5da`), Lang duyệt cuối 25/12/2026 (QĐ-064). Hàm load theo QĐ-066 (code `be3fb1b`).
> Chi tiết: `docs/DE-XUAT-KT-performancemgmt.md`, `docs/DE-XUAT-KT-module-load.md`.

Server có một thread đo CPU và RAM của **toàn máy** mỗi 30 giây và giữ 16 lượt gần nhất trong RAM. Client hỏi mỗi 60 giây, server trả lượt mới nhất, client in một dòng log.

```mermaid
flowchart TB
  PC["client: PerfPollCommand<br/>hỏi mỗi 60 s, in log"]
  subgraph SV["Tiến trình server"]
    A["main"]
    subgraph L1["Layer bản tin: message, messaging"]
      R["MessageRouter, PerfMessages"]
      LD["PerformanceFeature<br/>load, stop, unload"]
    end
    subgraph L2["Layer command"]
      Q["PerfQueryCommand<br/>sống một callback"]
    end
    subgraph L3["Layer performancemgmt"]
      M["PerformanceMgmt<br/>id và danh sách counter,<br/>16 bản chụp gần nhất"]
      T["Thread thu thập<br/>mỗi 30 s"]
    end
    subgraph L4["Layer nguồn số liệu"]
      I["ICounterSource"]
      S1["CpuUsageSource<br/>/proc/stat"]
      S2["MemorySource<br/>/proc/meminfo"]
    end
  end
  PC <-->|"PERF_GET 0x1301 / 0x2301"| R
  A -->|"loadPerformance(cfg)"| LD
  LD -->|"Init, Stop, Reset"| M
  LD -.->|"đăng ký handler"| R
  R -->|"create"| Q
  Q -->|"latest()"| M
  T -->|"công bố bản chụp"| M
  T -->|"collect()"| I
  I -.-> S1
  I -.-> S2
```

**Các layer** (QĐ-059):

| Layer | Làm | Không làm |
|---|---|---|
| `message`, `messaging` | mã hóa, giải mã, kiểm độ dài, tạo command cho request; load chức năng và đọc cấu hình ở file riêng (§3) | không giữ số liệu, không dựng reply, không biết ý nghĩa counter |
| `command` | server: lấy bản chụp, dựng reply. Client: giữ timer, gửi request, bỏ giá trị vô lý, giao kết quả cho app | không giữ số liệu, không đọc `/proc`, không thấy `ICounterSource` |
| `performancemgmt` | định nghĩa id, tên, đơn vị counter; giữ thread, chu kỳ và lịch sử | không biết worker, transport, bản tin |
| Nguồn số liệu (cùng thư mục module) | đọc và tính một nhóm counter | không biết chu kỳ, ai hỏi, hay định dạng trên dây |

#### Sơ đồ lớp

Đối chiếu với header tại `main` `f9ac5da`; phần load theo `be3fb1b`. Chỉ vẽ thành viên cần để hiểu; bốn khung là bốn layer trong bảng trên.

```mermaid
classDiagram
  direction TB

  class ICommand {
    <<interface>>
    onStart() onMessage() onTimeout()
    onReplyTimeout()
  }

  namespace Layer1_message_messaging {
    class PerformanceFeature {
      <<hàm tự do>>
      loadPerformance(PerformanceConfig) LoadResult
      stopPerformance() unloadPerformance()
    }
    class PerformanceConfig {
      enabled, module
    }
    class PerformanceIni {
      <<hàm tự do>>
      readPerformanceIni(path, enabled, intervalMs) bool
    }
    class PerfMessages {
      <<hàm tự do>>
      registerPerfMessages() hai phía
      registerPerfResponder() bool, server
    }
    class PerfMsgIds {
      <<hằng số>>
      MSG_PERF_GET_ID = 0x1301
      MSG_PERF_GET_REPLY_ID = 0x2301
    }
    class PerfGetRequest {
      không có VALUE
    }
    class PerfGetReply {
      kPerfReplyMaxEntries = 64
      sampleSeq() ageMs() intervalMs()
      entries() vector~PerfEntry~
      setSample() add(id, value) bool
    }
    class PerfEntry {
      id, value
    }
  }

  namespace Layer2_command {
    class PerfQueryCommand {
      server: trả lời rồi kết thúc
      static_assert kPerfMaxCounters không quá kPerfReplyMaxEntries
    }
    class PerfPollCommand {
      client: sống tới khi dừng app
      -PerfPollConfig mConfig
      -SampleCallback mOnSample
    }
    class PerfPollConfig {
      periodMs, replyTimeoutMs
    }
    class PerfPollSample {
      seq, ageMs, intervalMs
      values: vector~PerfEntry~
    }
    class PerfPollResult {
      <<enum>>
      Ok, Timeout, SendFailed, BadReply
      Cancelled: chỉ PerfGetCommand
    }
  }

  namespace Layer3_performancemgmt {
    class PerformanceMgmt {
      <<static>>
      +Init(PerfMgmtConfig) bool
      +Stop() Reset()
      +latest() bản chụp mới nhất
      +history() từ cũ tới mới
      -thread thu thập
    }
    class PerfMgmtConfig {
      intervalMs, historySize
      sources, rỗng là CPU và RAM
    }
    class PerfSnapshot {
      seq, sampledAt, intervalMs
      values: vector~PerfValue~
    }
    class PerfValue {
      id, valid, value
    }
    class PerfCounterIds {
      <<hằng số, hàm tra>>
      kPerfCpuUsage = 1
      kPerfRamUsed = 2
      kPerfRamTotal = 3
      kPerfMaxCounters = 64
      perfCounterName(id) perfCounterUnit(id)
    }
  }

  namespace Layer4_nguon_so_lieu {
    class ICounterSource {
      <<interface>>
      name() ids()
      collect(out)
    }
    class CpuUsageSource {
      /proc/stat, giữ lần đọc trước
    }
    class MemorySource {
      /proc/meminfo
    }
  }

  class server_cpp {
    <<app>>
  }
  class client_cpp {
    <<app>>
    printPerf() in log
  }

  ICommand <|-- PerfQueryCommand
  ICommand <|-- PerfPollCommand
  ICounterSource <|.. CpuUsageSource
  ICounterSource <|.. MemorySource

  PerfMessages ..> PerfQueryCommand : tạo khi PERF_GET
  PerfMessages ..> PerfGetRequest
  PerfMessages ..> PerfGetReply
  PerfGetRequest ..> PerfMsgIds
  PerfGetReply ..> PerfMsgIds
  PerfGetReply *-- PerfEntry

  PerfQueryCommand ..> PerformanceMgmt : latest()
  PerfQueryCommand ..> PerfGetReply : dựng
  PerfQueryCommand ..> PerfCounterIds : trần 64
  PerfPollCommand ..> PerfGetRequest : gửi
  PerfPollCommand ..> PerfCounterIds : kiểm giá trị
  PerfPollCommand *-- PerfPollConfig
  PerfPollCommand ..> PerfPollSample : giao cho callback
  PerfPollCommand ..> PerfPollResult : giao cho callback

  PerformanceMgmt ..> PerfMgmtConfig : Init nhận
  PerformanceMgmt o-- PerfSnapshot : 16 lượt
  PerformanceMgmt ..> ICounterSource : chỉ thread thu thập gọi collect
  PerfSnapshot *-- PerfValue
  PerfMgmtConfig *-- ICounterSource
  CpuUsageSource ..> PerfCounterIds
  MemorySource ..> PerfCounterIds

  PerformanceFeature ..> PerformanceConfig : nhận
  PerformanceFeature ..> PerformanceMgmt : Init, Stop, Reset
  PerformanceFeature ..> PerfMessages : registerPerfResponder
  PerformanceConfig *-- PerfMgmtConfig

  server_cpp ..> PerformanceIni
  server_cpp ..> PerformanceFeature : load, stop, unload
  client_cpp ..> PerformanceIni
  client_cpp ..> PerfPollCommand : tạo
  client_cpp ..> PerfMessages
  client_cpp ..> PerfCounterIds
```

- **Phụ thuộc một chiều:** `performancemgmt` không include gì của `message`, và ngược lại. Trần 64 vì vậy có hai hằng số; `static_assert` trong `PerfQueryCommand.cpp` giữ chúng khớp nhau.
- **Client không có module:** nó chỉ dùng `PerfCounterIds.h` để biết counter nào là gì.
- **Command không thấy nguồn số liệu:** `PerfMgmtConfig.h` chỉ phần load và app cần.

#### Luồng chính

```mermaid
sequenceDiagram
  participant T as Thread thu thập
  participant M as PerformanceMgmt
  participant Q as PerfQueryCommand
  participant C as Client

  T->>M: lượt 1: có RAM, chưa có CPU
  Note over T: chờ 1 s
  T->>M: lượt 2: đủ RAM và CPU
  loop mỗi 30 s
    T->>T: đọc /proc, ngoài khóa
    T->>M: công bố bản chụp mới
  end
  loop mỗi 60 s
    C->>Q: PERF_GET
    Q->>M: latest()
    M-->>Q: bản chụp mới nhất
    Q-->>C: seq, tuổi mẫu, counter có giá trị
    Note over C: in một dòng log
  end
```

- **Counter chưa có giá trị thì không nằm trong reply.** Server vẫn trả lời, reply có thể rỗng.
- **Thêm counter:** một id ở `PerfCounterIds.h`, một nguồn, một dòng trong `PerformanceMgmt.cpp`. Không đổi định dạng bản tin. Muốn app gọi được tên counter thì thêm `NEMGMT_PERF_ID_*` trong `include/nemgmt_define.h` và một dòng `static_assert` trong `platform/api/ApiQuery.cpp`; không thêm thì app vẫn nhận được id và giá trị.
- Lịch sử 16 lượt chỉ đọc được trong tiến trình server và mất khi khởi động lại.
- ⚠️ **Rủi ro còn mở (G5):** không xác thực, ai gửi được gói tới server đều đọc được tải của máy. Mặc định chỉ nghe `127.0.0.1`; nghe ra ngoài thì theo §4.12.
- **Hỏi một lần:** `PerfGetCommand` gửi một `PERF_GET`, trả một kết quả rồi kết thúc; `platform/api` và `cmdline` dùng nó. Dừng hệ thống trước khi có kết quả thì báo `PerfPollResult::Cancelled`; `PerfPollCommand` không phát giá trị này.

### 4.11 Quản lý peer (`platform/peermgmt`)

> Trạng thái: **đã hiện thực** (QĐ-071; code `acab153`..`f04d42c`), chờ duyệt cuối. Thay `PeerMonitor` và `CCCommand::Peer`.
> Chi tiết: `docs/DE-XUAT-KT-peermgmt.md`, `docs/LLD-peermgmt-module.md`, `docs/LLD-peermgmt-worker.md`.

Module trả lời ba câu hỏi: tiến trình này là ai, peer nào đang online, và một peer được biểu diễn thế nào mà không lộ địa chỉ cho command. Cả client và server dùng chung một module, một luật.

```mermaid
flowchart TB
  APP["App: server, client<br/>gọi load, stop, unload<br/>hỏi peer có online"]
  subgraph L1["Layer messaging"]
    LD["PeerFeature, PeerIni<br/>đọc cấu hình, nạp, dừng"]
    PM["MessageRouter, PeerMessages<br/>giải mã, tạo đối tượng peer,<br/>trả lời heartbeat trên thread nhận"]
  end
  subgraph L2["Layer thực thi"]
    HB["command: HeartbeatCommand<br/>GetDeviceInfoCommand<br/>GetDeviceInfoResponderCommand"]
    WK["worker<br/>giữ nguồn gốc của request, ctx.reply"]
  end
  subgraph L3["Module peermgmt"]
    MG["PeerMgmt<br/>Init, Stop, Reset"]
    LO["LocalPeerMgmt<br/>peer_id, firmware version của mình"]
    RE["RemotePeerMgmt<br/>danh sách peer online,<br/>thread kiểm tra 5 giây"]
    IP["IPeer"]
    UD["UdpPeer"]
    FI["FifoPeer"]
  end
  subgraph L4["Layer dưới"]
    TR["transport<br/>PeerAddress.h: đổi địa chỉ"]
  end
  APP --> LD
  APP -->|"startHeartbeat"| HB
  APP -->|"findByAddress"| RE
  LD --> MG
  LD -->|"load"| LO
  LD -->|"đăng ký bản tin, handler"| PM
  PM -->|"heartbeatSeen"| RE
  PM -->|"đọc peer_id của mình"| LO
  PM -->|"createFromRequest"| WK
  PM -->|"dựng"| UD
  PM -->|"dựng"| FI
  HB --> LO
  HB -->|"heartbeatSeen"| RE
  WK -->|"chỉ IPeer.h"| IP
  MG --> RE
  MG --> LO
  RE --> IP
  UD -.->|"hiện thực"| IP
  FI -.->|"hiện thực"| IP
  UD --> TR
  FI --> TR
```

**Các lớp:**

| Lớp | Việc |
|---|---|
| `IPeer` | Lớp trừu tượng của đầu kia: loại, `peer_id` (0 là chưa biết), `info()` để log, `sameAddress()`, `sendable()`. Kênh và địa chỉ gửi là `protected`, chỉ `MessageRouter` đọc được. Cầm qua `PeerPtr`, không đổi sau khi chia sẻ |
| `UdpPeer`, `FifoPeer` | Mỗi transport một lớp cụ thể. `FifoPeer` chỉ nhận địa chỉ `transport` đã cấp, không nhận đường dẫn thô từ gói |
| `LocalPeerMgmt` | `peer_id` nạp một lần lúc khởi động; firmware version cập nhật lại được bằng `setFwVersion` (`loadFirmware` và `FirmwareMgmt::apply` gọi, §4.9) |
| `RemotePeerMgmt` | Danh sách peer đầu xa: `heartbeatSeen`, `listOnline`, `find`, `findByAddress` |
| `PeerMgmt` | Khởi động, dừng, xóa dữ liệu của cả module |

**Các layer** (QĐ-059):

| Layer | Làm | Không làm |
|---|---|---|
| `message` | định dạng heartbeat và `getdeviceinfo`, kiểm độ dài, có hàm phân tích JSON | không phân tích JSON trên thread nhận; không biết danh sách peer |
| `messaging` | giải mã, tạo đối tượng peer, trả lời heartbeat kèm một lời gọi `heartbeatSeen`; load và đọc cấu hình ở file riêng (§3) | không giữ danh sách peer, không quyết online hay offline |
| `command` | gửi heartbeat định kỳ; hỏi và trả lời `getdeviceinfo` | không giữ danh sách, không xử lý địa chỉ |
| `worker` | giữ nguồn gốc của request, gửi reply về đúng nơi | không biết loại peer, không include `transport` |
| `peermgmt` | giữ danh sách và mọi luật của nó, thông tin của chính mình, thread kiểm tra | không giải mã bản tin, không mở socket, không gọi `messaging`, `command`, `worker` hay module firmware |

Trả lời heartbeat là việc duy nhất chạy trên thread nhận mà không qua command, để không tạo một command cho mỗi gói.

#### Luồng heartbeat

```mermaid
sequenceDiagram
  participant HC as HeartbeatCommand (client)
  participant CR as RemotePeerMgmt (client)
  participant SM as PeerMessages (server, thread nhận)
  participant SR as RemotePeerMgmt (server)
  participant TH as Thread kiểm tra (mỗi bên một thread)
  loop mỗi chu kỳ, mặc định 5 giây
    HC->>SM: heartbeat 0x1001, peer_id của client
    SM->>SR: heartbeatSeen(peer_id, peer của bên gửi)
    alt module đang chạy
      Note over SR: thêm hoặc cập nhật dòng, đầy thì không nhận peer mới
      SM-->>HC: reply 0x2001, peer_id của server
      HC->>CR: heartbeatSeen(peer_id của server, địa chỉ đang theo dõi)
    else đã dừng hoặc chưa nạp
      Note over SM: không trả lời
    end
  end
  loop 5 giây một lần
    TH->>SR: xóa dòng quá 3 chu kỳ
    TH->>CR: xóa dòng quá 3 chu kỳ
  end
```

**Luật của danh sách:**

- **Có trong danh sách nghĩa là online.** Peer online khi heartbeat gần nhất còn trong 3 chu kỳ (mặc định 15 giây). Quá hạn thì các hàm hỏi bỏ qua ngay, thread kiểm tra xóa sau (tối đa 5 giây). Không lưu trạng thái offline, không có thông báo vào ra; bên cần biết thì hỏi.
- **Mỗi `peer_id` một dòng, mỗi địa chỉ một dòng.** Peer cũ đổi địa chỉ thì cập nhật dòng của nó. Cùng địa chỉ mà `peer_id` mới nghĩa là tiến trình đó đã khởi động lại: thay dòng cũ, làm được cả khi danh sách đầy.
- **Giới hạn** mặc định 256 dòng, cấu hình 1..4096. Đầy thì không nhận peer mới; peer đã có vẫn được cập nhật, và heartbeat vẫn được trả lời.
- **Phía gửi** ghi địa chỉ nó đang theo dõi, không lấy từ nguồn của gói reply. App hỏi "server có online không" bằng `RemotePeerMgmt::findByAddress(*to)`.
- **Khóa lá:** danh sách và thông tin của mình có hai khóa riêng; trong khóa không log, không gọi module khác. Chi tiết: `DESIGN-worker-event.md` §6.

**`getdeviceinfo`** (`0x1401`/`0x2401`): reply là một object JSON, hiện là `{"fwVersion":"1.2.3"}`, hoặc `{}` khi chưa biết version. Server trả lời mọi bên gửi, kể cả bên chưa có trong danh sách. JSON được phân tích trong command trên thread worker, không ném exception. `client` hỏi mỗi lần thấy server online trở lại và in version.

**Rủi ro còn mở (G5).** Lang chấp nhận các rủi ro này khi cổng chỉ nghe `127.0.0.1` (QĐ-071), và khi nghe ra ngoài theo điều kiện của QĐ-102 (§4.12). Heartbeat không có xác thực và `peer_id` không phải bí mật.

- ⚠️ **Peer giả.** Ai gửi được gói tới cổng đều có thể làm dòng của một peer thật bị đổi, bị thay hoặc bị xóa tới heartbeat kế tiếp của peer đó.
- ⚠️ **Danh sách bị làm đầy.** Phía server: client mới không vào được danh sách. Danh sách phía client cũng có thể bị làm đầy; khi đó client không ghi được server và báo sai là offline. Trạng thái online chỉ để tham khảo, không dùng làm quyết định an toàn. Khi nghe ra ngoài, lọc nguồn (§4.12) chặn gói từ địa chỉ ngoài danh sách, nhưng không chặn được địa chỉ giả.
- ⚠️ **Địa chỉ nguồn giả:** reply đi tới máy không liên quan. Reply của `getdeviceinfo` dài hơn request, nên phải xem lại trước khi thêm trường vào JSON.
- ⚠️ **Reply không kiểm nguồn (F17).** Command không còn biết reply đến từ địa chỉ nào, chỉ TID bảo vệ. Đã xem lại ở QĐ-102: lọc nguồn theo kênh (§4.12) giảm rủi ro này, chưa hết vì địa chỉ nguồn giả được.
- Hai đầu cấu hình `heartbeat_period_s` khác nhau nhiều thì peer vào ra danh sách liên tục. Không có kiểm tra tự động.

**Điều kiện dừng:** việc nghe trên địa chỉ khác `127.0.0.1` đã được Lang duyệt có điều kiện (QĐ-102, §4.12); ngoài các điều kiện đó thì phải đưa lại bảng rủi ro (`DE-XUAT-KT-peermgmt.md` §8) cho Lang. Cũng phải đưa lại trước khi dùng kho cài đặt firmware thật. `peer_id`, `requestPeer()` và `sameAddress()` không phải là xác thực. "Chỉ nghe `127.0.0.1`" cũng không phải tin cậy hoàn toàn: mọi tài khoản trên cùng máy đều gửi được gói.

### 4.12 API công khai, `cmdline` và cấu hình mạng

> Mô tả code trên `main` tại `6883e8b` (QĐ-102); riêng `platform/shell` và menu của `cmdline` tại `d42aac5` (QĐ-106, QĐ-107). ⚠️ Chưa kiểm: `bitbake`/`petalinux-build` với recipe mới, và chạy trên hai board thật (Lang làm).
> Chi tiết: `docs/DE-XUAT-KT-api-cmdline.md`, `docs/LLD-api-cmdline.md`; riêng `platform/shell` và menu của `cmdline`: `docs/LLD-shell-cmdline.md`.

`platform/api` cho app ngoài gọi các lệnh phía client qua API C (`NEMGMT_API_*`), không cần biết worker, command hay bản tin. App chỉ cần ba header trong `include/` và `libnemgmt.a`.

| Layer | Làm | Không làm |
|---|---|---|
| `cmdline` | một menu duy nhất (21 lệnh và Quit), handler của từng lệnh, đọc đầu vào an toàn (Ctrl-C, hết đầu vào), chờ và in kết quả, mã thoát | không include module nào của `platform/` ngoài `shell`, không giữ luật của lệnh |
| `platform/shell` | in menu, chọn dòng, gọi handler, chuyển menu (có hỗ trợ menu con, `cmdline` không dùng); đọc dòng qua hàm app đăng ký | không gọi API, không xử lý signal, không quyết mã thoát; chỉ dùng trên một thread |
| `platform/api` | khởi động và dừng đúng thứ tự, đổi tay nắm sang `PeerPtr`, tạo command, đổi kết quả sang struct C, chặn exception | không gửi gói, không đặt timer, không quyết online, không áp luật firmware |
| `messaging` | thêm: đọc `[network]`, lọc địa chỉ nguồn theo kênh | không biết có `api` |
| `command` | thêm: `DeviceRequestCommand` cho cả 15 lệnh thiết bị, `PerfGetCommand` hỏi một lần | không biết có `api` |

#### Vòng đời

```mermaid
stateDiagram-v2
  state "Chưa init" as U
  state "Đang init" as I
  state "Chạy" as R
  state "Đang dừng" as S
  [*] --> U
  U --> I: NEMGMT_API_init
  I --> R: xong
  I --> U: hỏng, đã dọn sạch
  R --> S: NEMGMT_API_deinit
  S --> U: hết lời gọi đang vào, đã dừng hết
```

- **Mỗi tiến trình một bản.** `init` và `deinit` gọi từ thread `main`.
- **Thứ tự `deinit`:** từ chối lời gọi mới và chờ các lời gọi đang vào ra hết; `MessageRouter::Stop`; `stopPeerMgmt`; `WorkerManagement::Shutdown`; `MessageRouter::Close`; `unloadPeerMgmt`; `MessageRouter::Reset`; xóa bảng tay nắm; `LogClose`. Sau đó `init` lại được.
- **Đúng một callback** cho mỗi lời gọi trả `NEMGMT_OK`, kể cả khi dừng (mã "bị hủy"). Không còn callback nào sau khi `deinit` trả `NEMGMT_OK`. Luật thread của callback: `DESIGN-worker-event.md` §6, §7.
- **Trạng thái online chỉ có hàm hỏi**, đúng luật ở §4.11.
- **Giới hạn:** tối đa 64 peer (`NEMGMT_MAX_PEERS`). Tiến trình đã dùng platform trực tiếp thì `init` trả `NEMGMT_ERR_NOT_ALLOWED`.
- **Không có file ini:** 2 worker. Không có mục `[log]`: chỉ in lỗi ra stdout.
- **`blocking_threads = 0`:** hàm nâng cấp firmware trả `NEMGMT_ERR_NO_BLOCKING_POOL`, các lệnh khác vẫn chạy.

#### Cấu hình mạng

Mục `[network]` dùng chung cho `server`, `client`, `cmdline`. Không có mục hoặc khóa thì dùng mặc định trong bảng, tức là chỉ loopback; `server` và `client` có file ini mà thiếu mục này thì in một dòng báo. Mọi app kiểm mọi khóa, kể cả khóa mình không dùng: giá trị sai hoặc khóa lạ thì app báo lỗi và thoát mã 1. Tham số của `NEMGMT_API_init` (với `cmdline` là `-s`, `-l`) thắng file ini.

| Khóa | Bên đọc | Mặc định |
|---|---|---|
| `local_ip`, `local_port` | cả ba | `127.0.0.1`; `server` 3388, `client` 3399, `cmdline` 3400 |
| `server_ip`, `server_port` | `client`, `cmdline` | `127.0.0.1`, 3388 |
| `allowed_clients` (tối đa 32 địa chỉ, trên một dòng) | `server` | trống |

**Lọc địa chỉ nguồn** làm trong `MessageRouter`, theo từng kênh UDP, có hiệu lực từ trước khi mở cổng:

- **Không lọc:** `server` nghe loopback mà không có `allowed_clients`.
- **Chỉ cho danh sách** (danh sách trống là chặn hết): `server` so IP với `allowed_clients`; app dùng API và `client` so cả IP và cổng của server.
- `server` nghe ngoài loopback mà thiếu `allowed_clients` thì không khởi động (thoát mã 1).
- `client` và API: `local_ip` là loopback mà server ở ngoài loopback là lỗi cấu hình, phải đặt `local_ip`.

⚠️ **Lọc IP không phải là xác thực.** Nó không chặn được kẻ giả địa chỉ nguồn.

**Bốn rủi ro Lang đã chấp nhận (QĐ-102)**, cho hai board trên mạng riêng, IP cố định, khi `server` chưa nối phần cứng và kho firmware chỉ ghi file:

1. Máy cùng mạng giả được IP thì RESET, SET_GPIO được ngay bằng một gói, và phát lại được gói cũ.
2. Ai bắt được gói thì đọc được hết, kể cả ảnh firmware.
3. Firmware không xác thực nguồn gốc: khi bật, kẻ nghe được mạng nạp được ảnh của họ.
4. Máy cùng mạng làm nghẽn được server, làm giả được notify và trạng thái online.

Bảng đầy đủ: `DE-XUAT-KT-api-cmdline.md` §6.3. Đổi một trong các giả định trên thì theo điều kiện dừng ở §4.9.

## 5. Các module khác

Kiểm lại trên code tại `main` `14bf56c` (2026-12-18); riêng số dòng của `nemgmt.h` là sau QĐ-026 (đã bỏ include `transport/IConnection.h`). Các module này chưa đưa vào mô hình worker mới; `server`, `client` và `tests/` không gọi tới module nào khác trong số này; các app đó chỉ kéo header qua `nemgmt.h` (`state/State.h`, `ini/ConfigLoad.h` luôn được include ở `nemgmt.h:11`–`12`), và các module vẫn được gom vào `libnemgmt.a`. Riêng `ini/inicpp.h` đang được dùng: `loadWorkerConfig` (`platform/worker/WorkerConfig.cpp`) và `CCIni::loadLogConfig` (`platform/ini/LogIni.h`; `server` và `client` gọi qua `include/app_log_config.h`, `cmdline` qua `platform/api`), và `ini/IniSection.h` (namespace `CCIni`: mở file, tìm mục, đọc số và bool) mà `readPeerIni`, `readFirmwareIni`, `readFwClientIni`, `readPerformanceIni`, `readNetworkIni` (`platform/messaging`) và `LogIni.h` dùng. `json/json.hpp` được `platform/message/GetDeviceInfoReply.cpp` dùng (§4.11), chỉ phần header. (Phần tích hợp MQTT/oneM2M/REST đã bỏ khỏi dự án này: các module `restclient`, `restapi`, `mqttclient`, `mqttm2mmessage`, `mqttsession`, `mqtt_bk`, `mqtt` không còn trong cây nguồn.)

| Module | Vai trò | Hiện trạng |
|---|---|---|
| `node/` | `NodeManagement` (singleton `getInstance`/`initialize`) quản lý node local/remote, vai trò `SERVER_NODE`/`CLIENT_NODE`; thread `NORMAL_PTHREAD` gọi `nodesStatusControl()` mỗi 1 s (`usleep`) | Khung, không ai dùng: `start()` có (`node_management.cpp:39`) nhưng trong repo không chỗ nào gọi; gửi register/heartbeat còn là comment (`:122`, `:125`). ⚠️ `nodesStatusControl` dùng `it_next` chưa khởi tạo rồi `++it_next` (`:107`, `:111`): hành vi không xác định khi map có phần tử; xoá node CLIENT khỏi map mà không `delete` (`:116`) |
| `state/` | State pattern: `IState`, `StateContext` (giữ `unique_ptr<IState>`), `LoadingState` đọc config; ID: LOADING/CONFIGURE/PROCESSING/FINISH (`StateDefine.h`) | Mới có `LoadingState`, `stateHandle()` rỗng; không app nào còn tạo `LoadingState` (`client` đã bỏ). ⚠️ Lỗi 16 (§7) |
| `ini/` | `DbLoadingConfig` bọc `inicpp.h` | ⚠️ Không bao giờ load, `getValue` lỗi (lỗi 15, §7) |
| `json/` | `jsonGetStringField`, `sdkJsonGetInfoMsg` (nlohmann/json, `json.hpp` trong thư mục) | `json.hpp` được `platform/message` dùng cho `getdeviceinfo` (§4.11) |

## 6. Các ứng dụng và build

```bash
make -C tests test     # cách đang dùng (trong WSL): build và chạy bộ test
make                   # ở thư mục gốc: platform → client, server, cmdline
```

- Biên dịch: `g++ -std=c++17 -lpthread` (`Makefile.inc`; `tests/Makefile` dùng `-pthread`). Ứng dụng link `-lnemgmt`; `client` thêm `-lstdc++fs` (Makefile của từng app).
- `SUBDIRS` của Makefile gốc là `platform client server cmdline`; ba app chờ `platform`. App mẫu `m2m/` đã bỏ khỏi dự án này (30/12/2026).
- `cmdline/Makefile` chỉ thấy `include/` và `platform/shell/`. `nemgmt.bb` có gói riêng `nemgmt-cmdline`, và cài ba header công khai vào gói `-dev`. ⚠️ Chưa chạy `bitbake` với recipe này.
- `make` ở thư mục gốc (chạy được cả với `-j`) build thư viện, `server`, `client` và `cmdline` bằng Makefile riêng của từng app (Long kiểm 30/12/2026, commit `6883e8b`). `make -C tests apps-check` kiểm cú pháp `server/server.cpp`, `client/client.cpp` và các file của `cmdline/` (`-fsyntax-only`); `make -C tests demo` build ba app thành `demo_server`, `demo_client`, `demo_cmdline` trong thư mục `BUILD` mà make in ra (chạy từ `/mnt/...` thì nằm trong `~/.cache/nemgmt/tests-build/`). Hai cách này không qua Makefile của từng app.
- `make -C tests test` chạy thêm `api-header-check` (header công khai biên dịch được bằng C99 và C++17) và `api-c-check` (chương trình C link với thư viện). `make -C tests app-run CFG=plain|asan|tsan` chạy các app thật bằng `app_run.sh` rồi `cmdline_run.sh`, trên cổng cố định 3388, 3399, 3400, 3401: mỗi lúc một lượt.
- spdlog là header-only; đường include chỉ gắn cho `SpdLog.o` (`platform/log/Makefile`, `tests/Makefile`), nên app và module khác không thấy spdlog.

| App | Làm gì |
|---|---|
| `server` | `WorkerManagement::Init(cfg)` (6 worker, hoặc file ini ở đối số 1), `MessageRouter::Init()`, `loadPeerMgmt` (trả lời heartbeat và `getdeviceinfo`, giữ danh sách client online, §4.11); `registerCommand<SampleResponderCommand>(MSG_SAMPLE_ID)`, `registerDeviceResponders()` (mọi request đều được trả lời, nhưng chỉ in tối đa 20 request mỗi giây, phần còn lại báo bằng một dòng đếm); nghe UDP, mặc định 127.0.0.1:3388 (`[network]`, §4.12). Nâng cấp firmware: `loadFirmware`, chỉ bật khi cấu hình có `dir` (§4.9). Đo CPU, RAM: `loadPerformance`, mặc định bật (§4.10) |
| `client` | Khởi tạo như `server` (không có `registerCommand`), nghe UDP, mặc định 127.0.0.1:3399 (`[network]`, §4.12); gửi heartbeat tới `server` và in ra khi trạng thái đổi; mỗi lần server online thì hỏi `getdeviceinfo` và in firmware version (§4.11); gửi `SET_GPIO` (`SetGpioCommand`) lúc khởi động rồi mỗi 5 s. Hỏi CPU, RAM của `server` mỗi 60 s bằng `PerfPollCommand` và in log (§4.10). In notify firmware nhận được. Có `--fw` thì chỉ gửi heartbeat và nâng cấp firmware cho `server` rồi thoát (§4.9) |
| `cmdline` | Một menu tương tác, 21 lệnh và Quit (số 22), gửi các lệnh ở §4.12 tới `server`, thường ở board khác; nghe UDP, mặc định 127.0.0.1:3400. `cmdline [-c file.ini] [-s ip[:port]] [-l ip[:port]]`. Hỏi lại trước khi save, clear, nâng cấp firmware và reset. Đọc được lệnh từ pipe: gặp dòng sai thì dừng, thoát mã 1. Ctrl-C thoát mã 130 |

`server` và `client` nhận một file ini ở đối số 1, `cmdline` nhận bằng `-c`: mục `[log]` cho ghi log (§4.8, mẫu ở `server/log.example.ini`), `[network]` cho địa chỉ (§4.12), các mục của từng chức năng ở dưới, phần còn lại cho worker. Không có mục `[log]` thì log ra stdout; riêng `cmdline` chỉ in lỗi.

Nâng cấp firmware (§4.9): mục `[fwupdate]` của file ini. `server`, `client` và API (`cmdline`) dùng chung tên mục, mỗi bên bỏ qua khóa của bên kia. Trong bảng, "`client`" gồm cả API.

| Khóa | Bên đọc | Miền giá trị | Mặc định |
|---|---|---|---|
| `enabled` | `server` | `true`, `false` | `true` |
| `dir` | `server` | đường dẫn tuyệt đối tới thư mục kho | không có; thiếu thì chức năng tắt |
| `version` | `server` | `major.minor.patch` | không có; version đang chạy khi kho còn mới |
| `allow_network` | `server` | `true`, `false` | `false`; phải là `true` thì firmware mới bật khi `server` nghe ngoài loopback |
| `max_image_mb` | `server` | 1–1024 | 128 |
| `session_timeout_s` | `server` | 1–86400 | 300 |
| `reply_timeout_ms` | `client` | 100–600000 | 2000 |
| `open_timeout_ms` | `client` | 100–600000 | 15000 |
| `busy_retries`, `busy_retry_ms` | `client` | 0–100, 100–600000 | 3, 2000 |
| `max_resends` | `client` | 0–100 | 3 |
| `block_size` | `client` | 1–2020 | 1024 |

- `server`: không có file ini hoặc không có `dir` thì firmware tắt. Cấu hình sai, thiếu blocking pool, `PeerMgmt` không bật hoặc không mở được kho thì chỉ chức năng này bị tắt (log ERROR), `server` vẫn chạy. Mẫu `server/server.ini` để cả mục `[fwupdate]` trong comment, nên chạy với file mẫu là firmware tắt. `server` bỏ qua tín hiệu `SIGXFSZ` để giới hạn cỡ file chỉ làm hỏng lần ghi.
- `client [config.ini] --fw <file> <major.minor.patch>`: mục `[fwupdate]` sai thì thoát, không chạy bằng giá trị mặc định.

| Mã thoát của `client --fw` | Nghĩa |
|---|---|
| 0 | Server đã báo đúng version mới |
| 1 | Sai tham số, không khởi động được, hoặc không dùng được file ảnh |
| 2 | Thất bại, kể cả server bận hoặc từ chối version |
| 3 | Không xác nhận được version |
| 130 | Bị ngắt trước khi có kết quả |

Đo CPU, RAM (§4.10) trong `server` và `client`: mục `[performance]` của file ini.

| Khóa | `server` | `client` |
|---|---|---|
| `enabled` | thu thập và trả lời, mặc định `true` | hỏi server, mặc định `true` |
| `interval_s` (1–86400) | chu kỳ thu thập, mặc định 30 | chu kỳ hỏi, mặc định 60 |

- Không truyền file ini, hoặc file không có mục này: dùng mặc định, tức là **bật**.
- Truyền file ini mà không đọc được, hoặc giá trị sai: chỉ chức năng này bị tắt (log ERROR), app vẫn chạy.

Quản lý peer (§4.11) trong `server`, `client`, `cmdline`: mục `[peer]` của file ini.

| Khóa | Miền giá trị | Mặc định | Ý nghĩa |
|---|---|---|---|
| `peer_id` | 1–4294967295 | ngẫu nhiên mỗi lần khởi động | Định danh của tiến trình; không được trùng nhau |
| `heartbeat_period_s` | 3–3600 | 5 | Chu kỳ của luật 3 chu kỳ, và chu kỳ gửi ở phía gửi. **Hai đầu phải đặt bằng nhau** |
| `max_peers` | 1–4096 | 256 | Giới hạn danh sách |
| `fw_version` | `major.minor.patch` | không có | Giá trị ban đầu của firmware version, trả trong `getdeviceinfo`. Firmware bật (§4.9) thì version từ kho thay giá trị này |

- Không truyền file ini, hoặc file không có mục này: dùng mặc định. Không có khóa bật tắt.
- Không đọc được file, hoặc một giá trị sai: `PeerMgmt` không bật (log ERROR), app vẫn chạy nhưng không có heartbeat và `getdeviceinfo`.

Khởi tạo và dừng trong app theo mô hình mới (`server/server.cpp`, `client/client.cpp`):

```cpp
CCLog::LogInit(logCfg);                    // nếu ini có mục [log]; trước khi platform tạo thread
CCWorker::WorkerManagement::Init(cfg);     // TRƯỚC khi tạo command
CCMessaging::MessageRouter::Init();        // cài ISender cho worker
CCMessaging::loadPeerMgmt(peerCfg);        // sau readPeerIni; heartbeat, getdeviceinfo, danh sách peer
// server: readFirmwareIni + CCMessaging::loadFirmware(cfg)        (sau loadPeerMgmt)
// server: readPerformanceIni + CCMessaging::loadPerformance(cfg)
// client: CCMessaging::registerFwUpdateClient(hàm nhận notify)
// registerMessage / registerCommand, rồi openUdp với địa chỉ và bộ lọc nguồn từ readNetworkIni (trả 0: log ERROR, dừng theo thứ tự dưới, thoát mã 1)
// client: to = MessageRouter::udpPeer(channel, ip, port); CCCommand::startHeartbeat(to, {chu kỳ})
// ... chạy tới khi nhận SIGINT / SIGTERM ...
CCMessaging::MessageRouter::Stop();        // 1. không nhận gói mới
// server: CCMessaging::stopPerformance(); CCMessaging::stopFirmware();  (§4.7)
CCMessaging::stopPeerMgmt();               //    dừng thread kiểm tra peer
CCWorker::WorkerManagement::Shutdown();    // 2. giám sát, pool, worker (onShutdown, huỷ command)
CCMessaging::MessageRouter::Close();       // 3. đóng endpoint, join thread nhận
// server: CCMessaging::unloadPerformance(); CCMessaging::unloadFirmware();  (§4.7)
CCMessaging::unloadPeerMgmt();
CCLog::LogClose();                         // 4. ghi hết hàng đợi log, join thread log; mọi nhánh thoát đều gọi
```

Luật của các hàm load (`PeerFeature.h`, `FirmwareFeature.h`, `PerformanceFeature.h`):

- Chỉ gọi trên thread `main`, sau `WorkerManagement::Init` và `MessageRouter::Init`, trước `openUdp`. `loadFirmware` phải sau `loadPeerMgmt`.
- Kết quả: `kOn`; `kOff` khi `enabled = false` (`loadPeerMgmt` không có trường hợp này), với `loadFirmware` thì cả khi không có `dir`; `kFailed` kèm một dòng ERROR. Khi `kFailed`, app chạy tiếp mà không có chức năng đó.
- Load lần hai trả `kFailed` và không đụng tới chức năng đang chạy. Đã `stop…` thì phải `unload…` rồi mới load lại.
- Giữa load và unload, không gọi thẳng `Init()` hay `Reset()` của module.

## 7. Hiện trạng: lỗi và rủi ro đã thấy khi đọc code

Các mục dưới đây đều có trích dẫn vị trí trong code và nên được xác nhận trước khi đưa vào dùng thật.

> Danh sách này lập khi đọc code tại `9bbbcaf`, trước worker-event. Giữ nguyên số thứ tự vì `DESIGN-worker-event.md` dẫn chiếu "lỗi N". Tình trạng tại `ef8cb56`:
> - Lỗi 1–6, 9–11 và lỗi 12 (phần worker) thuộc các thành phần cũ đã bị thay ở bước 1–3 (`TimerManagement`, `ConnectionManagement`, hàng đợi job): không còn áp dụng cho lõi (`DESIGN-worker-event.md` §1, §8, §10). Lỗi 7, 8 đã sửa ở bước 3.
> - Lỗi 12–17 đã kiểm lại trên code tại `main` `14bf56c` (2026-12-18, X15): **vẫn còn**, nhưng chỉ ở các module ngoài lõi (§5) và các app cũ; mỗi mục dưới đây ghi tình trạng hiện tại kèm vị trí. Lõi mới (worker, messaging, transport mới) không mắc các lỗi này.

**Ảnh hưởng trực tiếp tới timeout**

1. **Timer lệch đơn vị.** `MonoticTimer::setExpiredTime` tính deadline bằng **µs** (`getCurrentTimeMics() + interval*1000`), còn `TimerManagement::timerProcessing` so sánh với `getCurrentTime()` tính bằng **ns** (`platform/timer/monotic_timer.cpp`, `platform/timer/ITimer.cpp:117`). Hệ quả: mọi timer hết hạn ngay ở lần quét đầu tiên.
2. **Chu kỳ quét timer là 5 giây.** `PER_TICK_INTERVAL 5000` được nhân `*1000000` (ns), tức 5 s (`ITimer.cpp:79`). Độ phân giải timeout vì vậy là khoảng 5 s.
3. **Timer đã nổ không được giải phóng** khi `mAction != NULL` (rò rỉ bộ nhớ). Nếu command bị `destroy()` trong lúc timer còn chạy, timer sẽ gọi vào command đã bị xoá (use-after-free).
4. **`findAndDeleteTransaction` đảo điều kiện:** viết `if (it == end()) erase(it)` (`ConnectionManagement.cpp:114`). Kết quả: không xoá được entry timeout, và gọi `erase(end())` là hành vi không xác định (UB).
5. **Transaction quá hạn vẫn có thể bị gọi `expired` sau khi reply đã về**, vì entry timeout còn sót lại do lỗi (4). Ngoài ra không có cơ chế huỷ timeout khi command đã bị destroy.
6. **Reply chưa được định tuyến về command** (xem §4.5).

**Bản tin**

7. `IS_MSG_REQ(X)` chỉ kiểm tra bit `0x1000`, nên notify (`0x3000`) cũng bị coi là request. `IS_MSG_REPLY` tham chiếu macro `MSG_BASE_REPLY_ID` không tồn tại. `MSG_SAMPLE_ID = 0x0002` không có bit request, nên `sendMsg` không bao giờ tạo transaction cho bản tin này. Đã sửa ở bước 3.
8. `IIPBaseMessage::decode` đã `ntohs/ntohl` khi lưu, nhưng getter lại `ntohs` thêm lần nữa (đổi byte order hai lần), nên MsgID/Len/TID đọc ra bị sai. Đã sửa ở bước 3.
9. TID chưa có bộ sinh, ứng dụng phải tự đặt.

**Đồng bộ và vòng đời**

10. `Worker::workerProcessing` gọi `mJobs.empty()` / `front()` **ngoài lock** (data race với các hàm `add*Job`).
11. Mọi thread đều polling bằng `usleep` (worker 3 ms, transaction 5 ms, UDP 50 ms), không dùng condition variable hay `epoll`.
12. Singleton không thread-safe khi khởi tạo. `stop()` không join thread.
    *Tình trạng tại `14bf56c`:* lõi đã sửa: `WorkerManagement::Init` dùng `atomic_compare_exchange` trên `shared_ptr` (`platform/worker/worker.cpp:619`), `MessageRouter::Init` dùng cờ atomic (`platform/messaging/MessageRouter.cpp:78`), `TidTable` dùng biến static cục bộ của hàm (`platform/worker/TidTable.cpp:19`); `Worker::stop()` join thread (`worker.cpp:55`). **Còn lỗi** ở module ngoài lõi: `NodeManagement::getInstance`/`initialize` (`platform/node/node_management.cpp:26`) vẫn "kiểm `nullptr` rồi `new`" không lock; `NodeManagement::stop()` chỉ đặt trạng thái, không join. Thread tự `delete` `IThread` của nó khi thoát (`node_management.cpp:15`) trong khi `mThread` vẫn trỏ tới, nên gọi `stop()` sau khi thread đã thoát, hoặc gọi hai lần, là dùng con trỏ đã giải phóng (`:44`).
13. `UDPConnection::~UDPConnection` chỉ đóng fd khi `mFd < 0` (điều kiện bị đảo). `Bind` gặp lỗi thì gọi `abort()`.
    *Tình trạng:* **không còn áp dụng**, lớp `UDPConnection` đã xóa khỏi dự án này (30/12/2026). Lõi mới dùng `UdpEndpoint`, không mắc lỗi này (`open()` lỗi trả `false`, không `abort`).
14. `LogPrint` bỏ qua tham số level (luôn in ra).
    *Tình trạng tại `14bf56c`:* còn nguyên. **Đã sửa ở bước log** (commit `8fa9504`, QĐ-038): `logWrite` lọc theo độ nặng (`platform/log/Log.cpp:133`), mặc định từ INFO trở lên sau `LogInit`. App chưa gọi `LogInit` thì vẫn in mọi mức, theo thiết kế (§4.8).

**Cấu hình**

15. `DbLoadingConfig`: điều kiện load có `&& mIni != nullptr` trong khi `mIni` vừa được gán `nullptr`, nên file ini không bao giờ được load. `getValue()` `return nullptr` cho kiểu `std::string`, gây crash nếu được gọi.
    *Tình trạng tại `14bf56c`:* **còn nguyên** (`platform/ini/DbLoadingConfig.cpp:14`–`17`, `:35`–`41`; `getValue` cũng bỏ giá trị đọc được). Ngoài ra khi `config_path == NULL` thì `mIni` không được khởi tạo mà destructor vẫn đọc nó (`:26`–`31`). Cấu hình worker mới không dùng lớp này (`loadWorkerConfig` trong `platform/worker/WorkerConfig.cpp`).
16. `LoadingState` không khởi tạo `mDbConfig` khi `config_path == NULL`, rồi destructor lại `delete` con trỏ rác.
    *Tình trạng tại `14bf56c`:* **còn nguyên** (`platform/state/LoadingState.cpp:9`–`23`, `LoadingState.h:20` không có giá trị khởi tạo).
17. (Không còn áp dụng: lỗi này chỉ thuộc app `cmdline` cũ; phần tích hợp MQTT/oneM2M/REST đã bỏ khỏi dự án này. Giữ số thứ tự để các dẫn chiếu "lỗi N" không lệch.) File `client/ae.ini` vẫn còn trong cây nguồn.

## 8. Tóm tắt luồng điều khiển

```
main()
 ├─ LogInit(cfg)                → thread log (nếu ini có mục [log])
 ├─ WorkerManagement::Init(cfg) → N thread worker (hàng đợi event + timer heap + sổ giao dịch),
 │                                 blocking pool, thread giám sát
 ├─ MessageRouter::Init()       → cài ISender cho worker
 ├─ loadPeerMgmt(cfg)           → thread kiểm tra peer
 ├─ registerMessage / registerCommand<T>(msgId)
 ├─ [server: loadFirmware(cfg)]    → thread dọn; tắt khi cấu hình không có dir
 ├─ [server: loadPerformance(cfg)] → thread thu thập
 ├─ MessageRouter::openUdp(ip, port, bộ lọc) → UdpEndpoint + thread nhận
 │     gói nhận → MessageRouter::onReceive: lọc địa chỉ nguồn, rồi
 │        reply           → TidTable::find(tid) → event Reply về worker sở hữu
 │        request, notify → makePeer(bên gửi) → handler / createFromRequest<T>
 │                          T gọi ctx.reply(rsp) → về đúng bên gửi, đúng TID
 │        heartbeat       → heartbeatSeen + trả lời ngay trên thread nhận
 ├─ [client: startHeartbeat(to)] → HeartbeatCommand gửi mỗi chu kỳ
 ├─ WorkerManagement::create<T>(...) → event Start → worker dựng T → onStart(ctx)
 │     ctx.sendRequest → TxLedger: tid, gửi, timer ReplyTimeout
 │     reply   → matchReply true        → onMessage
 │     timeout → matchReplyTimeout true → onReplyTimeout
 │     ctx.startTimer → onTimeout;  ctx.runBlocking → onJobResult hoặc onJobTimeout
 │     callback trả CMD_STOP → huỷ timer, sổ xoá tx/job chờ, huỷ command
 ├─ vòng lặp chính (sleep) tới SIGINT / SIGTERM; [client: hỏi findByAddress mỗi giây]
 └─ MessageRouter::Stop(); [server: stopPerformance(); stopFirmware()]; stopPeerMgmt();
    WorkerManagement::Shutdown();
    MessageRouter::Close(); [server: unloadPerformance(); unloadFirmware()]; unloadPeerMgmt(); LogClose();
```
