# Đề xuất kiến trúc hệ thống: API công khai `platform/api`, header `include/`, app `cmdline/`

| | |
|---|---|
| Mã | KT-20261230-01 |
| Người viết | Dũng |
| Ngày | 30/12/2026 |
| Liên quan | Yêu cầu của Lang 30/12/2026 (làm tương tự `reference/` cho nemgmt); code nền `main` `62c6efa` |
| Trạng thái | đã qua Tú review (đồng ý có điều kiện) và đã sửa theo F1–F27 (§9), gồm cả phần chạy qua mạng (§5.8, §6.3); chờ Lang |

**Tóm tắt.** Thêm một layer API C mỏng (`platform/api`) để app ngoài gọi các lệnh phía client mà không cần biết worker, command hay bản tin. Header công khai nằm ở `include/`. App menu `cmdline/` chỉ dùng API đó. Gọi bất đồng bộ, mỗi lời gọi được nhận có đúng một callback. Không đổi định dạng bản tin, không thêm thread, `server/` và `client/` giữ nguyên hành vi khi file ini không có mục `[network]`.

**Lang 30/12/2026:** "cmdline chạy trên board khác server nên cần có cấu hình ip, port của server như trong client nhé". Vì vậy đề xuất gồm cả cấu hình mạng (§5.8) và rủi ro khi mở cổng ra ngoài `127.0.0.1` (§6.3, cổng G5).

**Bốn điều Lang nên biết trước:**

1. Trong 15 lệnh thiết bị, chỉ 2 lệnh có command phía client (`SET_GPIO`, đọc id flash). 13 lệnh còn lại mới có bản tin và phần trả lời ở server. Muốn đủ 15 lệnh thì phải thêm một command dùng chung (§5.4).
2. `server` hiện chưa nối phần cứng: lệnh ghi chỉ in byte ra màn hình rồi trả OK, 4 lệnh đọc luôn trả FAIL (`platform/command/DeviceResponderBase.cpp:66`–`69`). `cmdline` sẽ hiện "device fail" cho các lệnh đọc; đó không phải lỗi của API.
3. **`client` hiện chưa có cấu hình ip, port.** Địa chỉ viết cứng trong code: `client/client.cpp:292` (mở `127.0.0.1:3399`), `:298` (gửi tới `127.0.0.1:3388`), và `server/server.cpp:116` (nghe `127.0.0.1:3388`). Phải làm mới, và phải sửa cả `server`, nếu không board khác không gửi tới được.
4. **Giao thức không có xác thực và mã hóa.** Mở ra mạng thì phải chấp nhận các rủi ro còn lại ở §6.3.

## 1. Bối cảnh

Lang chốt vị trí: `cmdline/` ở gốc, `api` trong `platform/`, `include/` ở gốc. `reference/` là mẫu của một SDK khác; chỉ lấy ý tưởng cấu trúc (API C mỏng, kết quả về qua callback, header tách riêng, app menu), không chép code hay tên.

### 1.1 Hiện trạng

```mermaid
flowchart TB
  subgraph APP["Ứng dụng"]
    S["server"]
    C["client<br/>tự khởi động, tự dừng, tự nối các module"]
  end
  subgraph LIB["libnemgmt.a"]
    MG["messaging<br/>MessageRouter, hàm load, đọc ini"]
    CM["command"]
    WK["worker"]
    MS["message"]
    PM["peermgmt, firmwaremgmt, performancemgmt"]
    TR["transport"]
    IF["thread, lock, log, ini, utils"]
  end
  S --> MG
  S --> WK
  S --> PM
  C --> MG
  C --> CM
  C --> WK
  C --> MS
  C --> PM
  C --> IF
  MG --> CM
  MG --> TR
  CM --> MS
  WK --> CM
  CM --> PM
  MG --> IF
  WK --> IF
```

App `client` phải include 19 header nội bộ và tự giữ đúng thứ tự khởi động, dừng (`client/client.cpp:10`–`29`, `:115`–`122`, `:264`–`301`). `platform/include/nemgmt.h` là header tổng của platform, kéo theo toàn bộ lớp C++ bên trong; nó không phải API cho app ngoài.

### 1.2 Kiểm kê lệnh phía client

MsgID ở `platform/message/IMessage.h:17`–`78`. Reply là `0x2xxx` tương ứng. "Đợt đầu" là đề xuất.

| Nhóm | Lệnh | MsgID | Tham số | Dữ liệu trả | Command phía client | `client` dùng | Đợt đầu |
|---|---|---|---|---|---|---|---|
| Peer | heartbeat | 0x1001 | `peer_id` | `peer_id` | `startHeartbeat`, `stopHeartbeat` | định kỳ | Ngầm, khi mở/đóng peer |
| Peer | online hay không | không gửi | peer | có/không | `RemotePeerMgmt::findByAddress` | hỏi mỗi giây | Có |
| Peer | getdeviceinfo | 0x1401 | không | firmware version | `GetDeviceInfoCommand` | khi server online | Có |
| Hiệu năng | hỏi CPU, RAM | 0x1301 | không | % CPU, RAM dùng, RAM tổng | `PerfPollCommand` (định kỳ) | mỗi 60 s | Có, hỏi một lần (§5.4) |
| Firmware | nâng cấp | 0x1201, 02, 04, 05, 06 | file, version | `FwReport` | `FwUpdateCommand` | `--fw` | Có |
| Firmware | notify đã áp dụng | 0x3204 | | kết quả, version | `registerFwUpdateClient` | in ra | Có |
| GPIO | SET_GPIO | 0x1101 | index 0–99, pOn, tOn, pOff, tOff | STATUS | `SetGpioCommand` | mỗi 5 s | Có |
| GPIO | SAVE_GPIO | 0x1102 | không | STATUS | chưa có | không | Có |
| GPIO | READ_GPIO | 0x1103 | không | tối đa 100 mục index và timing | chưa có | không | Có |
| GPIO | CLEAR_GPIO | 0x1104 | không | STATUS | chưa có | không | Có |
| GPIO | GPIO_RELOAD | 0x1105 | không | STATUS | chưa có | không | Có |
| GPIO | MANUAL_TEST_GPIO | 0x1106 | flag 0–1 | STATUS | chưa có | không | Có |
| GPIO | MANUAL_GPIO_MASK | 0x1107 | 3 mask 32 bit | STATUS | chưa có | không | Có |
| GPIO | SET_GPIO_CMD | 0x110A | thanh ghi, giá trị 32 bit | STATUS | chưa có | không | Có |
| Hệ thống | RESET_SYSTEM | 0x1109 | không | STATUS | chưa có | không | Có, menu hỏi lại |
| Đọc chip | READ_FLASH_ID | 0x110B | không | 3 số 16 bit | `ReadFlashIdCommand` | không | Có |
| Đọc chip | READ_RDAC | 0x110C | không | 1 số 16 bit | chưa có | không | Có |
| Đọc chip | READ_MAX2871 | 0x110D | không | reg6 và 5 byte | chưa có | không | Có |
| RF, DAC | DAC_SET_FREQ | 0x110E | tần số MHz (**không có luật** kiểm khoảng) | STATUS | chưa có | không | Có |
| RF, DAC | DAC61416_SET | 0x110F | device 0–1, channel 0–15, range 0–7, code 0–4095 | STATUS | chưa có | không | Có |
| RF, DAC | ADL4355_SET | 0x1111 | channel 0–1, gain dB (**không có luật**), fast attack 0–3 | STATUS | chưa có | không | Có |
| Mẫu | sample | 0x1002 | | chỉ ghi log | `SampleRequestCommand` | không (chỉ còn include) | Không: để thử nền tảng, không có callback |

Không đưa vào API: phần phía server (responder, `loadFirmware`, `loadPerformance`), kênh FIFO, từng bước nhỏ của nâng cấp firmware (`FwUpdateCommand` đã lái cả luồng), tag 0x08 và 0x10 (đang để dành, `platform/message/DeviceMsgIds.h:14`).

## 2. Vì sao đây là thay đổi kiến trúc mức hệ thống

- [x] Ranh giới module/lớp hoặc phụ thuộc giữa các module `platform/*` (thêm layer `api` trên cùng)
- [x] Mô hình luồng/đồng thời: không thêm thread, nhưng callback của app ngoài nay chạy trên thread worker và thread nhận, và `api` có máy trạng thái cùng cổng đếm lời gọi riêng. DESIGN-worker-event §6 phải thêm phần này
- [ ] Mô hình tiến trình
- [x] Cơ chế transport/IPC/messaging: cổng UDP mở ra ngoài `127.0.0.1`, `MessageRouter` lọc gói theo địa chỉ nguồn
- [ ] Định dạng bản tin trên dây và giao thức
- [x] Thêm/bỏ/tách thành phần hoặc thư viện (`platform/api`, app `cmdline`)
- [x] Cấu trúc build (`SUBDIRS` ở hai Makefile, thành phần `libnemgmt.a`, `nemgmt.bb`)
- [x] Quyết định thiết kế đã ghi trong `docs/ARCHITECTURE.md` (§2, §3, §6), và điều kiện dừng "mở cổng ra ngoài `127.0.0.1`" (§4.9, §4.11)

## 3. Các phương án

| Phương án | Mô tả | Ưu | Nhược / rủi ro |
|---|---|---|---|
| **(A) API C, bất đồng bộ, callback** | Header `extern "C"`, tay nắm số nguyên, callback kèm `void* user` | Giống mẫu Lang đưa. App C, C++ và ngôn ngữ khác đều gọi được. Header không lộ lớp nội bộ, nên đổi bên trong không vỡ app | Phải đổi kiểu dữ liệu sang struct C; phải chặn exception ở biên |
| (B) API C++ mỏng | Lớp hoặc hàm C++ dùng `std::function`, `std::string`, `PeerPtr` | Ít code đổi kiểu hơn | App phải cùng trình biên dịch và chuẩn C++; dễ kéo header nội bộ ra ngoài; khác mẫu |
| (C) Giữ nguyên | App tiếp tục dùng thẳng platform | Không tốn công | Không đáp ứng yêu cầu; mỗi app phải tự làm lại thứ tự khởi động và dừng |

Biến thể đã loại: **thêm bản gọi đồng bộ trong API.** App gọi nó từ trong callback sẽ tự khóa thread worker. Chỉ `cmdline` cần chờ, nên phần chờ nằm trong `cmdline` (§5.6).

## 4. Khuyến nghị

**Phương án (A)**, đủ các lệnh đánh dấu "Có" ở §1.2. `client/` chỉ thêm phần đọc địa chỉ từ ini. Lý do: đúng mẫu Lang muốn, và biên C buộc API chỉ lộ những gì đã chủ ý đưa ra.

### 4.1 Hình đích

```mermaid
flowchart TB
  subgraph BA["Board A"]
    CL["cmdline (mới)<br/>menu, hỏi tham số, in kết quả"]
    EX["App ngoài<br/>C hoặc C++"]
  end
  subgraph BB["Board B"]
    OLD["server<br/>thêm đọc mục network"]
  end
  CT["client<br/>thêm đọc mục network"]
  CL <-->|"UDP qua mạng, không mã hóa"| OLD
  INC["include/ (mới)<br/>nemgmt_api.h, nemgmt_define.h, nemgmt_version.h"]
  subgraph LIB["libnemgmt.a"]
    API["Layer api (mới)<br/>kiểm tham số, đổi kiểu,<br/>tay nắm peer, khởi động và dừng"]
    MG["Layer messaging<br/>định tuyến, load, đọc ini<br/>thêm NetworkIni, lọc địa chỉ nguồn"]
    CM["Layer command<br/>thêm DeviceRequestCommand, PerfGetCommand"]
    WK["worker"]
    PM["Module quản lý<br/>peermgmt, performancemgmt, firmwaremgmt"]
    MS["message"]
    TR["transport"]
    IF["thread, lock, log, ini, utils"]
  end
  CL --> INC
  EX --> INC
  INC -.->|"hiện thực bởi"| API
  OLD -->|"như cũ"| MG
  CT -->|"như cũ"| MG
  CT --> CM
  API --> MG
  API --> CM
  API --> WK
  API -->|"hỏi online, id counter"| PM
  API --> MS
  API --> IF
  MG --> TR
  MG --> CM
  CM --> MS
  CM --> PM
```

Hai board đều chạy cùng `libnemgmt.a`; hình vẽ thư viện một lần.

| Layer | Làm | Không làm |
|---|---|---|
| `cmdline` | hiện menu, đọc và phân tích chữ người dùng gõ, chờ kết quả, in | không include gì của `platform/`; không giữ luật của lệnh |
| `include/nemgmt_*.h` | khai báo hàm, struct, mã lỗi; biên dịch được bằng C | không include header nội bộ |
| `platform/api` | gọi đúng thứ tự khởi động và dừng; đếm lời gọi đang vào để dừng an toàn; đổi tay nắm sang `PeerPtr`; dựng request và gọi `create` của command; đổi kết quả sang struct C; chặn exception | không gửi gói, không đặt timer, không gửi lại, không quyết online/offline, không áp luật firmware |
| `command` | gửi request, chờ reply hoặc hết hạn, như hiện nay | không biết có layer `api` |

**Luật phụ thuộc:**

- `api` được include: `messaging`, `command`, `worker`, `message`, `peermgmt`, `performancemgmt/PerfCounterIds.h`, `lock`, `log`, `ini`, và ba header công khai.
- `api` không include `transport`, `firmwaremgmt`.
- Không module nào trong `platform/` include `api`. `platform/include/nemgmt.h` không include `nemgmt_api.h`.
- `api` chỉ giữ bảng tay nắm (giống bảng file descriptor), trạng thái khởi động/dừng và số lời gọi đang vào. Đó không phải trạng thái nghiệp vụ (QĐ-059).

### 4.2 Luồng một lệnh

```mermaid
sequenceDiagram
  participant M as cmdline (thread main)
  participant A as platform/api
  participant W as Worker và DeviceRequestCommand
  participant R as MessageRouter
  participant S as server
  M->>A: NEMGMT_API_readRdac(peer, cb, user)
  A->>A: kiểm trạng thái, tay nắm, tham số
  alt sai
    A-->>M: mã lỗi âm, không có callback
  else đúng
    A->>W: create(peer, request, ...)
    A-->>M: NEMGMT_OK (đã nhận lệnh)
    M->>M: chờ trên điều kiện của mình
    W->>R: sendRequest, đặt hạn chờ
    R->>S: 0x110C
    alt có reply
      S-->>R: 0x210C
      R-->>W: reply (từ thread nhận sang worker)
      W->>A: kết quả
    else hết hạn
      W->>A: Timeout
    end
    A->>M: cb(result, data, user), chạy trên thread worker
    Note over M: callback chỉ chép kết quả rồi đánh thức main
    M->>M: main in kết quả, hiện lại menu
  end
```

## 5. Thiết kế

Mọi tên trong mục này là **mới**, trừ khi ghi file nguồn. Chữ ký cuối cùng chốt ở LLD.

### 5.1 Header công khai (`include/`)

| File | Nội dung |
|---|---|
| `nemgmt_api.h` | hàm, struct, kiểu callback |
| `nemgmt_define.h` | mã lỗi, hằng số |
| `nemgmt_version.h` | `NEMGMT_VERSION`, sửa tay, khớp `PV` của `nemgmt.bb` |

- App ngoài chỉ cần ba file này và `libnemgmt.a`, không cần `platform/`. Link bằng `g++` (hoặc thêm `-lstdc++`) và `-lpthread`, vì thư viện viết bằng C++.
- `general_define.h` giữ nguyên. `app_log_config.h` cũng ở `include/` nhưng include header của platform, nên **không** thuộc API công khai và không được cài ra ngoài.

### 5.2 Hình dạng API

```c
typedef uint32_t nemgmt_peer_t;                 /* 0: không hợp lệ; không dùng lại số cũ */
typedef void (*nemgmt_result_cb)(int result, void* user);
typedef void (*nemgmt_fw_notify_cb)(int status, const char* version, void* user);

typedef struct {
    size_t              struct_size;            /* = sizeof(nemgmt_config_t) */
    const char*         ini_path;               /* NULL: mặc định ở §5.5 */
    const char*         local_ip;               /* NULL: lấy từ ini, §5.8 */
    uint16_t            local_port;             /* 0: lấy từ ini */
    nemgmt_fw_notify_cb fw_notify;              /* có thể NULL */
    void*               fw_notify_user;
} nemgmt_config_t;

int         NEMGMT_API_init(const nemgmt_config_t* cfg);
int         NEMGMT_API_deinit(void);
const char* NEMGMT_API_getVersion(void);
const char* NEMGMT_API_resultName(int result);
int         NEMGMT_API_openPeer(const char* ip, uint16_t port, nemgmt_peer_t* out);
int         NEMGMT_API_closePeer(nemgmt_peer_t peer);
int         NEMGMT_API_isOnline(nemgmt_peer_t peer, int* online);
int         NEMGMT_API_setGpio(nemgmt_peer_t peer, uint8_t index, const nemgmt_gpio_timing_t* t,
                               nemgmt_result_cb cb, void* user);
/* mỗi lệnh ở §1.2 một hàm; lệnh có dữ liệu trả dùng callback có con trỏ struct */
```

- **Khác `reference`:** mỗi callback có `void* user`, để app biết kết quả thuộc lời gọi nào mà không cần biến toàn cục.
- **Tay nắm peer thay `sessionHandle`.** nemgmt không có phiên. `openPeer` tạo `PeerPtr` bằng `MessageRouter::udpPeer` và gọi `startHeartbeat`; `closePeer` gọi `stopHeartbeat`. Mở thành công không có nghĩa server đang chạy; hỏi bằng `isOnline`.
- **`openPeer(NULL, 0, &peer)`** dùng địa chỉ server trong ini (§5.8). Có `ip` thì phải có `port`.
- **Mã trả về:** `NEMGMT_OK` là 0, lỗi là số âm. Cùng một bộ mã cho giá trị trả ngay và cho callback:

| Trả ngay, không có callback | Trong callback |
|---|---|
| chưa init, đã init, đang dừng, tham số sai, tay nắm sai, không mở được cổng, cấu hình sai, gọi sai thread, hết bộ nhớ, không được phép, không có blocking pool, lỗi nội bộ | OK, hết hạn chờ, gửi lỗi, reply sai, thiết bị báo lỗi, thiết bị báo sai định dạng, bị hủy, lỗi nội bộ; riêng firmware thêm các kết cục của `FwOutcome` |

- **"Bị hủy" khác "lỗi nội bộ".** "Bị hủy" chỉ dùng khi hệ thống đang dừng. Command chết vì lý do khác (ví dụ hết bộ nhớ lúc dựng, `worker.cpp:255`–`273`) thì báo "lỗi nội bộ".
- **"Hết hạn chờ", "bị hủy", "gửi lỗi" và "lỗi nội bộ" không có nghĩa server chưa làm.** RESET hay CLEAR_GPIO có thể đã chạy mà mất reply; lỗi cũng có thể xảy ra sau khi gói đã đi (`TxLedger.cpp` gửi trước rồi mới đặt timer). Header phải ghi rõ, và app không được tự gửi lại các lệnh đó.
- **Kết quả nâng cấp firmware** là một struct có kết cục, bước dừng (`step`), version đích, version server và mã cuối nhận được, lấy từ `FwReport`. Bị hủy ở bước Apply, Wait hay Verify thì ảnh vẫn có thể được áp dụng (như `client/client.cpp:201`–`210`).
- **Kiểm tham số** dùng `isValid()` của lớp request, không chép luật sang `api`. `isValid()` không phủ hết: tần số DAC và gain ADL4355 không có luật nào (thiết bị tự kẹp gain về -9..+26, `Adl4355SetRequest.h:16`). `api` không tự đặt luật cho hai trường này. Kiểm con trỏ, cổng và version: §5.7.
- **`struct_size`:** `init` từ chối nếu khác cỡ thư viện biết, để app biên dịch với header cũ bị báo lỗi thay vì đọc sai bộ nhớ.

### 5.3 Callback: thread và vòng đời

| Callback | Chạy trên | Nguồn |
|---|---|---|
| Kết quả lệnh | thread worker | `platform/command/SetGpioCommand.h:10`–`11` |
| Notify firmware | thread nhận của cổng UDP | `platform/messaging/FwUpdateMessages.h:12` |
| "Bị hủy" khi dừng | thread worker; trường hợp cuối cùng có thể là thread đang gọi `deinit` | mới |

**Luật cho app, ghi trong header:**

1. Callback phải ngắn, không chặn, không `sleep`, không chờ khóa đang bị giữ lâu (DESIGN-worker-event §7). Callback chặn làm trễ mọi lệnh cùng worker và cả heartbeat.
2. Callback có thể chạy **trước khi** hàm lệnh trả về. Notify có thể chạy **trước khi `init` trả về**; lúc đó gọi API từ notify nhận mã "chưa init".
3. Callback **không bao giờ chạy trên thread đang gọi hàm lệnh**, nên app được giữ khóa của mình khi gọi lệnh. Riêng `deinit` thì không: không giữ khóa mà callback cần.
4. Con trỏ dữ liệu chỉ dùng được trong callback; cần giữ thì chép.
5. Gọi lệnh khác từ trong callback thì được. Gọi `init`, `deinit` trong callback thì bị từ chối bằng mã "gọi sai thread".

**Đúng một callback cho mỗi lời gọi trả `NEMGMT_OK`, không callback nào cho lời gọi trả lỗi.** Command hiện nay không gọi callback nếu hệ thống dừng trước khi có reply (`SetGpioCommand.h:12`), nên app C sẽ không biết lúc nào được giải phóng `user`. `api` bọc callback trong một đối tượng có trạng thái, đổi bằng một phép atomic:

```mermaid
stateDiagram-v2
  state "Mới" as N
  state "Đã nhận" as A
  state "Đã báo" as D
  state "Mất" as L
  [*] --> N: api dựng, trao cho command
  N --> A: create thành công, api xác nhận
  N --> D: worker có kết quả trước khi api xác nhận
  A --> D: worker báo kết quả, bị hủy hoặc lỗi nội bộ
  N --> L: phía command bị hủy trước khi api xác nhận
  L --> [*]: hàm lệnh trả lỗi, không có callback
  D --> [*]: đúng một callback
```

- **`create` trả `false` hoặc ném exception:** phía command bị hủy khi còn "Mới", nên thành "Mất". Hàm lệnh trả lỗi, không callback.
- **`create` thành công nhưng command chết ngay** (ví dụ dựng lỗi) trước khi `api` xác nhận: cũng là "Mất", hàm lệnh trả "lỗi nội bộ". Nhờ vậy callback không phải chạy trên thread đang gọi. `api` nhả hết tham chiếu của mình tới phía command **trước** khi xác nhận.
- **Lúc dừng:** `DeviceRequestCommand` và `PerfGetCommand` báo "bị hủy" trong `onShutdown`, như `FwUpdateCommand.cpp:193`, tức là trong `guarded`. Destructor phía command lo hai trường hợp còn lại: lệnh còn nằm trong hàng đợi chưa được dựng, và `GetDeviceInfoCommand`, vốn không có `onShutdown`. Khuyến nghị giữ nguyên command đó: thêm kết quả "bị hủy" sẽ làm `client` in thêm dòng "bad reply" khi tắt, còn app dùng API nhận kết quả như nhau ở cả hai cách. Destructor `noexcept`, bắt mọi exception của app, và báo "bị hủy" nếu hệ thống đang dừng, ngược lại báo "lỗi nội bộ".

**Sau khi `deinit` trả về thì không còn callback nào**, vì không còn lời gọi nào ở trong API (cổng đếm, §5.5), và worker cùng thread nhận đã `join`.

**Nhận ra "đang ở trong callback":** `api` có biến `thread_local` riêng, bật quanh **mọi** callback (kết quả, notify, bị hủy). `init` và `deinit` kiểm nó ở dòng đầu, trước khi đụng tới gì. Không dựa vào `Shutdown()`: gọi trên worker thì nó chỉ ghi log rồi bỏ qua (`worker.cpp:725`–`731`), hệ thống sẽ dừng một nửa mà `deinit` tưởng xong.

### 5.4 Hai command mới trong `platform/command`

| Command | Vì sao cần |
|---|---|
| `DeviceRequestCommand` | Gửi một `DeviceRequest` bất kỳ, chờ `DeviceReply` đúng MsgID, báo `DeviceResult` và reply. Thay cho 13 lớp gần giống nhau. Hạn chờ lấy từ các hằng ở `DeviceCommandTypes.h:26`–`29` |
| `PerfGetCommand` | `PerfPollCommand` chạy tới khi tắt hệ thống và không dừng riêng được (`PerfPollCommand.h:26`). API cần hỏi một lần. Dùng chung phần lọc giá trị vô lý với `PerfPollCommand` |

`api` dùng `DeviceRequestCommand` cho cả 15 lệnh để chỉ có một đường. `SetGpioCommand` và `ReadFlashIdCommand` giữ nguyên cho `client` và các test hiện có.

### 5.5 Khởi động, dừng, cấu hình

```mermaid
stateDiagram-v2
  state "Chưa init" as U
  state "Đang init" as I
  state "Chạy" as R
  state "Đang dừng" as S
  [*] --> U
  U --> I: init
  I --> R: xong
  I --> U: hỏng, đã dọn sạch
  R --> S: deinit
  S --> U: lời gọi đang vào về 0, đã dừng hết
```

- **Đổi trạng thái dưới khóa của `api`** (`ILock`, chờ bằng `ICondition`). Hai thread cùng gọi `init` thì chỉ một thread qua. Hàm lệnh chỉ được nhận ở "Chạy". Ở "Đang dừng", mọi hàm, kể cả `init` và `deinit` thứ hai, trả "đang dừng"; hai trạng thái còn lại trả "chưa init".
- **Cam kết "không còn callback" chỉ có khi `deinit` trả `NEMGMT_OK`.** Thread nhận mã "đang dừng" chưa được giải phóng `user`, vì thread kia còn đang dừng hệ thống.
- **Cổng đếm:** mỗi hàm lệnh, kể cả `openPeer`, `closePeer`, `isOnline`, tăng bộ đếm khi vào và chỉ giảm sau khi đã nhả mọi tham chiếu. `deinit` chuyển sang "Đang dừng", **chờ bộ đếm về 0**, rồi mới dừng platform. Vì vậy `openPeer` không thể ghi một tay nắm mang kênh cũ vào lần `init` sau.
- **Không giữ khóa của `api`** khi gọi `create`, khi `Shutdown`/`Close`, hay khi chạy callback. Hàm lệnh không bao giờ chờ callback, nên việc chờ bộ đếm luôn kết thúc.

`NEMGMT_API_init` theo ARCHITECTURE §4.7: đọc ini, `LogInit`, `WorkerManagement::Init`, `MessageRouter::Init`, `loadPeerMgmt`, `registerDeviceMessages`, `registerPerfMessages`, `registerFwUpdateClient`, `openUdp`. Hỏng giữa chừng thì chạy đủ các bước dừng rồi trả lỗi.

`NEMGMT_API_deinit`: đóng cổng đếm, `MessageRouter::Stop`, `stopPeerMgmt`, `WorkerManagement::Shutdown`, `MessageRouter::Close`, `unloadPeerMgmt`, `MessageRouter::Reset`, xóa bảng tay nắm, `LogClose`. Thêm `Reset` so với `client` để xóa kênh và handler cũ, nhờ đó `init` lại được trong cùng tiến trình.

**Khi thiếu phần cần thiết:**

| Trường hợp | API làm gì |
|---|---|
| `loadPeerMgmt` hỏng (ví dụ mục `[peer]` sai) | `init` trả lỗi. Nếu chạy tiếp thì `isOnline` sẽ luôn báo "không" |
| Ini đặt `blocking_threads = 0` | `init` vẫn được; hàm nâng cấp firmware trả ngay "không có blocking pool" (`hasBlockingPool()`), thay vì báo nhầm là ảnh lỗi |
| `ini_path` là NULL | 2 worker [GIẢ ĐỊNH; platform mặc định 1, `client` dùng 6], các giá trị khác theo mặc định của platform |
| Không có ini, hoặc ini không có mục `[log]` | `api` vẫn gọi `LogInit`, ra stdout, chỉ mức `error` trở lên, để log không lẫn vào output của app |

- **Mỗi tiến trình một bản.** Các module bên dưới là static, nên không có nhiều "instance". Không trộn `NEMGMT_API_init` với việc app tự gọi `WorkerManagement::Init`.
- **`init` và `deinit` gọi từ thread `main`**, trước khi app tạo thread gọi API: `LogInit` và `loadPeerMgmt` đòi như vậy (`ILog.h:50`, `PeerFeature.h:14`). Máy trạng thái ở trên giữ cho gọi sai cũng không hỏng, nhưng không thay luật này. Các hàm khác gọi từ thread nào cũng được; bảng tay nắm dùng chung khóa của `api`.
- **Đọc mục `[log]`.** Hàm đọc hiện nằm ở `include/app_log_config.h`, header của app mà `platform/` không được include. Đề xuất chuyển phần thân sang `platform/ini/LogIni.h`, còn `app_log_config.h` chỉ gọi lại (sửa luôn comment ở dòng 11 của nó), nên `server` và `client` không phải sửa. Các mục còn lại dùng `loadWorkerConfig`, `readPeerIni`, `readFwClientIni` sẵn có.
- **Trạng thái online chỉ có hàm hỏi, chưa có callback.** `peermgmt` đã chốt là không báo vào ra, bên cần thì hỏi (ARCHITECTURE §4.11). Muốn có callback thì phải sửa quyết định đó, nên tách thành việc khác.
- **Chưa có:** tiến độ và lệnh hủy riêng cho nâng cấp firmware, vì `FwUpdateCommand` chưa hỗ trợ. `deinit` thì hủy được.

### 5.6 App `cmdline/`

```
Main menu
 1. Connection    mở/đóng peer, online?, device info
 2. GPIO          set, save, read, clear, reload, manual test, manual mask, set cmd
 3. Chip read     flash id, RDAC, MAX2871
 4. RF / DAC      DAC freq, DAC61416, ADL4355
 5. Performance   CPU, RAM
 6. Firmware      update
 7. System        reset
 0. Quit
```

- **Chạy:** `cmdline [-c file.ini] [-s ip[:port]] [-l ip[:port]]`: `-s` là server, `-l` là địa chỉ của mình. Tham số dòng lệnh thắng ini, ini thắng mặc định (§5.8). Chạy là tự mở peer và in ra hai địa chỉ đang dùng.
- **Khung menu tự viết:** bảng `{phím, tên, handler}` lồng nhau và một vòng đọc dòng, ước khoảng 150 dòng.
- **Chờ kết quả:** handler gọi API rồi chờ. Callback chỉ chép kết quả rồi ghi 1 byte vào một pipe non-blocking; thread `main` mới in. Không `printf` trong callback, vì terminal bị dừng (Ctrl-S) hoặc pipe đầy sẽ chặn worker. Notify firmware được xếp hàng và in trước lần hiện menu kế tiếp.
- **Thoát sạch:** chọn Quit, hết stdin (Ctrl-D), SIGINT hoặc SIGTERM đều đi qua `deinit`. Signal handler chỉ ghi vào một self-pipe, vì signal có thể rơi vào thread khác.
- **Một vòng `poll` duy nhất** cho stdin, signal và kết quả, dùng cả lúc chờ lệnh lẫn lúc hiện menu. Nhờ vậy Ctrl-C ngắt được ngay khi đang chờ nâng cấp firmware nhiều phút.
- **Đọc stdin bằng `read()`** vào bộ đệm dòng tự quản, có giới hạn. Không dùng `fgets`: nó hút nhiều dòng vào bộ đệm riêng mà `poll` không thấy, nên dòng sau sẽ kẹt. Dòng quá dài thì bỏ cả dòng và báo lỗi.
- **Số người dùng gõ** được phân tích bằng kiểu rộng rồi kiểm khoảng trước khi ép kiểu. Nếu không, 261 cho `index` 8 bit sẽ thành 5 và ghi nhầm GPIO.
- **Lệnh nguy hiểm** (reset, clear GPIO, save GPIO, nâng cấp firmware) hỏi lại trước khi gửi.
- **Không tương tác:** đọc được từ pipe, ví dụ `printf '1\n...' | cmdline`. Đủ cho test và script; chưa thêm cú pháp dòng lệnh riêng.
- **Log:** `cmdline.ini` mẫu để mức `error` cho khỏi lẫn vào menu.

**Quan hệ với `client/`:**

| Lựa chọn | Nhận xét |
|---|---|
| **Giữ cách viết, chỉ thêm đọc `[network]` (khuyến nghị)** | `client` là ví dụ dùng thẳng platform và là đối tượng của `make -C tests app-run`; thay đổi nhỏ (§5.8) |
| Viết lại trên API | Kiểm chứng API tốt hơn, nhưng phải thêm hỏi hiệu năng định kỳ; để sau |
| Xóa | Mất `--fw` với các mã thoát mà script đang có thể dùng; cần cổng G4 |

### 5.7 Yêu cầu chuyển cho LLD

| Mã | LLD phải chốt |
|---|---|
| F15 | Đổi trạng thái của đối tượng bọc phải thử lại: đổi thất bại thì đọc lại trạng thái rồi thử tiếp, cho cả destructor và bên báo kết quả. Nếu không, có thể trả OK mà không ai gọi callback. `api` xác nhận thất bại: thấy "Đã báo" thì trả OK, thấy "Mất" thì trả lỗi. Kiểm "Chạy" và tăng bộ đếm trong cùng một lần giữ khóa |
| F16 | `DeviceRequestCommand` và `PerfGetCommand` bắt exception trong `onStart`, `onMessage` rồi báo kết quả, như `GetDeviceInfoCommand.cpp:25`–`33`. Khi đó "Mất" chỉ còn nghĩa là command chưa được dựng, tức chưa gửi gì |
| F7 | Bảng kiểm tham số cho từng hàm: callback NULL, `out`/`cfg`/`ip`/đường dẫn NULL, cổng 0 (`udpPeer` vẫn trả peer không gửi được, `MessageRouter.h:109`–`110`), version sai dạng |
| F9 | `closePeer`: lệnh đang chờ vẫn về callback sau khi đóng. `stopHeartbeat` có thể trả `false` khi hàng đợi đầy (`HeartbeatCommand.h:24`), khi đó giữ tay nắm và trả lỗi. Dòng peer còn tới khi hết hạn, nên đóng rồi mở lại thì `isOnline` có thể báo "có". Mở hai lần cùng địa chỉ là hai heartbeat: cho phép hay từ chối |
| F10 | Cách đưa request vào `DeviceRequestCommand`. Factory chép tham số (`worker.h:279`–`287`) nên không truyền `unique_ptr`. Hướng đề xuất: truyền một `std::function` dựng request, gọi trong `onStart` |
| F11 | Header ghi `deinit` có thể lâu hoặc treo (§6.2) |
| F13 | Kiểm địa chỉ bằng `inet_pton`, không phân giải tên: từ chối chuỗi sai dạng và cổng 0. Địa chỉ server còn phải khác `0.0.0.0`, multicast và broadcast |
| F26 | Cách đọc `allowed_clients`. Từ chối cả file khi có mục sai dạng, tên máy, CIDR, IPv6, `0.0.0.0`, multicast, broadcast. Chốt mục rỗng và số mục tối đa; mục trùng thì bỏ qua. "Ngoài loopback" tính trên số sau `inet_pton` (byte đầu khác 127), nên nghe `0.0.0.0` cũng phải có danh sách |
| F14 | Cách kiểm `struct_size` và danh sách trường |

### 5.8 Cấu hình mạng

Mục `[network]`, đọc bằng một hàm mới `readNetworkIni` ở `platform/messaging/NetworkIni`, cùng khuôn với `readPeerIni`. Giá trị sai **hoặc khóa lạ** thì app báo lỗi và thoát. Khác các mục ini khác (khóa lạ chỉ cảnh báo): gõ sai `server_ip` mà vẫn chạy thì `cmdline` sẽ gửi RESET tới `127.0.0.1`, nhầm board.

| Khóa | `cmdline`, `client` | `server` | Mặc định |
|---|---|---|---|
| `local_ip` | địa chỉ của mình | địa chỉ nghe | `127.0.0.1` |
| `local_port` | cổng của mình | cổng nghe | `cmdline` 3400, `client` 3399, `server` 3388 |
| `server_ip` | địa chỉ server | bỏ qua | `127.0.0.1` |
| `server_port` | cổng server | bỏ qua | 3388 |
| `allowed_clients` | bỏ qua | danh sách IP được phép, cách nhau bằng dấu phẩy | trống |

Ví dụ (địa chỉ minh họa):

```ini
; cmdline.ini, board A
[network]
local_ip = 192.0.2.10
server_ip = 192.0.2.20
```

```ini
; server.ini, board B
[network]
local_ip = 192.0.2.20
allowed_clients = 192.0.2.10
```

- **Không có mục `[network]`:** ba app dùng đúng địa chỉ như hiện nay.
- **`local_ip` còn là loopback mà server ở ngoài:** `openPeer` trả "cấu hình sai" và `cmdline` nhắc đặt `local_ip`, thay vì để mọi lệnh "gửi lỗi".
- **`server` nghe ngoài loopback mà `allowed_clients` trống:** từ chối khởi động. Như vậy không ai mở cổng cho cả mạng do quên cấu hình.
- **`0.0.0.0`:** dùng được cho board nhận IP động, có dòng WARN. Nên ghi địa chỉ cụ thể: `0.0.0.0` nghe trên mọi card mạng, và khi server có nhiều địa chỉ thì reply có thể đi ra từ địa chỉ khác với địa chỉ client đã gửi tới, nên bị lọc bỏ.

**Lọc địa chỉ nguồn** nằm ở `MessageRouter`, theo từng kênh UDP, với hai chế độ tách bạch:

| Chế độ | Ý nghĩa | Ai dùng |
|---|---|---|
| Không lọc | cho qua hết | `server` nghe loopback mà không có `allowed_clients`; kênh mở theo cách cũ |
| Chỉ cho danh sách | không có trong danh sách thì bỏ; **danh sách trống là chặn hết** | `server` có `allowed_clients` (so IP); app dùng API (so IP và cổng của các peer đang mở); `client` (so IP và cổng của server) |

- **Có hiệu lực trước khi mở cổng.** Chế độ và danh sách được truyền vào lúc mở kênh. Nếu đặt sau khi `openUdp` trả về thì thread nhận đã chạy, và một gói RESET lọt qua là đủ.
- **Chỗ kiểm:** trong `MessageRouter::onReceive`, ngay sau khi tìm thấy kênh, trước khi kiểm độ dài và giải mã. So bằng số, không dựng chuỗi cho mỗi gói. Gói bị bỏ được đếm; log qua `LogRateLimit`, ngoài khóa.
- **Đếm peer theo địa chỉ:** hai peer cùng địa chỉ, đóng một thì peer kia vẫn nhận được.
- **`closePeer` gỡ địa chỉ ngay.** Lệnh còn chờ khi đó có thể báo "hết hạn" dù server đã làm. Chọn cách này vì đơn giản và đúng ý "đóng là thôi nghe"; app muốn có kết quả thì chờ callback rồi mới đóng.

Phần lọc phía client chặn reply, notify và heartbeat từ máy không giả địa chỉ, mà không đổi giao thức. `transport` không đổi. **Lọc IP không phải là xác thực** (§6.3).

**Firmware khi nghe ra mạng phải bật riêng.** `server` nghe ngoài loopback thì chỉ nạp chức năng firmware khi `[fwupdate]` có `allow_network = true`; thiếu thì tắt và in lý do. Chỉ sửa ini mẫu là không đủ: `server.ini` nằm trong `CONFFILES` của `nemgmt.bb`, nên board đã cài giữ file cũ, vốn đang bật firmware với `dir = /tmp/ccdemo/fw`. Ini mẫu cũng được sửa để `dir` thành comment.

## 6. Ảnh hưởng

### 6.1 File và build

| File | Thay đổi |
|---|---|
| `platform/Makefile` (CRLF) | thêm `api` vào `SUBDIRS` |
| `platform/api/Makefile` | mới, theo khuôn các module khác. Mọi `.o` nằm chung `platform/build/obj`, nên tên file trong `api` không được trùng module khác |
| `Makefile` gốc | `SUBDIRS` thêm `cmdline`; `client server cmdline: platform` |
| `cmdline/Makefile` | mới; chỉ `-I$(ROOT_DIR)/include`, để biên dịch lỗi ngay nếu lỡ include `platform/` |
| `tests/Makefile` | `PLATFORM_DIRS` thêm `api`; `apps-check` và `demo` thêm `cmdline` (chỉ với `-I../include`); thêm bước kiểm header bằng C |
| `nemgmt.bb` | gói riêng `nemgmt-cmdline` (chương trình và `/etc/nemgmt/cmdline.ini` mẫu có mục `[network]`, khai trong `CONFFILES`), không nằm trong gói `nemgmt`; ba header vào `${includedir}/nemgmt` (gói `-dev`) |
| `platform/messaging` | thêm `NetworkIni`; `MessageRouter` thêm danh sách địa chỉ nguồn được phép và một bộ đếm gói bị bỏ |
| `server/server.cpp`, `client/client.cpp` và hai file ini mẫu | đọc `[network]` thay cho địa chỉ viết cứng; `server` thêm khóa `allow_network` của `[fwupdate]` (`FirmwareIni`); tắt `[fwupdate]` trong `server.ini` mẫu |
| `.gitignore` | `/cmdline/cmdline` |
| Tài liệu | ARCHITECTURE §2, §3, §4.5, §4.7, §4.9, §4.11, §5, §6; DESIGN-worker-event §6 (máy trạng thái, cổng đếm, khóa và bảng tay nắm của `api`), §7 (callback của app). Chỉ sửa sau khi Lang duyệt |

Tương thích ngược: có. Không API nào đang dùng bị đổi, bản tin trên dây không đổi. Từ khi phát hành, ba header mới là API công khai: đổi không tương thích phải qua G2.

### 6.2 Rủi ro

| Rủi ro | Mức | Xử lý |
|---|---|---|
| App chặn trong callback, làm trễ worker và heartbeat | TB | Luật trong header; `cmdline` làm mẫu đúng. Giám sát callback chậm có sẵn chỉ phủ callback chạy trong `guarded` trên worker; không phủ notify (thread nhận) và callback từ destructor |
| App giữ khóa X khi gọi `deinit`, callback lại chờ X: treo | TB | Ghi trong header. API không tự phát hiện được |
| Dùng `user` sau khi đã giải phóng | TB | Đúng một callback, không callback nào sau `deinit` (§5.3, cổng đếm §5.5); chạy ASan và TSan |
| `deinit` lâu hoặc treo | TB, có sẵn | `Shutdown` chờ việc đang chạy trong pool, như đọc file ảnh lớn hoặc nằm trên ổ mạng bị treo; `LogClose` chờ không giới hạn. Ghi trong header; chưa có hạn chờ |
| App tưởng lệnh chưa chạy khi nhận "hết hạn", "bị hủy", "gửi lỗi" hoặc "lỗi nội bộ" | TB | Ghi trong header; `cmdline` in "có thể đã chạy" cho RESET, CLEAR, SAVE và firmware |
| Exception C++ đi qua biên C | TB | Mọi hàm API và mọi lời gọi callback bọc `try/catch` |
| Dữ liệu từ mạng tới app | TB | Chỉ đưa số và struct đã qua `decode`; số mục GPIO tối đa 100; không đưa bộ đệm thô. Header ghi rõ reply không được xác thực |
| Người dùng `cmdline` bấm nhầm RESET hay nạp firmware | TB | Menu hỏi lại, in địa chỉ server trong câu hỏi |

### 6.3 Rủi ro khi mở ra mạng (cổng G5)

ARCHITECTURE §4.9 và §4.11 yêu cầu đưa lại bảng rủi ro cho Lang trước khi mở cổng ra ngoài `127.0.0.1`. Đây là bảng đó. "Mã F17" ở đây là lỗi cũ "reply không kiểm nguồn" của tài liệu kiến trúc, không phải F17 ở §9.

**Lọc IP không phải là xác thực.** Nó chặn cấu hình nhầm và máy không cố ý; không chặn được kẻ giả địa chỉ nguồn. Vì vậy mức còn lại phụ thuộc hai board nằm trên mạng nào.

| Rủi ro | Chưa có biện pháp | Mạng riêng | Mạng chung | Vì sao còn lại |
|---|---|---|---|---|
| Ra lệnh trái phép: RESET, SET_GPIO | **Cao** | TB | **Cao** khi nối phần cứng thật | Một gói giả IP nguồn là đủ, không cần nhận reply; TID không giúp gì cho server |
| Phát lại gói cũ | **Cao** | TB | **Cao** khi nối phần cứng thật | Giao thức không chống phát lại: gói RESET bắt được gửi lại lúc nào cũng chạy |
| Nạp firmware trái phép | **Cao** | TB | **Cao** nếu bật | Ảnh không có chữ ký, CRC chỉ phát hiện lỗi truyền. Kẻ nghe được mạng nạp được ảnh của họ. Mặc định tắt khi nghe ra mạng |
| Chiếm chức năng nâng cấp | TB | Thấp | TB nếu bật | Kẻ giả IP mở phiên thì bên thật nhận Busy tới khi phiên hết hạn (`FirmwareUpdateSession.cpp:137`) |
| Nghe lén | TB | Thấp | TB | Không mã hóa: đọc được lệnh, trạng thái, cả ảnh firmware |
| Reply giả (F17 cũ) | **Cao** | Thấp | TB | Phải vừa giả địa chỉ server vừa biết TID, tức là nghe được gói |
| Notify giả | **Cao** | Thấp | TB | Notify có TID 0, client không đối chiếu được: chỉ cần giả địa chỉ server là hiện "đã áp dụng". Kết quả nâng cấp vẫn không dựa vào notify |
| Heartbeat giả | TB | Thấp | TB | Làm sai `isOnline` và danh sách peer. "Online" chỉ để tham khảo |
| Làm nghẽn server | TB | Thấp | TB | Request giả làm đầy hàng đợi 10 000 của worker, lệnh thật bị bỏ |
| In và ghi log theo từng gói | TB | Thấp | TB | Responder `printf` rồi `fflush` trên worker (`DeviceResponderBase.cpp:57`–`85`). Làm ở bước 3: giới hạn tần suất hoặc hạ xuống DEBUG |
| Dùng server dội gói tới máy khác | TB | Thấp | Thấp | Chỉ dội được tới IP trong danh sách |
| Nghe trên `0.0.0.0` | TB | TB | TB | Cổng mở trên mọi card mạng |

⚠️ Hôm nay hậu quả còn nhẹ vì `server` chưa nối phần cứng và kho firmware chỉ ghi file.

**Bắt buộc trong đợt này, không đổi giao thức:**

1. Danh sách IP khi `server` nghe ngoài loopback; thiếu thì không khởi động.
2. Lọc có hiệu lực trước khi mở cổng.
3. Phía client chặn hết khi chưa mở peer nào.
4. Firmware phải bật riêng khi nghe ra mạng.
5. Khóa lạ trong `[network]` là lỗi.

**Khi triển khai, không cần sửa code:** mạng điều khiển tách riêng (VLAN hoặc dây riêng), tường lửa trên board, hoặc đường hầm mã hóa. Mạng tách riêng giảm được nhiều nhất.

**Phải là đề xuất riêng:** xác thực gói kèm chống phát lại, mã hóa, chữ ký ảnh firmware. Các việc này đổi giao thức và cần cách quản lý khóa.

**Khi duyệt, Lang chấp nhận bốn rủi ro còn lại:**

1. Máy cùng mạng giả được IP thì RESET, SET_GPIO được ngay bằng một gói, và phát lại được gói cũ.
2. Ai bắt được gói thì đọc được hết, kể cả ảnh firmware.
3. Firmware không xác thực nguồn gốc: khi bật, kẻ nghe được mạng nạp được ảnh của họ.
4. Máy cùng mạng làm nghẽn được server, làm giả được notify và trạng thái online.

## 7. Kế hoạch chuyển đổi

Làm trên `main`, mỗi bước một commit, build được sau mỗi bước. Cỡ là ước lượng.

| Bước | Nội dung | Ai | Cỡ (dòng) |
|---|---|---|---|
| 0 | LLD một lần cho cả chức năng; Dũng duyệt. Sửa ARCHITECTURE, DESIGN | Lan, Dũng | |
| 1 | `DeviceRequestCommand`, `PerfGetCommand`, test | Hưng, Vân | 250 |
| 2 | Ba header, `platform/api`, chuyển phần đọc `[log]`, build | Long, Vân | 850 |
| 3 | Cấu hình mạng: `NetworkIni`, lọc địa chỉ nguồn, sửa `server`, `client`, ini mẫu, test | Long, Vân | 550 |
| 4 | `cmdline/`, build, `nemgmt.bb` | Long | 700 |
| 5 | Test đầu cuối, review, báo cáo | Vân, Tú, Dũng | 700 |

Quay lui: `git revert` từ bước 4 về bước 1. `server` và `client` chỉ phụ thuộc bước 3.

**Mức:** M4 vì có thay đổi kiến trúc; sau khi Lang duyệt thì phần code làm như **M3** (nhiều module, vòng đời callback, header công khai, dữ liệu từ mạng không tin cậy).

**Test, khoảng 44 ca** (nhiều hơn mức 10–20 của M3 vì phần dừng và đua thread phải có ca riêng):

- **Command:** đủ 15 lệnh gửi đúng MsgID; hết hạn; reply sai loại; "bị hủy" khi `Shutdown`; hỏi hiệu năng một lần.
- **API cơ bản:** gọi trước `init`; `init` hai lần; `init`, `deinit`, rồi `init` lại; cổng bận thì dọn sạch; tham số và tay nắm sai không sinh callback; `[peer]` sai thì `init` lỗi; `blocking_threads = 0` thì nâng cấp firmware trả lỗi ngay.
- **Địa chỉ:** từ chối `127.0.0.1x`, `localhost`, chuỗi rỗng, cổng 0; từ chối `0.0.0.0`, multicast và broadcast làm địa chỉ server.
- **Cấu hình mạng:** không có `[network]` thì địa chỉ như cũ; khóa sai thì thoát; `server` nghe ngoài loopback mà thiếu `allowed_clients` thì không khởi động; tham số dòng lệnh thắng ini; `local_ip` loopback với server ở ngoài thì báo cấu hình sai.
- **Lọc nguồn:** hai tiến trình trên `127.0.0.2` (server) và `127.0.0.3` (cmdline): IP được phép thì chạy; IP khác thì server không trả lời và bộ đếm tăng; reply đúng TID, notify, heartbeat từ IP khác thì bị bỏ; gói đến ngay lúc mở cổng cũng bị lọc; đóng peer cuối rồi gửi gói tới thì bị bỏ; hai peer cùng địa chỉ, đóng một, peer kia vẫn chạy.
- **Firmware qua mạng:** ini cũ còn `dir`, thêm `[network]` ngoài loopback: firmware tắt và in lý do; có `allow_network = true` thì bật.
- **Đua thread (ASan, TSan):**
  - nhiều thread gọi API trong lúc `deinit`: số callback bằng số lời gọi trả OK, không cái nào sau khi `deinit` trả về;
  - `openPeer` đua với `deinit` rồi `init`;
  - hai thread cùng `init`; hai thread cùng `deinit` (một OK, một "đang dừng" hoặc "chưa init");
  - ép đan xen "worker dựng lỗi" với "`api` xác nhận", ở cả hai thứ tự;
  - callback không bao giờ chạy trên thread đang gọi lệnh, kể cả khi dựng command lỗi.
- **Trong callback:** `deinit` bị từ chối ở cả ba loại (kết quả, notify, bị hủy); exception của app trong callback thường và callback bị hủy; gọi lệnh khác từ callback chạy được.
- **Header:** biên dịch bằng `gcc -std=c99` (WSL đã có `gcc`, kiểm 30/12/2026).
- **`cmdline`:** chạy tiến trình thật với `server`, đưa lệnh qua pipe rồi so dòng in ra, theo cách của `tests/app_run.sh`:
  - hai dòng trong một lần ghi khi pipe còn mở; dòng dài hơn bộ đệm; hết stdin;
  - SIGINT lúc đang chờ kết quả;
  - nhập 261, -1, chuỗi rỗng, chữ.

**Test tự động không phủ được mạng thật:** các địa chỉ `127.0.0.x` vẫn là một máy, nên không kiểm được tường lửa, MTU, mất gói và độ trễ. Cần một lần chạy tay trên hai board thật trước khi duyệt cuối: đủ các nhóm lệnh, rút dây mạng rồi cắm lại, và một lần nâng cấp firmware vào thư mục thử.

## 8. Câu hỏi cho Lang

| # | Câu hỏi | Lựa chọn | Khuyến nghị |
|---|---|---|---|
| 1 | API kiểu gì? | (a) C + callback như mẫu; (b) C++ | (a) |
| 2 | Tên hàm? | (a) `NEMGMT_API_setGpio`, giống mẫu; (b) `nemgmt_set_gpio` | (a) |
| 3 | Đợt đầu gồm lệnh nào? | (a) đủ như §1.2, gồm 13 lệnh thiết bị chưa có command phía client; (b) chỉ các lệnh đã có command | (a) |
| 4 | `client/` thì sao? | (a) giữ cách viết, thêm đọc `[network]` như `cmdline`; (b) không đụng tới; (c) viết lại trên API | (a). Lang nói "như trong client", mà `client` chưa có phần này |
| 5 | Bản PetaLinux có `nemgmt-cmdline` và header không? | (a) có, `nemgmt-cmdline` là **gói riêng**, header ở gói `-dev`; (b) gộp `cmdline` vào gói `nemgmt`; (c) không | (a). Ảnh giao khách chỉ cần không chọn gói này là bỏ được công cụ có RESET và nạp firmware |
| 6 | **(G5)** Mở cổng ra mạng với mức bảo vệ nào? | (a) chấp nhận bốn rủi ro còn lại ở §6.3, kèm năm biện pháp bắt buộc; (b) như (a) nhưng danh sách IP không bắt buộc, chỉ cảnh báo; (c) chờ làm xác thực rồi mới mở | (a), với **hai điều kiện**: (i) hai board ở trên mạng điều khiển tách riêng, còn mạng chung thì khuyến nghị (c); (ii) phải có xác thực trước khi nối phần cứng thật hoặc dùng kho firmware thật |

**Cho câu 6** [CẦN XÁC NHẬN: hai board nằm trên mạng riêng hay mạng chung với máy khác? IP cố định hay cấp động? IP động thì không dùng danh sách IP ổn định được.]

Điều kiện (ii) sẽ được ghi thành điều kiện dừng ở ARCHITECTURE §4.9 khi cập nhật tài liệu.

[CẦN XÁC NHẬN: hạn chờ của các lệnh thiết bị (1 s, 5 s, 15 s) vẫn là giả định trong code, `DeviceCommandTypes.h:25`. Bên FPGA đã xác nhận chưa?]

## 9. Review của Tú

**Kết luận: đồng ý phương án (A), có điều kiện.** Vòng đầu: 2 phát hiện Cao, 6 TB, 6 Thấp (F1–F14); Quân chấp nhận cả 14.

| Mã | Mức | Phát hiện | Xử lý |
|---|---|---|---|
| F1 | Cao | Callback "bị hủy" có thể chạy sau `deinit`, trên thread của app | Sửa §5.3, §5.5 |
| F2 | Cao | Chưa định nghĩa `deinit` đua với lời gọi từ thread khác | Sửa §5.5 |
| F3 | TB | Chưa nói cách nhận ra `deinit` trong callback | Sửa §5.3 |
| F4 | TB | Callback "bị hủy" chạy ngoài `guarded`, từ destructor | Sửa §5.3, §6.2 |
| F5 | TB | Mã kết quả dễ hiểu sai | Sửa §5.2, §6.2 |
| F6 | TB | `poll` cùng `fgets` bị kẹt; Ctrl-C lúc đang chờ | Sửa §5.6 |
| F7 | TB | `isValid()` không đủ; ép kiểu hẹp | Sửa §1.2, §5.2, §5.6; bảng kiểm chuyển LLD |
| F8 | TB | `init` làm gì khi thiếu phần cần thiết | Sửa §5.5 |
| F9 | Thấp | Ngữ nghĩa `closePeer` | Chuyển LLD (§5.7) |
| F10 | Thấp | Cách `DeviceRequestCommand` nhận request | Chuyển LLD (§5.7) |
| F11 | Thấp | `deinit` có thể lâu hoặc treo | Sửa §6.2; ghi header ở LLD |
| F12 | Thấp | Không có `[log]` thì log lẫn vào output | Sửa §5.5 |
| F13 | Thấp | Cách kiểm loopback | Không còn áp dụng sau lời Lang; đổi thành kiểm địa chỉ hợp lệ (§5.7) |
| F14 | Thấp | Struct cấu hình không có cỡ | Sửa §5.2 (`struct_size`); chi tiết ở LLD |
| F15 | Thấp | Đổi trạng thái của đối tượng bọc phải thử lại | Chuyển LLD (§5.7) |
| F16 | Thấp | Trả "lỗi nội bộ" nhưng gói có thể đã gửi | Sửa §5.2, §6.2; bắt exception chuyển LLD (§5.7) |
| F17 | Thấp | `GetDeviceInfoCommand` không có `onShutdown` | Sửa câu ở §5.3, giữ nguyên command |
| F18 | Thấp | Hai thread cùng gọi `deinit` | Sửa §5.2, §5.5: mã "đang dừng" |
| F19 | TB | Đánh giá nhẹ rủi ro ra lệnh sau biện pháp | Sửa §6.3: tách mạng riêng, mạng chung |
| F20 | TB | Notify và heartbeat giả không cần TID | Sửa §5.8, §6.3 |
| F21 | TB | Khe hở lúc mở cổng | Sửa §5.8 |
| F22 | TB | "Danh sách trống" có hai nghĩa ngược nhau | Sửa §5.8: hai chế độ |
| F23 | TB | Tắt firmware trong ini mẫu không đụng tới board đã cài | Sửa §5.8: khóa `allow_network` |
| F24 | Thấp | Thiếu ba rủi ro: phát lại, chiếm phiên, làm đầy hàng đợi | Sửa §6.3 |
| F25 | Thấp | In, ghi log theo từng gói | Sửa §6.3, làm ở bước 3 |
| F26 | Thấp | Cách đọc `allowed_clients` | Chuyển LLD (§5.7) |
| F27 | Thấp | Khóa lạ trong `[network]` | Sửa §5.8: là lỗi |

**Tú đọc lại 30/12/2026:** F1, F2 đóng; F15–F18 là phát hiện của lần đọc lại này. **Review §5.8 và §6.3 (F19–F27):** không có mức Cao; đưa Lang duyệt được sau khi sửa F19–F23. Đã sửa ở bản này; Quân quyết định không cần đọc lại.

**Tú đã kiểm và thấy đúng** (đọc code, không chạy):

- Reply đua với timeout vẫn cho đúng một kết quả (`worker.cpp:353`, `:388`, `:397`); `create` đua với `Shutdown` không mất event (`worker.cpp:72`).
- Thread của từng loại callback đúng như bảng §5.3. App gọi lại API từ callback không deadlock, với điều kiện F1 và F2 được sửa.
- `init` lại sau `deinit` được.
- MsgID ở §1.2 khớp `IMessage.h`; đúng là 13/15 lệnh chưa có command phía client và 4 lệnh đọc trả FAIL.
- Layering ổn; chuyển phần đọc `[log]` sang `platform/ini/LogIni.h` ổn.

## 10. Quyết định của Lang (PO)

**Duyệt, 30/12/2026 (QĐ-102, Q-101).** Lang: "duyệt, chọn khuyến nghị cả sáu câu, mạng riêng, IP cố định". Phương án A; sáu câu ở §8 đều chọn (a). Mạng giữa hai board: mạng riêng, IP cố định, nên câu 6 chọn (a) với điều kiện (ii): phải có xác thực trước khi nối phần cứng thật hoặc dùng kho firmware thật. Hạn chờ của lệnh thiết bị phía FPGA: Lang chưa trả lời, giữ giá trị hiện có.
