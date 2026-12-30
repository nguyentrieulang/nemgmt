# LLD — Bản tin thiết bị, bước 2: bản tin lệnh thiết bị (15 lệnh) và 2 command mẫu

| | |
|---|---|
| Phiên bản | 1.4 (2026-12-19). 1.4 theo hai chốt của Lang 19/12/2026 ("mỗi lệnh một command riêng, tách luôn các lớp bản tin nhé"): G16 chốt (a); **mỗi lớp bản tin một cặp file tên bằng tên lớp** trong `platform/message` (§4.4.5, §4.4.6, §4.4.9). 1.0 Lan soạn; 1.1 Dũng duyệt và sửa thẳng (mục "Duyệt" cuối file); 1.2 G12 chốt: bộ đóng phần cứng kèm `0D 0A`; 1.3 theo review code của Lang: **mỗi lệnh một command phía server, tự chứa phép đóng thân của mình** (§4.8–§4.10), bỏ bộ đóng gộp `DeviceHwEncoder` và command chung `DeviceResponderCommand`. Bản 1.1 gộp hai chốt của Lang 19/12/2026 (QĐ-034): "bốn trường rời, server tự ghép thành word 32 bit" và "tất cả bản tin trao đổi giữa client và server sẽ là trường rời; việc gửi, nhận xuống phần cứng sẽ được đóng theo đúng format" (§2.2, §3 C13, C14) |
| Đề xuất / HLD | `docs/DE-XUAT-KT-ban-tin-thiet-bi.md` bản 3.1, mục 1.1, 4.1 (dải MsgID, STATUS, bảng 17 lệnh, timeout theo lệnh), 5.1, 5.5, 6 (dòng "2."), 7. Duyệt: Lang, QĐ-032 (19/12/2026). Phiếu: GV-20261219-02 |
| Nguồn lệnh | `docs/UART_COMMANDS.doc` (nội dung do Quân trích ở phụ lục phiếu GV-20261219-02) |
| Code nền | `main` tại `1d4a453` (bước 1 đã commit, QĐ-033: `IMessage.h` header 14 byte, `stampWireLengthAndSeq`, `wireValueLength`, `droppedBadLength`). Dũng đã đối chiếu lại các trích dẫn B1–B12 trên code này: khớp |
| Nhánh thực hiện | `main` (QĐ-030), không tạo nhánh |
| Mẫu | `docs/LLD-ban-tin-thiet-bi-step1.md` |
| Chạm kiến trúc hệ thống | **Không ngoài QĐ-032** (Dũng phán ở §4.1). Dùng đúng: dải MsgID `0x11xx/0x21xx`, `STATUS` 1 byte đầu reply, VALUE cố định theo MsgID. Chỉ **thêm file** vào ba thư mục có sẵn (`message`, `messaging`, `command`), không đổi layering, không thêm thư mục/module, không đổi `Makefile`/`SUBDIRS`. Lưu ý: ranh giới client ↔ server ↔ phần cứng của QĐ-034 lệch đề xuất mục 1.1 điểm 1/6 ở **bước 3a/3b** (§2.3 D10), không ảnh hưởng bước 2 |
| Tương thích | Chỉ **thêm** MsgID mới và lớp mới; không đổi API đang có, không đổi bản tin cũ. Phụ thuộc bước 1 (header 14 byte) |

---

## 1. Bối cảnh cần biết (code trên cây làm việc)

| # | Sự thật đã đọc trên code | Chỗ |
|---|---|---|
| B1 | Header 14 byte, packed, lưu thô big-endian: `mMsgID, mLen, mTidSeq, mTidRnd, mSeq`. `kMsgHeaderSize == 14` | `platform/message/IMessage.h:15-31` |
| B2 | `IIPBaseMessage::decode(uint8_t buf[], uint16_t len)` chép đúng 14 byte header, trả `kMsgHeaderSize`, không đụng Length; `encode` cũng chỉ chép header, trả 14 | `IMessage.cpp:10-21` |
| B3 | Luật bước 1: lớp dẫn xuất chỉ **nối VALUE sau header** trong `encode` và trả **tổng số byte**; **không** đặt Length. Router đóng dấu `Length = n − 14`, `SEQ = 0` sau `encode` (`stampWireLengthAndSeq`) | `MessageRouter.cpp:236-241`, `IMessage.h:40-46` |
| B4 | `onReceive` kiểm `len == 14 + Length` (đếm `droppedBadLength`), kiểm nibble MsgID (`Unknown` → `droppedBadMessage`), rồi `factory()` + `decode(buf, len)`; `decode < 0` → `droppedBadMessage`. **Thiếu factory vẫn giải mã header** (thành `IIPBaseMessage`) để reply không thành timeout im lặng | `MessageRouter.cpp:257-285` |
| B5 | Reply tới `onReceive` đi `TidTable::find(tid)` → `deliverReply` tới command đang chờ; request có handler → `registerCommand<T>` tạo command trên worker | `MessageRouter.cpp:289-299`, `MessageRouter.h:75-85` |
| B6 | `Context::sendRequest(std::unique_ptr<IIPBaseMessage>, Peer, timeoutMs)` trả tid (0 = lỗi); `sendReply(rsp, to, tid)`. Timeout đã là **tham số từng lần gọi**, không phải đổi platform | `worker/Context.h:37-42` |
| B7 | `WorkerManagement::create<T>(initial, args...)` copy args lúc tạo; client mẫu gọi `create<SamplePeriodicRequestCommand>(nullptr, to)` | `worker/worker.h:196`, `client/client.cpp:51` |
| B8 | Command được phép include `message` (`ICommand.h` đã include `../message/IMessage.h`); `message` không được include `messaging/worker/command/transport` | `command/ICommand.h:5`; AGENTS.md §3 |
| B9 | Makefile của `message`, `command`, `messaging` đều dùng `$(wildcard *.cpp)` (file mới được build tự động); `tests/Makefile` gom `platform/{…command message messaging}/*.cpp` và `tests/*_test.cpp` bằng wildcard | `platform/message/Makefile:18`, `tests/Makefile:5-7` |
| B10 | Chưa có MsgID nào trong `0x11xx`, `0x21xx`, `0x31xx` (đề xuất mục 4.1 đã grep; LLD này grep lại ở §6) | đề xuất 4.1 |
| B11 | Test: `TEST(tên) {…}`, `CHECK/REQUIRE`; chạy một ca: `./build/run_tests_plain <tên>`. Cổng UDP đã dùng: `39011-39070`; test router với hai `openUdp` + handler: `router_test.cpp:380-392` | `tests/testlib.h`, `test_main.cpp:24-37` |
| B12 | `HeartbeatMsg`/`SampleMsg` **không có VALUE**; bước 2 là lần đầu có lớp bản tin mang VALUE | `HeartbeatMsg.cpp`, `sample_msg.cpp` |

### Hình 1 — Thành phần (mục "MỚI" là file tạo ở bước này)

```mermaid
flowchart LR
  subgraph msg["platform/message (Long)"]
    ids["MỚI DeviceMsgIds.h: hằng MsgID 0x11xx/0x21xx, tag"]
    codec["MỚI DeviceMsgCodec.h: putU16/putU32/getU16/getU32 big-endian"]
    breq["MỚI DeviceRequest: lớp cơ sở, decode kiểm Length cố định"]
    brep["MỚI DeviceReply: lớp cơ sở, STATUS 1 byte đầu, dữ liệu chỉ khi OK"]
    reqs["MỚI 8 lớp request, mỗi lớp một cặp file tên bằng tên lớp: DeviceEmptyRequest.h, SetGpioRequest, … ; GpioTiming dùng chung (1.4)"]
    reps["MỚI 5 lớp reply, mỗi lớp một cặp file: DeviceStatusReply.h, ReadGpioReply, … (1.4)"]
    gom["MỚI DeviceRequests.h, DeviceReplies.h: header gom, chỉ #include (1.4)"]
    fac["MỚI DeviceMsgFactory: makeDeviceMessage(id), kDeviceMsgIds[30]"]
    base["IMessage.h: IIPBaseMessage (có sẵn)"]
  end
  subgraph rt["platform/messaging (Long)"]
    reg["MỚI DeviceMessages: registerDeviceMessages()"]
    router["MessageRouter (có sẵn, không đổi)"]
  end
  subgraph cmd["platform/command (Long, Lang chỉ định)"]
    types["MỚI DeviceCommandTypes.h: DeviceResult, timeout theo lệnh"]
    c1["MỚI SetGpioCommand (client)"]
    c2["MỚI ReadFlashIdCommand (client)"]
    rbase["MỚI DeviceResponderBase (server, chung): isValid, đóng khung TAG + thân + 0D 0A, in hex, sendReply; frameDeviceHw, hwToHex"]
    rval["MỚI 7 command server có VALUE: SetGpioResponderCommand, … mỗi lệnh một cặp file, tự có encodeBody"]
    rnov["MỚI 8 command server không VALUE: SaveGpioResponderCommand, … mỗi lệnh một cặp file, thân rỗng"]
  end
  subgraph app["server/ (Long)"]
    srvapp["server.cpp: registerDeviceResponders()"]
  end
  subgraph tst["tests (Vân)"]
    sim["MỚI device_sim.h: server giả lập qua UDP (vai server, nhận bản tin trường rời; không giả lập FPGA)"]
    t1["MỚI device_msg_test.cpp, device_cmd_test.cpp"]
  end
  subgraph srv["Xuống phần cứng (NGOÀI bước này, bước 3a)"]
    bit["Gửi bytes đã đóng xuống FPGA, khung GFP, đọc và mở reply của thiết bị"]
  end
  breq --> base
  brep --> base
  reqs --> breq
  reps --> brep
  fac --> reqs
  fac --> reps
  fac --> ids
  reqs --> codec
  reps --> codec
  gom --> reqs
  gom --> reps
  reg --> fac
  reg --> router
  c1 --> reqs
  c1 --> reps
  c2 --> reqs
  c2 --> reps
  c1 --> types
  c2 --> types
  sim --> router
  t1 --> sim
  rval --> rbase
  rnov --> rbase
  rval --> reqs
  rbase --> reps
  reg -->|"registerDeviceResponders: registerCommand từng lệnh (15 dòng)"| rval
  reg -->|"registerCommand từng lệnh"| rnov
  srvapp --> reg
  rbase -.->|"bytes chỉ in ra, chưa gửi"| bit
```

Mũi tên liền là "include/phụ thuộc"; mọi mũi tên hợp lệ theo layering hiện hành. Mũi tên đứt chỉ ranh giới: bản tin client ↔ server chỉ mang trường logic rời; server đóng format phần cứng (bước 2: chỉ in ra) (QĐ-034). `messaging/DeviceMessages` include header của 15 command server để gọi `registerCommand<T>`: chiều `messaging → command` đã có (`MessageRouter.h:79-88`).

### Hình 1b — Ranh giới client ↔ server ↔ phần cứng (QĐ-034)

```mermaid
flowchart LR
  cli["Client: SetGpioCommand, ReadFlashIdCommand (bước 2)"]
  srvp["Server: command riêng của từng lệnh (vd SetGpioResponderCommand) nhận 0x11xx trường rời, đóng format phần cứng, in hex, trả 0x21xx"]
  hw["Phần cứng FPGA (RFU)"]
  cli -->|"bản tin 0x11xx: index, pOn, tOn, pOff, tOff (trường rời, big-endian)"| srvp
  srvp -->|"bản tin 0x21xx: STATUS + trường rời"| cli
  srvp -.->|"format phần cứng TAG + VALUE, CR LF, vd 01 05 80 01 00 02 0D 0A: bước 2 chỉ in, bước 3a mới gửi"| hw
  hw -->|"reply của thiết bị theo format phần cứng"| srvp
```

---

## 2. Phạm vi

### 2.1 Làm

1. **Bản tin** cho đủ **15 lệnh đang dùng** của `UART_COMMANDS.doc`: 15 MsgID request `0x1100 + tag`, 15 MsgID reply `0x2100 + tag`, 13 lớp C++ (§4.2–§4.4), factory, đăng ký.
2. **Hai command mẫu**: `SetGpioCommand` (`SET_GPIO`) và `ReadFlashIdCommand` (`READ_S25FL064L_ID`), timeout theo lệnh (§4.6). Đúng như đề xuất mục 6 dòng "2." (command chỉ 1-2 lệnh mẫu).
3. **Server giả lập** qua UDP trong test (`tests/device_sim.h`): đóng vai **server** (nhận bản tin trường rời, trả reply), không giả lập FPGA và không đóng format phần cứng.
4. **Phía server, chưa xuống phần cứng** (Lang 19/12/2026: "nếu lệnh nào có encode thì làm luôn phần encode và in ra màn hình chỗ onMessage nhé, chưa làm đẩy xuống phần cứng"): **mỗi lệnh một command phía server** (Lang 19/12/2026, review code: "việc encodeBody của từng message nên đẩy vào từng command, để sau này dễ maintain và chia việc, không nên gộp"): 15 lớp `<Lệnh>ResponderCommand`, lệnh có VALUE tự chứa hàm đóng thân thuần `encodeBody` của mình (§4.8); phần chung nhỏ `DeviceResponderBase` (§4.9): kiểm `isValid()`, đóng khung `TAG + thân + 0D 0A`, **in hex ra màn hình** trên thread worker, trả reply STATUS; **không** gửi xuống phần cứng (không driver, không kênh FPGA, không `IFrameEndpoint`: bước 3a). App `server/` đăng ký responder để demo.
5. Khoảng 15 ca test (§7).

### 2.2 Ngoài phạm vi

- **Format phần cứng** (Lang, 19/12/2026, QĐ-034): bản tin client ↔ server chỉ mang **trường logic rời, mỗi trường nguyên byte, big-endian** (vd `SET_GPIO` mang `pOn`, `tOn`, `pOff`, `tOff` thành bốn trường, không mang timing word 32 bit). Lớp bản tin **không** ghép/tách bit. Việc ghép trường rời thành word 32 bit là việc của **server**: bước này làm phép đóng và **chỉ in ra** (§4.8, §4.9). **Ngoài bước 2**: gửi bytes xuống FPGA, khung GFP, đọc reply thật của thiết bị và mở reply đó ra trường rời (bước 3a trở đi, sau khi Lang trả lời D10).
- Command cho 13 lệnh còn lại (bản tin của chúng **có** trong bước này; command làm sau khi FPGA trả lời mục 7 của đề xuất).
- Tag `0x08` (`REPORT`) và `0x10` (`xADC_READ`): **dự trữ**, không có lớp, không đăng ký, không hằng MsgID request/reply (chỉ có ghi chú).
- Kênh FPGA, `IFrameEndpoint`, chia/ghép mảnh (bước 3a, 3b). Mọi bản tin bước này tối đa 716 byte (`READ_GPIO` 100 mục), vừa một khung 2048.
- Dải notify `0x31xx` (chưa định nghĩa).
- Sửa `ARCHITECTURE.md`/`DESIGN-*.md` (Dũng, §8).

### 2.3 Chỗ khác đề xuất (HLD) và khác UART doc

| # | Đề xuất / UART doc | LLD này | Lý do |
|---|---|---|---|
| D1 | Đề xuất chưa nói reply có dữ liệu khi `STATUS != 0` hay không | **Không có dữ liệu**: `STATUS != 0` ⇒ `Length == 1` [GIẢ ĐỊNH, §3 C8] | Dữ liệu của lệnh lỗi vô nghĩa; giữ decode đơn giản và chặt. Phương án khác ở §4.3, [CẦN XÁC NHẬN] FPGA (câu hỏi 14) |
| D2 | Đề xuất: "decode phải kiểm Length đúng kích thước VALUE" | Làm đúng, **cộng** kiểm `MsgID` khớp lớp và `STATUS ∈ {0,1,2}`. **Kiểm miền giá trị** (index < 100, device ≤ 1…) **không** ở `decode` mà ở `isValid()` (§4.4.5) | `decode` chỉ bác **sai khung**; thiết bị phải **nhận được** request ngoài miền để trả `FAIL` (UART doc); phía host dùng `isValid()` chặn trước khi gửi |
| D3 | UART doc: reply bằng **chữ**, `READ_GPIO` nhiều dòng cách 300 ms | Reply nhị phân; `READ_GPIO` là **một** reply `COUNT + COUNT × [index, pOn, tOn, pOff, tOff]` | QĐ-032 (một reply), QĐ-034 (trường rời). Thời gian lệnh do server/firmware quyết, [CẦN XÁC NHẬN] (§9) |
| D4 | UART doc: `READ_MAX2871_DIE_ID` không có `OK/FAIL` | Có `STATUS` đầu như mọi reply; trường `status` của UART thành `readStatus` trong dữ liệu | Thống nhất khuôn reply; tránh nhầm `STATUS` giao thức với `status` của chip |
| D5 | UART doc: một message nối nhiều lệnh | Mỗi lệnh một bản tin/TID | Đã chốt, đề xuất 5.5 điểm 4 |
| D6 | UART doc: "tag khác bảng ⇒ cả message `CMD FORMAT FAIL`" | Request MsgID dự trữ/không đăng ký: phía platform không có handler, bỏ (`droppedNoHandler`); phía thiết bị trả gì là [CẦN XÁC NHẬN] | Không giả định hành vi firmware |
| D7 | UART doc mục 1 nhắc "table in section 4", bảng ở mục 2 | Chỉ ghi nhận | Lỗi tài liệu nguồn |
| D8 | UART doc: `SET_GPIO` mang timing word 32 bit (bit 31 `p_on`, 30..16 `t_on`, 15 `p_off`, 14..0 `t_off`); `READ_GPIO` in từng mục `p_on, on, p_off, off` | `SET_GPIO` VALUE = `index(1), pOn(1), tOn(2), pOff(1), tOff(2)` = 7; `READ_GPIO` mỗi mục cùng năm trường = 7 byte | **Đã chốt** (Lang 19/12/2026, QĐ-034): "bốn trường rời, server tự ghép thành word 32 bit"; "tất cả bản tin trao đổi giữa client và server sẽ là trường rời". Server ghép/tách word |
| D9 | **Đề xuất mục 4.1, bảng 17 lệnh**: `SET_GPIO` VALUE `index(1), word(4)` = 5; `READ_GPIO` reply `COUNT × [index(1), word(4)]`, tối đa 502; mục 3 dòng (e) và 5.5 điểm 3 nhắc "≤ ~510 byte" | Length 7 và `2 + 7×COUNT` (tối đa 702) | QĐ-034. Đề xuất phải sửa (Dũng, sau lượt duyệt này); không đổi kiến trúc: vẫn VALUE cố định theo MsgID, vẫn vừa một khung 2048 |
| D10 | **Đề xuất mục 1.1 điểm 1 và 6, Hình 2 mục 1.3, bước 3a/3b**: thiết bị FPGA nói **cùng khuôn bản tin** với platform (header 14 byte, VALUE theo bảng 4.1) qua `IFrameEndpoint` | QĐ-034: bản tin 0x11xx/0x21xx là **client ↔ server**; server đóng/mở **format phần cứng** khi gửi/nhận xuống FPGA (Hình 1b) | Không ảnh hưởng bước 2 (chỉ UDP client ↔ server). Ảnh hưởng **bước 3a/3b**: kênh FPGA chở bản tin 14 byte với VALUE trường rời, hay format riêng của phần cứng? Đây là câu hỏi kiến trúc (định dạng trên dây xuống FPGA) **phải đưa Lang** trước LLD bước 3a (§10) |

Bảng 17 lệnh của đề xuất mục 4.1 khớp UART doc về thứ tự lệnh, tag, dự trữ 0x08/0x10 và các lệnh khác; **lệch** ở `SET_GPIO`/`READ_GPIO` theo QĐ-034 (D9).

---

## 3. Ràng buộc (kiểm chứng được)

| # | Ràng buộc | Cách kiểm |
|---|---|---|
| C1 | Mọi số nhiều byte **big-endian**, đọc/ghi qua `getU16/getU32/putU16/putU32` (`memcpy` + `ntohs/htons`), **không** ép kiểu con trỏ lệch hàng | Test byte trên dây (D1, D5, D6) |
| C2 | `decode` kiểm `len`/Length **trước** khi đọc VALUE; không đọc quá `len`; không giữ con trỏ vào `buf` | ASan chạy test; D2, D3, D5 |
| C3 | `decode` thành công ⇔ `getMsgID()` khớp lớp, `len == 14 + Length`, `Length` đúng kích thước VALUE theo MsgID (hoặc luật `COUNT` của `READ_GPIO`). Trả `14 + Length` (> 0). Sai bất kỳ điều nào trả `-1` | D2, D3 |
| C4 | `decode` **không** ghi log (dữ liệu không tin cậy, tránh ngập log); router đếm `droppedBadMessage` | Đọc code; D12 |
| C5 | `encode` chỉ nối VALUE sau header, trả tổng byte; **không** đặt Length/SEQ (router đóng dấu). Test gọi `stampWireLengthAndSeq` sau `encode` khi muốn giải mã lại | D1 |
| C6 | Tag `0x08`, `0x10`: không lớp, không hằng MsgID, không đăng ký; `makeDeviceMessage(0x1108/0x2108/0x1110/0x2110)` trả `nullptr` | D8 |
| C7 | Layering: `platform/message` không include `messaging/worker/command/transport`; `messaging/Device*` và `command/*` chỉ include theo chiều đã có | Lệnh grep §6 |
| C8 | Reply: `STATUS ∈ {0,1,2}` (khác thì `decode` = -1). `STATUS == 0` ⇒ `Length == 1 + dữ liệu`; `STATUS != 0` ⇒ `Length == 1` [GIẢ ĐỊNH] | D3, D4 |
| C9 | `READ_GPIO` reply: `COUNT ≤ 100`, `Length == 2 + 7 × COUNT`, mỗi `index ≤ 99`, **không trùng**, `pOn ≤ 1`, `pOff ≤ 1`, `tOn ≤ 0x7FFF`, `tOff ≤ 0x7FFF` [GIẢ ĐỊNH G11]; thứ tự tùy ý | D5 |
| C10 | `isValid()` của request chỉ đọc trường, không tác dụng phụ; `decode` **không** gọi `isValid()` | D7 |
| C11 | Command mẫu: `ResultCallback` gọi **đúng một lần** (trừ khi bị `Shutdown`), trên thread worker; không chặn; request ngoài miền **không gửi** | D9–D11 |
| C12 | Không đổi `IMessage.h`, `MessageRouter.*`, `Makefile`, `SUBDIRS`, layering. File có sẵn duy nhất bị sửa: `server/server.cpp` (đăng ký responder, §4.9) và tùy chọn `client/client.cpp` (G15) | `git diff --stat` chỉ có file mới + `server/server.cpp` (+ `client/client.cpp`) + `docs` |
| C15 | Phía server bước 2 **không** mở kênh/thiết bị nào mới, không thread mới, không ghi ra file/thiết bị: bytes phần cứng chỉ đi vào `printf` trên thread worker. Các hàm `encodeBody` của từng command, `frameDeviceHw`, `hwToHex` là hàm thuần (không trạng thái chung, không log) | Đọc code; grep §6 không có `open(`/`write(` trong `DeviceResponderBase.*` và 15 file `*ResponderCommand.*` thiết bị |
| C13 | **Không mã hóa bit trong lớp bản tin**: mọi trường là `uint8_t/int8_t/uint16_t/uint32_t` nguyên; không có hàm ghép/tách bit (không dựng timing word từ `pOn/tOn/pOff/tOff`, không tách ngược) | Đọc code; grep §6: không có `<<`/`>>` trong mọi file lớp bản tin thiết bị của `platform/message` (biến `MSGF` ở §6: `Device*` trừ `DeviceMsgCodec.h`, `GpioTiming.*`, 11 cặp `*Request.*`/`*Reply.*` theo tên lớp) (codec byte-order nằm riêng ở `DeviceMsgCodec.h`, dùng `htons/ntohl`) |
| C14 | **Quy tắc trường rời (Lang 19/12/2026, QĐ-034)**: bản tin client ↔ server chỉ chứa **trường logic rời**, nguyên byte, big-endian; **không trường nào là nhiều giá trị nén chung theo bit**. Đóng/mở format phần cứng (word GPIO 32 bit, khung xuống FPGA, reply của thiết bị) là việc của **server**, ngoài lớp bản tin; ở bước 2 chỉ có phép **đóng** request rồi in ra (`encodeBody` trong command server của từng lệnh, §4.8), không gửi, không mở reply thiết bị. Rà 15 lệnh: bảng dưới | Đọc §4.2; review |

Rà 15 lệnh theo C14 (Dũng):

| Trường | Kết luận | Lý do |
|---|---|---|
| `SET_GPIO` timing word, `READ_GPIO` từng mục | **Tách** thành `pOn(1), tOn(2), pOff(1), tOff(2)` | Bốn giá trị nén chung; Lang chốt |
| `DAC61416_SET.code(2)` | Giữ | Một giá trị 0..4095 trong u16, không nén chung trường nào |
| `DAC_SET_FREQ.freqMHz(4)` | Giữ | Một giá trị |
| `ADL4355_SET.gainDb`, `channel`, `fastAttack`; `DAC61416_SET.device/channel/range`; `MANUAL_TEST_GPIO.flag` | Giữ | Mỗi trường một giá trị, đã tách sẵn |
| `READ_S25FL064L_ID` `mfgId/memType/memCapacity`, `READ_AD5270_RDAC.rdac`, MAX2871 `readStatus/die/adc/adcv/vco` | Giữ | Mỗi trường một giá trị |
| `MANUAL_GPIO_MASK.mask18/1C/20` (u32) | Giữ **[GIẢ ĐỊNH G10]** | Mỗi bit là cờ của một GPIO: về hình thức là 32 cờ nén chung, nhưng "mặt nạ" là một giá trị logic (tập GPIO). Phương án khác: danh sách chỉ số GPIO bật, server tự dựng mặt nạ |
| `SET_GPIO_CMD.value(4)` | Giữ **[GIẢ ĐỊNH G10]** | Lệnh này *chính là* "ghi thanh ghi thô" (`0x2C + regIndex×4`); nội dung thanh ghi chưa có tài liệu. Phương án khác: bỏ lệnh khỏi giao diện client ↔ server hoặc tách trường khi FPGA mô tả thanh ghi |
| MAX2871 `reg6(4)` | Giữ **[GIẢ ĐỊNH G10]** | Thanh ghi thô dùng chẩn đoán, các trường đã giải mã (`die`, `adc`, `adcv`, `vco`) đi kèm. Phương án khác: bỏ `reg6`, chỉ giữ trường đã giải mã (Length reply 6 = STATUS + 5) |

---

## 4. Thiết kế chi tiết

### 4.1 Đặt code ở đâu

Đề xuất mục 5.1 chỉ liệt kê file **có sẵn** cần sửa, **không** nói thư mục cho lớp bản tin thiết bị. Các lựa chọn:

| | Phương án | Makefile / SUBDIRS | Chạm kiến trúc? |
|---|---|---|---|
| **A (khuyến nghị)** | File mới **phẳng** trong `platform/message/` (bản tin, factory), `platform/messaging/` (đăng ký), `platform/command/` (command) | Không đổi (wildcard, B9) | Không: thêm file vào module có sẵn, đúng layering hiện hành, nằm trong QĐ-032 |
| B | Thư mục con `platform/message/device/` | Phải sửa `platform/message/Makefile` (wildcard không xuống thư mục con) và `tests/Makefile` (`PLATFORM_DIRS`) | Chạm cấu trúc build → **`[CHỜ DUYỆT KT]`** |
| C | Module mới `platform/device/` (thư viện `libccdevice.a`) | Thêm vào `SUBDIRS` gốc, `tests/Makefile` | Thêm module/thư viện, đổi `SUBDIRS` → **`[CHỜ DUYỆT KT]`** |

LLD viết theo **A**. Nếu Lang muốn B hoặc C, đổi đường dẫn ở §8; nội dung lớp không đổi.

**Phán quyết Dũng (19/12/2026): phương án A nằm trong QĐ-032, làm được; không phải `[CHỜ DUYỆT KT]`.** Căn cứ:
1. Đối chiếu định nghĩa QUY-TRINH-PO §3.4: A **không** thêm/tách module hay thư viện (ba thư mục đã có, đã nằm trong `libccplatform.a`); **không** đổi phụ thuộc (`message` → chỉ `IMessage.h`; `messaging` → `message`; `command` → `message`, đều là chiều đã có: `ICommand.h:6`, `MessageRouter.h`); **không** đổi cấu trúc build (wildcard, B9).
2. QĐ-032 duyệt đề xuất mục 6 dòng "2.": "MsgID `0x11xx/0x21xx`, các lớp bản tin theo bảng 17 lệnh, `registerMessage`, … command mẫu". Đề xuất mục 2 đã đánh "Cấu trúc build — không đổi (Makefile của từng module gom `*.cpp`)", tức đã giả định lớp mới nằm trong module có sẵn; mục 2 cũng không liệt kê lớp bản tin thiết bị là "thành phần mới" (chỉ `FrameAssembler`, `FrameChannel`, `IFrameEndpoint`). Hình 2 (mục 1.3) đặt "Command thiết bị" ở tầng "Ứng dụng và command", đúng tầng của `platform/command` hôm nay.
3. Tiền lệ: bản tin cụ thể của ứng dụng đã nằm trong lõi (`message/sample_msg.*`, `HeartbeatMsg.*`), command mẫu đã nằm trong `command/` (`Sample*Command`, `SampleResponderCommand`), và đề xuất 5.1 dự định ghi dải MsgID thiết bị vào `ARCHITECTURE.md` §4.5 như một phần giao thức của platform.
4. Phần "chưa chắc" duy nhất là câu hỏi sản phẩm: lõi chung có nên chứa bản tin của một bo cụ thể. Điều đó không đổi ranh giới nào hôm nay, và đảo ngược rẻ (chuyển file). **Ngưỡng phải đưa Lang** (G2a): khi muốn tách thành thư mục con (B) hoặc module/thư viện riêng (C), hoặc khi thêm phần server đóng format phần cứng (thread, kênh mới). Quân nên báo Lang một dòng để biết, không chặn.

Tên: lớp bản tin trong `namespace CCMessage` hậu tố `Request`/`Reply`; command trong `CCCommand` hậu tố `Command`; `registerDeviceMessages` trong `CCMessaging`.

### 4.2 Bảng định nghĩa bản tin

Offset trong bảng tính từ **đầu VALUE** (byte 14 của gói). Mọi trường big-endian, nguyên byte. `Length` = số byte VALUE. Tổng gói = `14 + Length`.

#### Bảng tóm tắt 15 lệnh

| Tag | Lệnh | MsgID req / rep | Lớp request | Length req | Lớp reply | Length reply (OK / không OK) |
|---|---|---|---|---|---|---|
| 0x01 | SET_GPIO | 0x1101 / 0x2101 | `SetGpioRequest` | 7 | `DeviceStatusReply` | 1 / 1 |
| 0x02 | SAVE_GPIO | 0x1102 / 0x2102 | `DeviceEmptyRequest` | 0 | `DeviceStatusReply` | 1 / 1 |
| 0x03 | READ_GPIO | 0x1103 / 0x2103 | `DeviceEmptyRequest` | 0 | `ReadGpioReply` | `2 + 7×COUNT` (2..702) / 1 |
| 0x04 | CLEAR_GPIO | 0x1104 / 0x2104 | `DeviceEmptyRequest` | 0 | `DeviceStatusReply` | 1 / 1 |
| 0x05 | GPIO_RELOAD | 0x1105 / 0x2105 | `DeviceEmptyRequest` | 0 | `DeviceStatusReply` | 1 / 1 |
| 0x06 | MANUAL_TEST_GPIO | 0x1106 / 0x2106 | `ManualTestGpioRequest` | 1 | `DeviceStatusReply` | 1 / 1 |
| 0x07 | MANUAL_GPIO_MASK | 0x1107 / 0x2107 | `ManualGpioMaskRequest` | 12 | `DeviceStatusReply` | 1 / 1 |
| 0x08 | (REPORT) | dự trữ | không | — | không | — |
| 0x09 | RESET_SYSTEM | 0x1109 / 0x2109 | `DeviceEmptyRequest` | 0 | `DeviceStatusReply` | 1 / 1 |
| 0x0A | SET_GPIO_CMD | 0x110A / 0x210A | `SetGpioCmdRequest` | 5 | `DeviceStatusReply` | 1 / 1 |
| 0x0B | READ_S25FL064L_ID | 0x110B / 0x210B | `DeviceEmptyRequest` | 0 | `ReadFlashIdReply` | 7 / 1 |
| 0x0C | READ_AD5270_RDAC | 0x110C / 0x210C | `DeviceEmptyRequest` | 0 | `ReadRdacReply` | 3 / 1 |
| 0x0D | READ_MAX2871_DIE_ID | 0x110D / 0x210D | `DeviceEmptyRequest` | 0 | `ReadMax2871Reply` | 10 / 1 |
| 0x0E | DAC_SET_FREQ | 0x110E / 0x210E | `DacSetFreqRequest` | 4 | `DeviceStatusReply` | 1 / 1 |
| 0x0F | DAC61416_SET | 0x110F / 0x210F | `Dac61416SetRequest` | 5 | `DeviceStatusReply` | 1 / 1 |
| 0x10 | (xADC_READ) | dự trữ | không | — | không | — |
| 0x11 | ADL4355_SET | 0x1111 / 0x2111 | `Adl4355SetRequest` | 3 | `DeviceStatusReply` | 1 / 1 |

8 lớp request (`DeviceEmptyRequest` + 7) và 5 lớp reply (`DeviceStatusReply` + 4) cho 30 MsgID. `DeviceEmptyRequest` và `DeviceStatusReply` nhận MsgID ở hàm tạo, dùng chung cho nhóm không VALUE và nhóm reply chỉ-STATUS (§4.5).

Hằng MsgID (từ 29/12/2026 định nghĩa tập trung ở `IMessage.h`; `DeviceMsgIds.h` chỉ còn `devRequestId`, `devReplyId`): `MSG_SET_GPIO_ID = 0x1101`, `MSG_SET_GPIO_REPLY_ID = 0x2101`, … tên `MSG_<LỆNH>_ID` / `MSG_<LỆNH>_REPLY_ID` (macro `#define`, định nghĩa bằng `MSG_BASE_REQ_MSK`, `MSG_BASE_REPLY_MSK`) cho 15 lệnh, kèm `devRequestId(tag)`, `devReplyId(tag)`. `Adl4355Set` giữ chữ `4355` theo UART doc ([CẦN XÁC NHẬN] §9).

#### Request có VALUE

**SET_GPIO `0x1101`** — `SetGpioRequest`, Length 7 (QĐ-034: bốn trường rời, server tự ghép thành word 32 bit)

| Offset | Dài | Trường | Kiểu | Miền | Ghi chú |
|---|---|---|---|---|---|
| 0 | 1 | `index` | u8 | 0..99 | ≥ 100: server trả `FAIL` |
| 1 | 1 | `pOn` | u8 | 0..1 | cực tính cạnh ON (`p_on` của UART doc) |
| 2 | 2 | `tOn` | u16 BE | 0..0x7FFF | thời điểm ON (`t_on`, 15 bit) |
| 4 | 1 | `pOff` | u8 | 0..1 | cực tính cạnh OFF (`p_off`) |
| 5 | 2 | `tOff` | u16 BE | 0..0x7FFF | thời điểm OFF (`t_off`, 15 bit) |

`isValid()` ⇔ `index ≤ 99 && pOn ≤ 1 && pOff ≤ 1 && tOn ≤ 0x7FFF && tOff ≤ 0x7FFF`. **Server phải gọi `isValid()` trước khi ghép word** và trả `FAIL` khi sai: `tOn > 0x7FFF` mà ghép thẳng sẽ tràn sang bit `p_on`. Bốn trường dùng chung struct `GpioTiming` (§4.4.5) với `READ_GPIO`; mọi thay đổi bố cục GPIO chỉ nằm ở `GpioTiming`, `SetGpioRequest`, `ReadGpioReply`.

**MANUAL_TEST_GPIO `0x1106`** — `ManualTestGpioRequest`, Length 1

| Offset | Dài | Trường | Kiểu | Miền | Ghi chú |
|---|---|---|---|---|---|
| 0 | 1 | `flag` | u8 | gửi 0 hoặc 1; nhận mọi giá trị | firmware bỏ qua giá trị; `isValid()` ⇔ `flag ≤ 1` (chỉ chặn phía gửi) |

**MANUAL_GPIO_MASK `0x1107`** — `ManualGpioMaskRequest`, Length 12

| Offset | Dài | Trường | Kiểu | Ghi chú |
|---|---|---|---|---|
| 0 | 4 | `mask18` | u32 BE | thanh ghi `0x18`; mặt nạ là một giá trị logic [GIẢ ĐỊNH G10, C14] |
| 4 | 4 | `mask1C` | u32 BE | thanh ghi `0x1C` |
| 8 | 4 | `mask20` | u32 BE | thanh ghi `0x20` |

**SET_GPIO_CMD `0x110A`** — `SetGpioCmdRequest`, Length 5

| Offset | Dài | Trường | Kiểu | Miền | Ghi chú |
|---|---|---|---|---|---|
| 0 | 1 | `regIndex` | u8 | 0..255 | thanh ghi `0x2C + regIndex×4`; giới hạn thật [CẦN XÁC NHẬN] nên `isValid()` luôn `true` |
| 1 | 4 | `value` | u32 BE | mọi giá trị | giá trị thanh ghi thô [GIẢ ĐỊNH G10, C14] |

**DAC_SET_FREQ `0x110E`** — `DacSetFreqRequest`, Length 4

| Offset | Dài | Trường | Kiểu | Miền | Ghi chú |
|---|---|---|---|---|---|
| 0 | 4 | `freqMHz` | u32 BE | mọi giá trị | 434 MHz = `00 00 01 B2`; miền hợp lệ [CẦN XÁC NHẬN] nên `isValid()` luôn `true` |

**DAC61416_SET `0x110F`** — `Dac61416SetRequest`, Length 5

| Offset | Dài | Trường | Kiểu | Miền |
|---|---|---|---|---|
| 0 | 1 | `device` | u8 | 0 (DAC 1, ngưỡng), 1 (DAC 2, cổng) |
| 1 | 1 | `channel` | u8 | 0..15 |
| 2 | 1 | `range` | u8 | 0..7 (0: 0..5 V, 1: 0..10 V, 2: 0..20 V, 3: 0..40 V, 4: ±5 V, 5: ±10 V, 6: ±20 V, 7: ±2.5 V) |
| 3 | 2 | `code` | u16 BE | 0..4095 (giá trị 0..4095 trong trường 16 bit; không đóng gói 12 bit) |

`isValid()` ⇔ `device ≤ 1 && channel ≤ 15 && range ≤ 7 && code ≤ 4095`. Một `STATUS` thay cho hai dòng OK của UART (`THRESHOLDS`/`GATES`): phía gửi đã biết `device`.

**ADL4355_SET `0x1111`** — `Adl4355SetRequest`, Length 3

| Offset | Dài | Trường | Kiểu | Miền |
|---|---|---|---|---|
| 0 | 1 | `channel` | u8 | 0..1 |
| 1 | 1 | `gainDb` | **int8** (bù hai) | gửi tùy ý; **thiết bị kẹp** −9..+26 (UART: "kẹp", không phải lỗi) |
| 2 | 1 | `fastAttack` | u8 | 0..3 (0 = 2 dB, 1 = 4 dB, 2 = 8 dB, 3 = 16 dB) |

`isValid()` ⇔ `channel ≤ 1 && fastAttack ≤ 3` (không kiểm `gainDb`). Tiện ích `static int8_t clampGainDb(int8_t)` (kẹp −9..+26) cho server giả lập; client không bắt buộc dùng. Bộ đóng phần cứng (§4.8) **không** kẹp: thiết bị kẹp.

#### Request không VALUE — `DeviceEmptyRequest(msgId)`, Length 0

Tag `0x02, 0x03, 0x04, 0x05, 0x09, 0x0B, 0x0C, 0x0D`. Gói đúng 14 byte. `decode` kiểm `Length == 0` và `getMsgID()` bằng id truyền ở hàm tạo.

#### Reply — khuôn chung

```
VALUE = STATUS(1) [ dữ liệu ... ]      // dữ liệu chỉ có khi STATUS == 0 (C8)
STATUS: 0 = OK, 1 = FAIL, 2 = sai định dạng
```

| Lớp | MsgID | Dữ liệu sau STATUS (khi OK) | Length OK |
|---|---|---|---|
| `DeviceStatusReply(msgId)` | `0x2101, 02, 04, 05, 06, 07, 09, 0A, 0E, 0F, 11` | không | 1 |
| `ReadGpioReply` | `0x2103` | `COUNT`(1), `COUNT ×` [`index`(1), `pOn`(1), `tOn`(2), `pOff`(1), `tOff`(2)] | `2 + 7×COUNT` |
| `ReadFlashIdReply` | `0x210B` | `mfgId`(2), `memType`(2), `memCapacity`(2) | 7 |
| `ReadRdacReply` | `0x210C` | `rdac`(2) | 3 |
| `ReadMax2871Reply` | `0x210D` | `reg6`(4), `readStatus`(1), `die`(1), `adc`(1), `adcv`(1), `vco`(1) | 10 |

`ReadGpioReply` chi tiết (VALUE):

| Offset | Dài | Trường | Luật |
|---|---|---|---|
| 0 | 1 | `STATUS` | 0..2 |
| 1 | 1 | `COUNT` | 0..100 (chỉ khi `STATUS == 0`) |
| 2 + 7k | 1 | `index_k` | 0..99, không trùng |
| 3 + 7k | 1 | `pOn_k` | 0..1 |
| 4 + 7k | 2 | `tOn_k` | u16 BE, 0..0x7FFF |
| 6 + 7k | 1 | `pOff_k` | 0..1 |
| 7 + 7k | 2 | `tOff_k` | u16 BE, 0..0x7FFF |

Luật `decode` (C9): `Length ≥ 2`; `COUNT ≤ 100`; `Length == 2 + 7 × COUNT`; mọi `index ≤ 99`; không trùng (`std::bitset<100>`); `pOn, pOff ≤ 1`, `tOn, tOff ≤ 0x7FFF` [GIẢ ĐỊNH G11]. Vi phạm ⇒ `-1`. `COUNT = 0` hợp lệ (`Length = 2`). Thứ tự index **không ràng buộc**. Mục toàn 0 được nhận. Tối đa `Length = 702`, gói 716 byte, thấp hơn trần 2048 (`MessageRouter::kMaxMsgSize`, `MessageRouter.h:40`).

`ReadMax2871Reply`: `readStatus` là trường `status` của UART (`REG6=… status=0`), nghĩa [CẦN XÁC NHẬN]; `die`, `adc`, `adcv`, `vco` là `DIE`, `ADC`, `ADCV`, `VCO`; `reg6` thô giữ để chẩn đoán [GIẢ ĐỊNH G10, C14].

### Hình 2 — Bố cục byte

Request `SET_GPIO` (index 5, pOn 1, tOn 0x0001, pOff 0, tOff 0x0002; tương ứng word UART `0x80010002`, nhưng **server** mới ghép word), TID `0x00000001_0000ABCD`, tổng 21 byte:

```
byte      0  1 | 2  3 | 4  5  6  7 | 8  9 10 11 | 12 13 | 14    | 15  | 16 17 | 18   | 19 20
          MsgID  Length  TID seq       TID rnd      SEQ    index   pOn   tOn     pOff   tOff
hex       11 01  00 07   00 00 00 01   00 00 AB CD  00 00   05      01    00 01   00     00 02
          '--- header 14 byte; router đóng dấu Length, SEQ ---'  '------ VALUE 7 byte ------'
```

Reply `READ_GPIO` hai mục (index 5: 1, 0x0001, 0, 0x0002; index 10: 0, 0x0000, 0, 0x00FF), tổng 30 byte, `Length = 2 + 7×2 = 16`:

```
byte      0  1 | 2  3 | 4 ..... 11 (TID) | 12 13 | 14     | 15    | 16 ............... 22  | 23 ............... 29
          MsgID  Length  TID (sao chép)     SEQ     STATUS   COUNT   idx pOn tOn  pOff tOff     idx pOn tOn  pOff tOff
hex       21 03  00 10   (như request)      00 00   00       02      05  01  0001 00   0002     0A  00  0000 00   00FF
```

Reply `STATUS` thuần (OK) dài 15 byte: `21 01 00 01 <TID 8> 00 00 | 00`. Reply `FAIL` của `READ_GPIO`: `21 03 00 01 <TID 8> 00 00 | 01` (15 byte, không `COUNT`).

### 4.3 Reply khi `STATUS != 0` [GIẢ ĐỊNH]

- `STATUS ∈ {1, 2}` ⇒ **không có dữ liệu**, `Length == 1`, gói 15 byte. `STATUS == 0` ⇒ đủ dữ liệu như bảng. `decode` bác: `STATUS == 0` mà thiếu/thừa dữ liệu; `STATUS != 0` mà `Length != 1`.
- Lý do: dữ liệu của lệnh lỗi vô nghĩa; bên nhận không phải đoán.
- Lệch nhẹ với "VALUE cố định theo MsgID" (QĐ-032, 1.1 điểm 5): reply có hai độ dài hợp lệ, nhưng độ dài vẫn **xác định hoàn toàn bởi `STATUS`**.
- **Phương án khác**: reply luôn đủ độ dài, dữ liệu điền 0 khi lỗi (firmware dùng struct cố định có thể muốn vậy; `READ_S25FL064L_ID` có thể trả ID `0x00/0xFF` để chẩn đoán). Chỉ sửa `DeviceReply::decode`. **[CẦN XÁC NHẬN] FPGA (câu hỏi 14 mới)**.

### 4.4 Khai báo C++

Header guard `NAME_H_CCPLATFORM`, thụt lề tab, comment tiếng Anh, `namespace CCMessage`.

#### 4.4.1 `platform/message/DeviceMsgIds.h`

```cpp
#ifndef DEVICE_MSG_IDS_H_CCPLATFORM
#define DEVICE_MSG_IDS_H_CCPLATFORM
#include <stdint.h>

namespace CCMessage {
	// Device command messages: request = 0x1100 + UART tag, reply = 0x2100 + UART tag (QĐ-032).
	constexpr uint16_t kDevRequestBase = 0x1100;
	constexpr uint16_t kDevReplyBase   = 0x2100;
	constexpr uint16_t devRequestId(uint8_t tag) { return static_cast<uint16_t>(kDevRequestBase + tag); }
	constexpr uint16_t devReplyId  (uint8_t tag) { return static_cast<uint16_t>(kDevReplyBase + tag); }

	// Tags 0x08 (REPORT) and 0x10 (xADC_READ) are reserved: no class, no registration.
	// UART tags: SetGpio 0x01, SaveGpio 0x02, ReadGpio 0x03, ClearGpio 0x04, GpioReload 0x05,
	// ManualTestGpio 0x06, ManualGpioMask 0x07, ResetSystem 0x09, SetGpioCmd 0x0A, ReadFlashId 0x0B,
	// ReadRdac 0x0C, ReadMax2871 0x0D, DacSetFreq 0x0E, Dac61416Set 0x0F, Adl4355Set 0x11.
	// The tag is the low byte of the MSG_<NAME>_ID macro (29/12/2026: kDevTag* constants removed).

	// in IMessage.h, one pair of macros per tag above: MSG_<NAME>_ID / MSG_<NAME>_REPLY_ID
	// #define MSG_SET_GPIO_ID        (MSG_BASE_REQ_MSK   | MSG_DEV_GROUP | 0x01)   // 0x1101
	// #define MSG_SET_GPIO_REPLY_ID  (MSG_BASE_REPLY_MSK | MSG_DEV_GROUP | 0x01)   // 0x2101
	// (SaveGpio, ReadGpio, ClearGpio, GpioReload, ManualTestGpio, ManualGpioMask, ResetSystem,
	//  SetGpioCmd, ReadFlashId, ReadRdac, ReadMax2871, DacSetFreq, Dac61416Set, Adl4355Set).
}
#endif
```

#### 4.4.2 `platform/message/DeviceMsgCodec.h`

```cpp
namespace CCMessage {
	// Big-endian read/write of whole fields at any alignment. Caller has checked the bounds.
	// Byte order only: no bit packing anywhere in the message classes (C13).
	inline uint16_t getU16(const uint8_t* p) { uint16_t v; memcpy(&v, p, 2); return ntohs(v); }
	inline uint32_t getU32(const uint8_t* p) { uint32_t v; memcpy(&v, p, 4); return ntohl(v); }
	inline void putU16(uint8_t* p, uint16_t x) { uint16_t v = htons(x); memcpy(p, &v, 2); }
	inline void putU32(uint8_t* p, uint32_t x) { uint32_t v = htonl(x); memcpy(p, &v, 4); }
}
```

#### 4.4.3 `platform/message/DeviceRequest.h`, `.cpp` — lớp cơ sở

```cpp
namespace CCMessage {
	// Base of every device request with a fixed VALUE size (0 allowed).
	// decode/encode are final; subclasses implement readValue/writeValue.
	class DeviceRequest : public IIPBaseMessage {
		public:
			uint16_t valueLength() const { return mValueLen; }
			// Domain check of the fields (e.g. index < 100). NOT called by decode (C10).
			virtual bool isValid() const { return true; }

			// Returns 14 + valueLength on success; -1 if len < 14, MsgID != expected,
			// Length != valueLength or len != 14 + Length. Does not log.
			int decode(uint8_t buf[], uint16_t len) final;
			// Writes header then VALUE; returns 14 + valueLength, or -1 if len is too small.
			// Does not set Length or SEQ (the router does).
			int encode(uint8_t buf[], uint16_t len) const final;
		protected:
			DeviceRequest(uint16_t msgId, uint16_t valueLen);
			virtual void readValue(const uint8_t* v) = 0;          // v points at exactly valueLen bytes
			virtual void writeValue(uint8_t* v) const = 0;         // v has room for valueLen bytes
		private:
			const uint16_t mExpectedId;
			const uint16_t mValueLen;
	};
}
```

Giả mã `decode`:

```
if len < 14: return -1
if IIPBaseMessage::decode(buf, len) < 0: return -1
if getMsgID() != mExpectedId: return -1
if getMsgLen() != mValueLen or len != 14 + mValueLen: return -1
readValue(buf + 14)
return 14 + mValueLen
```

`encode`: `total = 14 + mValueLen; if len < total return -1; IIPBaseMessage::encode(buf, len); writeValue(buf + 14); return total`.

#### 4.4.4 `platform/message/DeviceReply.h`, `.cpp` — lớp cơ sở

```cpp
namespace CCMessage {
	class DeviceReply : public IIPBaseMessage {
		public:
			enum Status : uint8_t { kOk = 0, kFail = 1, kBadFormat = 2 };
			static constexpr uint16_t kVariableData = 0xFFFF;

			uint8_t status() const { return mStatus; }
			void    setStatus(uint8_t s) { mStatus = s; }
			bool    ok() const { return mStatus == kOk; }
			static bool isKnownStatus(uint8_t s) { return s <= kBadFormat; }

			// Returns 14 + Length on success; -1 on: len < 15, MsgID mismatch, len != 14 + Length,
			// STATUS > 2, STATUS == 0 with a data size different from the class,
			// STATUS != 0 with Length != 1. Calls clearData() before reading, so a reused
			// object never keeps entries of an earlier decode (and STATUS != 0 leaves data empty).
			int decode(uint8_t buf[], uint16_t len) final;
			// STATUS only if status() != kOk; else STATUS + data. Returns total bytes, or -1 if len too small.
			int encode(uint8_t buf[], uint16_t len) const final;
		protected:
			// dataLen: bytes after STATUS when OK, or kVariableData (class checks in readData/dataSize).
			DeviceReply(uint16_t msgId, uint16_t dataLen);
			// avail == dataLen for fixed classes; for variable ones, the bytes available.
			// Return false if the data are invalid; the class consumes exactly avail bytes.
			virtual bool     readData(const uint8_t* d, uint16_t avail) = 0;
			virtual uint16_t dataSize() const { return mDataLen; }   // variable classes override
			virtual void     writeData(uint8_t* d) const = 0;
			virtual void     clearData() = 0;
		private:
			const uint16_t mExpectedId;
			const uint16_t mDataLen;
			uint8_t mStatus = kOk;
	};
}
```

#### 4.4.5 Lớp request: mỗi lớp một cặp file (1.4)

**Quy tắc file (Lang 19/12/2026, "tách luôn các lớp bản tin"; §4.4.9)**: khối dưới là **khai báo gộp để đọc**, không phải một file. Trên đĩa:

| Khai báo | File |
|---|---|
| `DeviceEmptyRequest` | `platform/message/DeviceEmptyRequest.h` (inline, không `.cpp`) |
| `GpioTiming`, `kGpioTimingWireSize`, `readGpioTiming`, `writeGpioTiming` | `platform/message/GpioTiming.h` + `GpioTiming.cpp` (hai hàm đọc/ghi không inline; xem §4.4.9 ghi chú 1) |
| `SetGpioRequest`, `ManualTestGpioRequest`, `ManualGpioMaskRequest`, `SetGpioCmdRequest`, `DacSetFreqRequest`, `Dac61416SetRequest`, `Adl4355SetRequest` | `platform/message/<TênLớp>.{h,cpp}` (7 cặp) |
| (gom) | `platform/message/DeviceRequests.h`: **chỉ `#include`** 9 header trên; không có `DeviceRequests.cpp` |

```cpp
namespace CCMessage {
	class DeviceEmptyRequest : public DeviceRequest {            // Length 0
		public:
			explicit DeviceEmptyRequest(uint16_t msgId) : DeviceRequest(msgId, 0) {}
		protected:
			void readValue(const uint8_t*) override {}
			void writeValue(uint8_t*) const override {}
	};

	// One GPIO timing as four separate whole-byte fields (QĐ-034). The server packs them into
	// the 32-bit hardware word; message classes never do (C13, C14).
	struct GpioTiming {
		static constexpr uint8_t  kMaxPolarity = 1;
		static constexpr uint16_t kMaxTime     = 0x7FFF;
		uint8_t  pOn  = 0;  uint16_t tOn  = 0;
		uint8_t  pOff = 0;  uint16_t tOff = 0;
		bool isValid() const { return pOn <= kMaxPolarity && pOff <= kMaxPolarity && tOn <= kMaxTime && tOff <= kMaxTime; }
		bool operator==(const GpioTiming& o) const { return pOn == o.pOn && tOn == o.tOn && pOff == o.pOff && tOff == o.tOff; }
	};
	constexpr uint16_t kGpioTimingWireSize = 6;   // pOn(1) tOn(2) pOff(1) tOff(2)
	// Whole-field read/write of the 6 timing bytes at p (getU16/putU16, no shifts). Shared by
	// SetGpioRequest and ReadGpioReply so the GPIO layout lives in one place.
	GpioTiming readGpioTiming(const uint8_t* p);
	void       writeGpioTiming(uint8_t* p, const GpioTiming& t);

	class SetGpioRequest : public DeviceRequest {                // 0x1101, Length 7
		public:
			static constexpr uint8_t kMaxIndex = 99;
			SetGpioRequest() : DeviceRequest(MSG_SET_GPIO_ID, 1 + kGpioTimingWireSize) {}
			uint8_t           index()  const { return mIndex; }
			const GpioTiming& timing() const { return mTiming; }
			void set(uint8_t index, const GpioTiming& t) { mIndex = index; mTiming = t; }
			bool isValid() const override { return mIndex <= kMaxIndex && mTiming.isValid(); }
		protected:
			void readValue(const uint8_t* v) override;      // index = v[0]; timing = readGpioTiming(v + 1)
			void writeValue(uint8_t* v) const override;
		private:
			uint8_t mIndex = 0; GpioTiming mTiming;
	};

	class ManualTestGpioRequest : public DeviceRequest {         // 0x1106, Length 1: flag()/setFlag(); isValid: flag <= 1
	class ManualGpioMaskRequest : public DeviceRequest {         // 0x1107, Length 12: mask18/mask1C/mask20, set(a, b, c)
	class SetGpioCmdRequest     : public DeviceRequest {         // 0x110A, Length 5: regIndex(), value(), set(); isValid always true
	class DacSetFreqRequest     : public DeviceRequest {         // 0x110E, Length 4: freqMHz(), setFreqMHz(); isValid always true
	class Dac61416SetRequest    : public DeviceRequest {         // 0x110F, Length 5: device/channel/range (u8), code (u16), set(d, ch, r, code)
	class Adl4355SetRequest     : public DeviceRequest {         // 0x1111, Length 3: channel/gainDb(int8)/fastAttack, set(); clampGainDb()
}
```

Sáu lớp cuối khuôn như `SetGpioRequest`: trường private nguyên byte, getter, `set(...)`, `readValue/writeValue` theo bảng §4.2, `isValid()` theo bảng. Constructor gọi `DeviceRequest(<hằng MsgID>, <Length>)`. Không có hàm tách/ghép bit (C13). `gainDb` đọc/ghi bằng `memcpy` 1 byte vào `int8_t` (hoặc `static_cast<int8_t>`/`static_cast<uint8_t>`, gcc định nghĩa bù hai), không dùng dịch bit.

#### 4.4.6 Lớp reply: mỗi lớp một cặp file (1.4)

Khối dưới cũng là khai báo gộp để đọc. Trên đĩa:

| Khai báo | File |
|---|---|
| `DeviceStatusReply` | `platform/message/DeviceStatusReply.h` (inline, không `.cpp`) |
| `GpioEntry`, `ReadGpioReply` | `platform/message/ReadGpioReply.{h,cpp}` (`GpioEntry` chỉ `ReadGpioReply` dùng nên ở đây; include `GpioTiming.h`) |
| `ReadFlashIdReply`, `ReadRdacReply`, `ReadMax2871Reply` | `platform/message/<TênLớp>.{h,cpp}` (3 cặp) |
| (gom) | `platform/message/DeviceReplies.h`: **chỉ `#include`** 5 header trên; không có `DeviceReplies.cpp` |

```cpp
namespace CCMessage {
	class DeviceStatusReply : public DeviceReply {               // Length 1
		public:
			explicit DeviceStatusReply(uint16_t msgId) : DeviceReply(msgId, 0) {}
		protected:
			bool readData(const uint8_t*, uint16_t) override { return true; }
			void writeData(uint8_t*) const override {}
			void clearData() override {}
	};

	struct GpioEntry { uint8_t index = 0; GpioTiming timing; };   // 7 bytes on the wire

	class ReadGpioReply : public DeviceReply {                   // 0x2103
		public:
			static constexpr size_t kMaxEntries = 100;
			ReadGpioReply() : DeviceReply(MSG_READ_GPIO_REPLY_ID, kVariableData) {}
			const std::vector<GpioEntry>& entries() const { return mEntries; }
			// false (nothing added) if full (100), index > 99, index already present
			// or !timing.isValid().
			bool addEntry(uint8_t index, const GpioTiming& timing);
		protected:
			bool     readData(const uint8_t* d, uint16_t avail) override;   // C9 rules
			uint16_t dataSize() const override { return static_cast<uint16_t>(1 + 7 * mEntries.size()); }
			void     writeData(uint8_t* d) const override;                   // COUNT then entries in insertion order
			void     clearData() override { mEntries.clear(); }
		private:
			std::vector<GpioEntry> mEntries;
	};

	class ReadFlashIdReply : public DeviceReply {                // 0x210B, data 6: mfgId(), memType(), memCapacity()
	class ReadRdacReply    : public DeviceReply {                // 0x210C, data 2: rdac()
	class ReadMax2871Reply : public DeviceReply {                // 0x210D, data 9: reg6(), readStatus(), die(), adc(), adcv(), vco()
}
```

Ba lớp cuối: trường private, getter, `set(...)`, `readData` đọc theo offset §4.2 (lớp cơ sở đã bảo đảm `avail == dataLen`), `writeData` ghi ngược, `clearData` đặt 0.

`ReadGpioReply::readData(d, avail)`:

```
if avail < 1: return false
count = d[0]
if count > 100 or avail != 1 + 7*count: return false
bitset<100> seen
for k in 0..count-1:
    idx = d[1 + 7k]
    t   = readGpioTiming(d + 2 + 7k)
    if idx > 99 or seen[idx] or !t.isValid(): return false     // timing check: G11
    seen[idx] = 1
    mEntries.push_back({idx, t})
return true
```

(`avail = Length − 1`; `count ≤ 100` được kiểm **trước** phép nhân nên `1 + 7*count ≤ 701`, không tràn u16.) Lỗi giữa chừng: `decode` trả `-1`, router bỏ object; lần `decode` sau trên cùng object bắt đầu bằng `clearData()` (§4.4.4).

#### 4.4.7 `platform/message/DeviceMsgFactory.h`, `.cpp`

```cpp
namespace CCMessage {
	// All 30 registered device MsgIDs (15 requests, 15 replies). Reserved tags are absent.
	extern const uint16_t kDeviceMsgIds[30];
	// New message object for id, or nullptr if id is reserved/unknown. Pure, thread-safe.
	std::unique_ptr<IMessage> makeDeviceMessage(uint16_t id);
}
```

`makeDeviceMessage` là một `switch (id)`: 8 id request không VALUE ⇒ `DeviceEmptyRequest(id)`; 11 id reply chỉ-STATUS ⇒ `DeviceStatusReply(id)`; còn lại lớp riêng; mặc định `nullptr`. Một nơi duy nhất ánh xạ MsgID → lớp.

#### 4.4.8 `platform/messaging/DeviceMessages.h`, `.cpp`

```cpp
namespace CCMessaging {
	// Registers a factory for each of the 30 device MsgIDs (MessageRouter::registerMessage).
	// Both requests and replies, so one process can play either side (host or simulator).
	// Call after MessageRouter::Init() (Reset() drops registrations), before openUdp/openFifo.
	// Idempotent.
	void registerDeviceMessages();
	// Server side only (§4.9, §4.10): registerCommand<T>(T::kRequestId) for each of the 15 per-command
	// server responders (SetGpioResponderCommand, ...). One line per command.
	// Call after registerDeviceMessages(). Never call it in a client process.
	void registerDeviceResponders();
}
```

Thân: `for (id : kDeviceMsgIds) MessageRouter::registerMessage(id, [id]{ return makeDeviceMessage(id); });`. Đặt ở `messaging` vì `messaging` được include `message`, ngược lại thì không (C7). Handler/command cho request do app tự đăng ký; bước này không đăng ký handler nào.

#### 4.4.9 Quy tắc file của lớp bản tin (1.4, Lang 19/12/2026: "tách luôn các lớp bản tin nhé")

1. **Mỗi lớp bản tin riêng của một lệnh một cặp file, tên file = tên lớp**: `SetGpioRequest`, `ManualTestGpioRequest`, `ManualGpioMaskRequest`, `SetGpioCmdRequest`, `DacSetFreqRequest`, `Dac61416SetRequest`, `Adl4355SetRequest`, `ReadGpioReply`, `ReadFlashIdReply`, `ReadRdacReply`, `ReadMax2871Reply` → `platform/message/<TênLớp>.{h,cpp}` (11 cặp).
2. **Phần dùng chung mỗi thứ một file**: `DeviceEmptyRequest.h`, `DeviceStatusReply.h` (cả hai inline, không cần `.cpp`); `GpioTiming.h` + `GpioTiming.cpp` (struct `GpioTiming`, `kGpioTimingWireSize`, `readGpioTiming`/`writeGpioTiming`). `GpioEntry` chỉ `ReadGpioReply` dùng nên nằm trong `ReadGpioReply.h`.
3. **Giữ nguyên**: `DeviceRequest.{h,cpp}`, `DeviceReply.{h,cpp}` (lớp cơ sở), `DeviceMsgIds.h`, `DeviceMsgCodec.h`, `DeviceMsgFactory.{h,cpp}`. Factory `makeDeviceMessage` và `kDeviceMsgIds` **vẫn một bảng duy nhất, có chủ đích**: một chỗ ánh xạ MsgID → lớp, D8 kiểm cả bảng; thêm lệnh là thêm một dòng.
4. **Header gom**: `DeviceRequests.h`, `DeviceReplies.h` còn lại chỉ `#include` các header ở mục 1–2 (cho code/test đang include chúng); **bỏ** `DeviceRequests.cpp`, `DeviceReplies.cpp` (chưa commit, không chạm G4). Code mới nên include **đúng header của lớp mình dùng** (vd `SetGpioResponderCommand.h` include `../message/SetGpioRequest.h`), không bắt buộc sửa chỗ đang include header gom.
5. **Không đổi** tên lớp, chữ ký, hành vi, byte; namespace `CCMessage`; header guard theo tên file (`SET_GPIO_REQUEST_H_CCPLATFORM`, `GPIO_TIMING_H_CCPLATFORM`, …); file mới LF.
6. Mỗi header tự đủ (include `DeviceRequest.h`/`DeviceReply.h`, `DeviceMsgIds.h`, `<stdint.h>`, `<vector>` khi cần); `.cpp` include `DeviceMsgCodec.h` khi đọc/ghi số nhiều byte.

Ghi chú 1: `readGpioTiming`/`writeGpioTiming` hiện là hàm không inline (định nghĩa trong `DeviceRequests.cpp`), nên `GpioTiming` cần `.cpp` (hoặc đánh `inline` trong header); LLD chọn `GpioTiming.cpp` để giữ nguyên chữ ký.

**Kiểm §3.4 (Dũng, 1.4)**: chỉ chia lại file **bên trong `platform/message`**: không thêm/tách module hay thư viện, không thư mục con, không đổi `Makefile`/`SUBDIRS` (wildcard `*.cpp`, B9; `tests/Makefile` gom `platform/message/*.cpp`), không đổi layering (file mới chỉ include trong `message`), không đổi mô hình luồng, byte trên dây hay API. Refactor trong một module: **không phải** thay đổi kiến trúc mức hệ thống.

### 4.5 Giảm lặp

- Nhóm không VALUE: 1 lớp `DeviceEmptyRequest(msgId)` cho 8 lệnh.
- Reply chỉ-STATUS: 1 lớp `DeviceStatusReply(msgId)` cho 11 lệnh.
- `decode`/`encode` viết **một lần** ở `DeviceRequest`/`DeviceReply` (final); lớp con chỉ viết `readValue/writeValue` (vài dòng `getU32`/`putU32`).
- Một bảng ánh xạ MsgID → lớp (`makeDeviceMessage`), một danh sách id (`kDeviceMsgIds`).

### Hình 3 — Luồng một lệnh (SET_GPIO) và nhánh lỗi

```mermaid
sequenceDiagram
  participant App as "App/Test"
  participant Cmd as "SetGpioCommand (worker)"
  participant Rt as "MessageRouter"
  participant Dev as "Server giả lập (UDP, vai server)"
  App->>Cmd: "create(Peer, index, GpioTiming, ResultCallback)"
  Cmd->>Cmd: "onStart: SetGpioRequest.isValid()?"
  alt "ngoài miền (index >= 100, pOn > 1, tOn > 0x7FFF ...)"
    Cmd-->>App: "ResultCallback(InvalidArgument), không gửi"
  else "hợp lệ"
    Cmd->>Rt: "ctx.sendRequest(req, to, timeout)"
    Rt->>Rt: "encode, đóng dấu Length = 7, SEQ = 0"
    Rt->>Dev: "UDP: 0x1101, 21 byte, trường rời"
    Dev->>Dev: "decode (kiểm Length = 7), isValid(); server thật: ghép word, gửi xuống FPGA (ngoài bước 2)"
    Dev->>Rt: "UDP: 0x2101 + STATUS, cùng TID, 15 byte"
    Rt->>Rt: "kiểm len = 14 + Length; factory; decode"
    Rt->>Cmd: "deliverReply (TidTable)"
    Cmd-->>App: "ResultCallback(Ok / DeviceFail / DeviceBadFormat)"
  end
  Note over Cmd,Rt: "Không có reply: onReplyTimeout, ResultCallback(Timeout)"
  Note over Rt: "VALUE sai độ dài: decode = -1, droppedBadMessage, không tới command"
```

### 4.6 Command mẫu và timeout

`platform/command/DeviceCommandTypes.h`:

```cpp
namespace CCCommand {
	enum class DeviceResult {
		Ok, DeviceFail, DeviceBadFormat,   // STATUS 0, 1, 2
		Timeout,                           // no reply within the timeout
		SendFailed,                        // ctx.sendRequest returned 0
		InvalidArgument,                   // request.isValid() was false: nothing was sent
		BadReply                           // reply of an unexpected type or MsgID
	};

	// Per-command reply timeouts in ms [GIẢ ĐỊNH, to be confirmed by FPGA: question 7 of the proposal].
	constexpr uint64_t kDevTimeoutDefaultMs  = 1000;   // fast register writes and reads
	constexpr uint64_t kDevTimeoutFlashMs    = 5000;   // SAVE_GPIO, CLEAR_GPIO (flash erase/write)
	constexpr uint64_t kDevTimeoutReadGpioMs = 5000;   // READ_GPIO (up to 100 entries)
	constexpr uint64_t kDevTimeoutResetMs    = 15000;  // RESET_SYSTEM (link drops, design reloads)
}
```

Bước này chỉ hai lệnh mẫu, dùng `kDevTimeoutDefaultMs`; ba hằng còn lại để sẵn cho command sau, đánh dấu [GIẢ ĐỊNH].

`SetGpioCommand` (`platform/command/SetGpioCommand.h/.cpp`):

```cpp
namespace CCCommand {
	// Sends SET_GPIO and reports the outcome once through done, on the worker thread.
	// done must be short and must not block (DESIGN §6-§7).
	// If the system shuts down before the reply, done is not called.
	class SetGpioCommand : public ICommand {
		public:
			using ResultCallback = std::function<void(DeviceResult)>;
			SetGpioCommand(Peer to, uint8_t index, CCMessage::GpioTiming timing, ResultCallback onResult,
			               uint64_t timeoutMs = kDevTimeoutDefaultMs);
			int onStart        (CCWorker::Context& ctx, const CCMessage::IMessage* initial) override;
			int onMessage      (CCWorker::Context& ctx, const CCMessage::IMessage& msg, const Peer& from) override;
			int onTimeout      (CCWorker::Context& ctx, uint64_t timerId) override;       // CMD_STOP
			int onReplyTimeout (CCWorker::Context& ctx, uint64_t tid) override;
		private:
			int finish(DeviceResult r);   // calls the callback once (then mOnResult = nullptr), returns CMD_STOP
			Peer mTo; uint8_t mIndex; CCMessage::GpioTiming mTiming; ResultCallback mOnResult; uint64_t mTimeoutMs;
	};
}
```

Luồng: `onStart` dựng `SetGpioRequest`, `set(index, timing)`; `!isValid()` ⇒ `finish(InvalidArgument)`; `ctx.sendRequest(...) == 0` ⇒ `finish(SendFailed)`; ngược lại `CMD_CONTINUE`. `onMessage`: `dynamic_cast<const DeviceStatusReply*>`; `nullptr` hoặc `getMsgID() != MSG_SET_GPIO_REPLY_ID` ⇒ `finish(BadReply)`; ngược lại ánh xạ `status()` → `Ok/DeviceFail/DeviceBadFormat`. `onReplyTimeout` ⇒ `finish(Timeout)`. Luôn `CMD_STOP` sau `finish`. Command không lưu con trỏ vào bản tin.

`timing` (bốn trường rời) được command chép **nguyên** vào request; command **không** dựng word 32 bit (C13, C14). Ghép word là việc của server, ngoài bước này. Cả `create` lẫn command chỉ giữ bản sao `GpioTiming` (struct giá trị, copy được: hợp với `create<T>` copy args, B7).

`ReadFlashIdCommand`: tương tự, với `struct FlashId { uint16_t mfgId = 0, memType = 0, memCapacity = 0; }`, `ResultCallback = std::function<void(DeviceResult, const FlashId&)>`, request `DeviceEmptyRequest(MSG_READ_FLASH_ID)`, reply `dynamic_cast<const ReadFlashIdReply*>`; `FlashId` chỉ điền khi `Ok`.

Tạo (client): `SetGpioCommand::create(to, index, timing, onResult)` (trả `bool`; bên trong là `WorkerManagement::create<SetGpioCommand>(nullptr, to, index, timing, onResult)`); `ReadFlashIdCommand::create(to, onResult)` tương tự. Không dùng `registerCommand<T>` vì command này khởi tạo phía host.

### 4.7 Server giả lập trong test (`tests/device_sim.h`)

Đóng vai **server** của QĐ-034 (nhận bản tin trường rời từ client), **không** giả lập FPGA và không ghép word phần cứng. Tên file/struct `device_sim.h`/`DeviceSim` giữ cho ngắn; comment đầu file ghi rõ "server-side simulator for client ↔ server device messages; no hardware format".

Struct `DeviceSim`: mở `openUdp("127.0.0.1", port)`, `registerDeviceMessages()`, `registerHandler(id, …)` cho request cần. Handler (thread nhận endpoint, ngắn): ép kiểu request, nếu `!isValid()` trả `STATUS = 1` (như server thật phải làm), tạo reply đúng lớp, `setTID(req.getTID())`, `MessageRouter::send(from, reply)`. Ghi lại trường đã nhận (`index`, `GpioTiming`) để test so. Cấu hình: `replyStatus` (0/1/2), `silent` (không trả lời, thử timeout), `flashId`, đếm request nhận (`std::atomic<int>`). Trạng thái chia sẻ giữa thread nhận và thread test: `std::atomic` hoặc ghi trước một `atomic` "đã nhận" mà test chờ (như `router_test.cpp` ghi `fromAddr` trước `fromCh`). Cổng test: **39081–39084** (Dũng đã grep: `tests/` hiện dùng tới 39070, chưa dùng 39081–39084).

### 4.8 Đóng format phần cứng: mỗi lệnh tự đóng thân của mình (phía server, chỉ in)

**Format phần cứng [ĐÃ CHỐT G12, Lang 19/12/2026: "có cần 0D0A nhé"]**: theo `UART_COMMANDS.doc`, một request = **một message UART** = `TAG(1)` + các byte VALUE cố định theo tag (số nhiều byte big-endian) + **`0D 0A`**. Vd `SET_GPIO` → `01 05 80 01 00 02 0D 0A`; `GPIO_RELOAD` → `05 0D 0A`. Không nối nhiều lệnh vào một message. Việc chọn format này làm định dạng **thật** gửi xuống FPGA là câu hỏi D10 cho Lang (đề xuất mục 1.1 nói FPGA dùng cùng khuôn bản tin 14 byte), không chốt ở bước 2.

**Thiết kế 1.3 (Lang, review code 19/12/2026: "việc encodeBody của từng message nên đẩy vào từng command, để sau này dễ maintain và chia việc, không nên gộp")**:
- **Mỗi lệnh một command phía server, một cặp file riêng** `platform/command/<Lệnh>ResponderCommand.{h,cpp}` (15 lệnh, 15 cặp). Tên `<Lệnh>` trùng tiền tố lớp request của lệnh đó (`SetGpioRequest` → `SetGpioResponderCommand`; lệnh không VALUE theo tên ở bảng dưới).
- Lệnh có VALUE (7 lệnh) tự chứa **hàm đóng thân** của mình: `static size_t encodeBody(const <Lệnh>Request& req, uint8_t* out, size_t cap)`, hàm thuần, test được từng byte mà không cần worker/mạng. "Thân" = các byte VALUE phần cứng, **không** gồm `TAG` và `0D 0A`.
- Phần chung (§4.9) chỉ **đóng khung** `TAG + thân + 0D 0A`, in hex, dựng và gửi reply STATUS; không biết gì về trường của lệnh nào, không có chuỗi `dynamic_cast` theo lớp request.
- **Bỏ** `DeviceHwEncoder.{h,cpp}` (`encodeDeviceHw`, `encodeBody` gộp, `isDeviceReadTag`) và `DeviceResponderCommand.{h,cpp}` (command chung). Hai cặp file này **chưa commit** (chỉ ở cây làm việc), xóa không chạm G4.

Bảng 15 command phía server:

| Tag | Lệnh | Command server (cặp file `platform/command/…{h,cpp}`) | Thân (VALUE phần cứng) | `kValueLen` | Message đầy đủ | `kReadCommand` |
|---|---|---|---|---|---|---|
| 0x01 | SET_GPIO | `SetGpioResponderCommand` | `II W3 W2 W1 W0`: **ghép bit thật duy nhất** `word = (pOn << 31) \| (tOn << 16) \| (pOff << 15) \| tOff`, ghi BE; chỉ khi `isValid()` (nếu không, `tOn > 0x7FFF` tràn sang bit 31) | 5 | `01 II W3 W2 W1 W0 0D 0A` (8) | false |
| 0x02 | SAVE_GPIO | `SaveGpioResponderCommand` | rỗng | 0 | `02 0D 0A` (3) | false |
| 0x03 | READ_GPIO | `ReadGpioResponderCommand` | rỗng | 0 | `03 0D 0A` (3) | **true** |
| 0x04 | CLEAR_GPIO | `ClearGpioResponderCommand` | rỗng | 0 | `04 0D 0A` (3) | false |
| 0x05 | GPIO_RELOAD | `GpioReloadResponderCommand` | rỗng | 0 | `05 0D 0A` (3) | false |
| 0x06 | MANUAL_TEST_GPIO | `ManualTestGpioResponderCommand` | `FL`: chép byte | 1 | `06 FL 0D 0A` (4) | false |
| 0x07 | MANUAL_GPIO_MASK | `ManualGpioMaskResponderCommand` | `mask18, mask1C, mask20`: 3 × 4 byte BE | 12 | `07` + 12 byte + `0D 0A` (15) | false |
| 0x09 | RESET_SYSTEM | `ResetSystemResponderCommand` | rỗng | 0 | `09 0D 0A` (3) | false |
| 0x0A | SET_GPIO_CMD | `SetGpioCmdResponderCommand` | `II` + `value` 4 byte BE | 5 | `0A II` + 4 byte + `0D 0A` (8) | false |
| 0x0B | READ_S25FL064L_ID | `ReadFlashIdResponderCommand` | rỗng | 0 | `0B 0D 0A` (3) | **true** |
| 0x0C | READ_AD5270_RDAC | `ReadRdacResponderCommand` | rỗng | 0 | `0C 0D 0A` (3) | **true** |
| 0x0D | READ_MAX2871_DIE_ID | `ReadMax2871ResponderCommand` | rỗng | 0 | `0D 0D 0A` (3) | **true** |
| 0x0E | DAC_SET_FREQ | `DacSetFreqResponderCommand` | `freqMHz` 4 byte BE | 4 | `0E` + 4 byte + `0D 0A` (7) | false |
| 0x0F | DAC61416_SET | `Dac61416SetResponderCommand` | `DD CC RR VH VL` (`code` u16 BE, đã ≤ 4095) | 5 | `0F DD CC RR VH VL 0D 0A` (8) | false |
| 0x11 | ADL4355_SET | `Adl4355SetResponderCommand` | `KK GG FF` (`gainDb` bù hai); **không** kẹp gain (thiết bị kẹp) | 3 | `11 KK GG FF 0D 0A` (6) | false |

Chỉ `SetGpioResponderCommand.cpp` có dịch bit; các lệnh khác chỉ chép trường (bản tin đã nguyên byte theo đúng thứ tự UART doc, C14). Byte phần cứng **y nguyên** bản 1.2 (D13, D14 giữ mọi chuỗi mong đợi). Tên `ReadFlashIdResponderCommand` (server) khác `ReadFlashIdCommand` (client, §4.6): một bên gửi, một bên trả lời; hậu tố `Responder` theo tiền lệ `SampleResponderCommand`.

**Hàm đóng thân của 7 lệnh có VALUE** (mỗi hàm nằm trong file của lệnh đó):

```cpp
// Common contract of every encodeBody (written in each header):
// Writes this command's hardware VALUE (no TAG, no CR LF) for req into out, big-endian through
// putU16/putU32 (DeviceMsgCodec.h). Pure, thread-safe, no logging.
// Returns kValueLen, or 0 if !req.isValid() or out == nullptr or cap < kValueLen (nothing written then).
static size_t SetGpioResponderCommand::encodeBody       (const CCMessage::SetGpioRequest& req,        uint8_t* out, size_t cap); // 5
static size_t ManualTestGpioResponderCommand::encodeBody(const CCMessage::ManualTestGpioRequest& req, uint8_t* out, size_t cap); // 1
static size_t ManualGpioMaskResponderCommand::encodeBody(const CCMessage::ManualGpioMaskRequest& req, uint8_t* out, size_t cap); // 12
static size_t SetGpioCmdResponderCommand::encodeBody    (const CCMessage::SetGpioCmdRequest& req,     uint8_t* out, size_t cap); // 5
static size_t DacSetFreqResponderCommand::encodeBody    (const CCMessage::DacSetFreqRequest& req,     uint8_t* out, size_t cap); // 4
static size_t Dac61416SetResponderCommand::encodeBody   (const CCMessage::Dac61416SetRequest& req,    uint8_t* out, size_t cap); // 5
static size_t Adl4355SetResponderCommand::encodeBody    (const CCMessage::Adl4355SetRequest& req,     uint8_t* out, size_t cap); // 3
```

Mọi `encodeBody` **tự gọi `req.isValid()`** trước khi ghi (kể cả lệnh có `isValid()` luôn `true`: `SetGpioCmd`, `DacSetFreq`, `ManualGpioMask`, để đồng nhất và để khi FPGA chốt miền chỉ sửa lớp request). Phần chung (§4.9) cũng kiểm `isValid()` trước khi gọi: hai lớp kiểm là cố ý (hàm thuần tự an toàn khi test gọi trực tiếp; luồng server in "INVALID" và trả `FAIL` mà không cần phân biệt lý do).

Mẫu một lệnh có VALUE (Long viết 7 file theo khuôn này):

```cpp
// platform/command/SetGpioResponderCommand.h
#ifndef SET_GPIO_RESPONDER_COMMAND_H_CCPLATFORM
#define SET_GPIO_RESPONDER_COMMAND_H_CCPLATFORM
#include "DeviceResponderBase.h"
#include "../message/DeviceMsgIds.h"
#include "../message/SetGpioRequest.h"   // 1.4: this command's own message class only

namespace CCCommand {
	// Server side of SET_GPIO (0x1101), step 2: packs index and the four loose timing fields into the
	// hardware VALUE, prints the hardware message and replies STATUS (DeviceResponderBase).
	// Nothing is sent to the hardware yet (step 3a).
	class SetGpioResponderCommand final : public DeviceResponderBase {
		public:
			static constexpr uint16_t kRequestId   = MSG_SET_GPIO_ID;
			static constexpr bool     kReadCommand = false;
			static constexpr size_t   kValueLen    = 5;   // index(1) + timing word(4)
			explicit SetGpioResponderCommand(Peer from);  // DeviceResponderBase(from, kRequestId, kReadCommand)
			// Hardware VALUE: index, then word = pOn << 31 | tOn << 16 | pOff << 15 | tOff, big-endian.
			// Pure. Returns kValueLen, or 0 if !req.isValid(), out == nullptr or cap < kValueLen (nothing written).
			static size_t encodeBody(const CCMessage::SetGpioRequest& req, uint8_t* out, size_t cap);
		protected:
			int encodeValue(const CCMessage::DeviceRequest& req, uint8_t* out, size_t cap) const override;
	};
}
#endif
```

```cpp
// platform/command/SetGpioResponderCommand.cpp (body sketch)
size_t SetGpioResponderCommand::encodeBody(const SetGpioRequest& req, uint8_t* out, size_t cap) {
	if (!req.isValid() || out == nullptr || cap < kValueLen) return 0;
	const GpioTiming& t = req.timing();
	uint32_t word = (uint32_t(t.pOn) << 31) | (uint32_t(t.tOn) << 16) | (uint32_t(t.pOff) << 15) | t.tOff;
	out[0] = req.index();
	putU32(out + 1, word);
	return kValueLen;
}
// Adapter for DeviceResponderBase: one cast, to this command's own request class only.
int SetGpioResponderCommand::encodeValue(const DeviceRequest& req, uint8_t* out, size_t cap) const {
	const auto* r = dynamic_cast<const SetGpioRequest*>(&req);
	if (r == nullptr) return -1;
	size_t n = encodeBody(*r, out, cap);
	return n == 0 ? -1 : static_cast<int>(n);
}
```

Mẫu một lệnh không VALUE (8 file theo khuôn này, chỉ khác tên, `kRequestId`, `kReadCommand`):

```cpp
// platform/command/SaveGpioResponderCommand.h
namespace CCCommand {
	// Server side of SAVE_GPIO (0x1102), step 2: no VALUE, the hardware message is TAG + CR LF.
	// Own class so step 3a can attach SAVE_GPIO specific hardware handling here.
	class SaveGpioResponderCommand final : public DeviceResponderBase {
		public:
			static constexpr uint16_t kRequestId   = MSG_SAVE_GPIO_ID;
			static constexpr bool     kReadCommand = false;
			explicit SaveGpioResponderCommand(Peer from);
		protected:
			// No VALUE: writes nothing, returns 0 (the request is a DeviceEmptyRequest; no cast needed).
			int encodeValue(const CCMessage::DeviceRequest&, uint8_t*, size_t) const override { return 0; }
	};
}
```

`encodeValue` là **thuần ảo** ở lớp chung (không có mặc định "trả 0"): một lệnh có VALUE quên viết sẽ không biên dịch, thay vì lặng lẽ gửi `TAG 0D 0A`.

**Lệnh không VALUE: [ĐÃ CHỐT G16 (a), Lang 19/12/2026: "mỗi lệnh một command riêng"]** — 8 lệnh không VALUE mỗi lệnh vẫn một command riêng, một cặp file. Bảng phương án giữ để lưu lý do:

| | Phương án | Được | Mất |
|---|---|---|---|
| **(a) đã chốt** | Mỗi lệnh vẫn một command riêng, một cặp file (8 cặp, mẫu trên) | Đồng nhất "một lệnh = một cặp file + một dòng đăng ký"; bước 3a gắn xử lý phần cứng riêng từng lệnh vào đúng file (READ_GPIO mở tới 100 mục, READ_S25FL064L_ID ba trường, READ_MAX2871 sáu trường, RESET_SYSTEM link rớt, SAVE/CLEAR thời gian flash), chia việc theo lệnh; đúng ý "không nên gộp" | 8 cặp file nhỏ gần giống nhau (khoảng 20 dòng/cặp) |
| (b) | Một command chung cho lệnh không thân, vd template `DeviceNoValueResponder<uint16_t Id, bool Read>` (một cặp file, 8 `using`; cần template vì `registerCommand<T>` chỉ dựng `T(Peer)`, không truyền MsgID) | Ít file | Lại là một chỗ gộp; bước 3a phải tách ra khi lệnh đọc cần mở reply riêng; template khó đọc hơn với người mới |

Dũng khuyến nghị (a) ở bản 1.3; **Lang chốt (a) ngày 19/12/2026** ("mỗi lệnh một command riêng"). Phương án (b) không làm.

### 4.9 Phần chung phía server `DeviceResponderBase`

Lang nói "in ra màn hình chỗ onMessage". Trong framework, request tới server qua `registerCommand<T>(msgId)` tạo **một command cho mỗi request** và giao request ở **`onStart(initial)`** (`MessageRouter.h:77-88`), không qua `onMessage`. LLD hiểu "chỗ onMessage" là "chỗ command server xử lý bản tin nhận được", tức `onStart`, đúng như `SampleResponderCommand` (`SampleResponderCommand.cpp:11-25`) [GIẢ ĐỊNH G13]. Phương án khác (một command sống lâu nhận mọi request qua `onMessage`) cần router chuyển request tới command có sẵn: đổi mô hình định tuyến, là G2a, **không** làm.

**Hình thức phần chung: lớp cơ sở trừu tượng (khuôn "template method"), không dùng helper tự do.** Lý do:
1. Luồng chung (ép về `DeviceRequest`, kiểm MsgID, `isValid()`, đóng khung, in, dựng và gửi reply STATUS) viết **một lần**; 15 command chỉ viết phần riêng (`encodeValue`/`encodeBody`). Với helper tự do, mỗi command phải tự viết lại `onStart`/`onMessage`/`onTimeout` (khoảng 25 dòng × 15 bản sao); bước 3a đổi "in" thành "gửi xuống phần cứng" phải sửa 15 file.
2. `onStart` đánh dấu `final`: mọi lệnh bắt buộc đi qua cùng phép kiểm `isValid()` trước khi đóng và cùng chính sách STATUS (G14); command con không bỏ qua được.
3. Hàm ảo `encodeValue` thay chuỗi `dynamic_cast` theo lớp: lớp chung không include `DeviceRequests.h` hay header lớp request nào (chỉ `DeviceRequest.h` cơ sở), không biết lớp request nào; mỗi command chỉ ép về **đúng một** lớp request của mình, trong file của mình.
4. Bước 3a/3b: thêm hook ảo theo lệnh (vd mở reply thiết bị cho lệnh đọc) vào cùng chỗ.

Đánh đổi: thêm một tầng kế thừa và một lời gọi ảo mỗi request (không đáng kể so với một gói UDP). Không đổi `ICommand`, không đổi luật thread.

```cpp
// platform/command/DeviceResponderBase.h
#ifndef DEVICE_RESPONDER_BASE_H_CCPLATFORM
#define DEVICE_RESPONDER_BASE_H_CCPLATFORM
#include <stddef.h>
#include <stdint.h>
#include <string>
#include "ICommand.h"
#include "../message/DeviceMsgIds.h"
#include "../message/DeviceRequest.h"

namespace CCCommand {
	// Largest hardware VALUE: MANUAL_GPIO_MASK, 3 x 4 bytes.
	constexpr size_t kDevHwMaxValueLen = 12;
	// Largest hardware message: TAG(1) + kDevHwMaxValueLen + CR LF(2) = 15.
	constexpr size_t kDevHwMaxLen = 1 + kDevHwMaxValueLen + 2;
	// UART tag of a device request id (0x1101 -> 0x01).
	constexpr uint8_t devHwTag(uint16_t requestId) {
		return static_cast<uint8_t>(requestId - CCMessage::kDevRequestBase);
	}

	// Frames one hardware (UART) message: TAG + value[0..valueLen) + 0x0D 0x0A (decision G12).
	// Knows nothing about any command. Pure, thread-safe, no logging.
	// Returns 1 + valueLen + 2, or 0 if valueLen > kDevHwMaxValueLen, value == nullptr with valueLen > 0,
	// out == nullptr or cap < the size needed (nothing written then).
	size_t frameDeviceHw(uint8_t tag, const uint8_t* value, size_t valueLen, uint8_t* out, size_t cap);
	// "01 05 80 01 00 02 0D 0A": upper-case hex bytes separated by one space; empty string for n == 0.
	std::string hwToHex(const uint8_t* p, size_t n);

	// Common part of the per-command server responders, step 2. One object per request, created by
	// MessageRouter::registerCommand<T>(T::kRequestId). onStart checks the request, asks the derived
	// command for its hardware VALUE (encodeValue), frames it, prints the hex on stdout (worker thread)
	// and replies with STATUS. Nothing is sent to the hardware yet (step 3a).
	// Demo/bring-up: prints to stdout; not for production.
	class DeviceResponderBase : public ICommand {
		public:
			int onStart   (CCWorker::Context& ctx, const CCMessage::IMessage* initial) final;    // CMD_STOP
			int onMessage (CCWorker::Context& ctx, const CCMessage::IMessage& msg, const Peer& from) final; // CMD_STOP
			int onTimeout (CCWorker::Context& ctx, uint64_t timerId) final;                      // CMD_STOP
			uint16_t requestId()   const { return mRequestId; }
			bool     readCommand() const { return mReadCommand; }
		protected:
			// requestId: the 0x11xx id this command is registered for. readCommand: true for the read
			// commands, which have no hardware data yet and reply STATUS 1 (G14 a).
			DeviceResponderBase(Peer from, uint16_t requestId, bool readCommand);
			// Writes this command's hardware VALUE (no TAG, no CR LF) for req into out (cap bytes).
			// Called on the worker thread only after req.getMsgID() == requestId() and req.isValid().
			// Returns the bytes written (0 for a command without VALUE), or -1 if req cannot be encoded.
			virtual int encodeValue(const CCMessage::DeviceRequest& req, uint8_t* out, size_t cap) const = 0;
		private:
			Peer mFrom;
			uint16_t mRequestId;
			bool mReadCommand;
	};
}
#endif
```

`DeviceResponderBase.cpp` chứa `frameDeviceHw`, `hwToHex` (chép nguyên từ `DeviceHwEncoder.cpp` hiện có) và ba hàm `on*`. `onStart(initial)`:

```
req = dynamic_cast<const DeviceRequest*>(initial)     // one cast to the common base class, never per request class
if req == null or req->getMsgID() != mRequestId:     // wrong registration: programming error
    LogPrint(WARN_LOG, ...); return CMD_STOP           // no reply (no trusted reply id)
tag = devHwTag(mRequestId); replyId = devReplyId(tag)
if !req->isValid():
    printf("[server] dev 0x%04x tid %llx: INVALID fields, reply FAIL\n"); status = FAIL
else:
    uint8_t value[kDevHwMaxValueLen]; int v = encodeValue(*req, value, sizeof value)
    uint8_t hw[kDevHwMaxLen];   size_t n = v < 0 ? 0 : frameDeviceHw(tag, value, size_t(v), hw, sizeof hw)
    if n == 0: printf("[server] dev 0x%04x tid %llx: cannot encode, reply FAIL\n"); status = FAIL
    else:      printf("[server] dev 0x%04x tid %llx: hw %s (not sent: no hardware yet)\n", ..., hwToHex(hw, n))
               status = mReadCommand ? FAIL : OK      // [GIẢ ĐỊNH G14 a]
rsp = makeDeviceMessage(replyId), dynamic_cast to DeviceReply (release into unique_ptr<IIPBaseMessage>);
      if null: LogPrint(WARN), fflush, CMD_STOP; rsp->setStatus(status)   // data empty (C8)
ok = ctx.sendReply(rsp, mFrom, req->getTID())
printf("[server] reply 0x%04x status %u %s\n", ...); fflush(stdout)
return CMD_STOP
```

Dòng in giữ đúng chữ của code 1.2 (người demo đã quen). `onMessage`, `onTimeout`: `return CMD_STOP`.

Luật thread: mọi việc trên thread worker sở hữu command (DESIGN §6–§7); `printf` + `fflush` ngắn như `SampleResponderCommand`; không chặn, không timer, không `runBlocking`. Command con không có trạng thái ngoài ba trường của lớp chung.

**Reply khi chưa có phần cứng [GIẢ ĐỊNH G14]**:

| Phương án | Lệnh ghi (SET_*, SAVE, CLEAR, RELOAD, MANUAL_*, RESET, DAC_*, ADL) | Lệnh đọc (READ_GPIO, READ_S25FL064L_ID, READ_AD5270_RDAC, READ_MAX2871_DIE_ID) |
|---|---|---|
| **(a) khuyến nghị** | `STATUS 0` (OK = "server đã nhận, kiểm và đóng được"; dòng in ghi rõ "not sent") | `STATUS 1` (FAIL): không có dữ liệu thật để trả |
| (b) | `STATUS 0` | `STATUS 0` + dữ liệu giả cố định lấy từ ví dụ UART doc (`0001/0060/0017`, `RDAC 0x0200`, `REG6 0x60000006 …`, `READ_GPIO COUNT 0`) |
| (c) | `STATUS 1` mọi lệnh ("chưa có phần cứng") | `STATUS 1` |

Lý do (a): dữ liệu đọc giả không phân biệt được với dữ liệu thật ở phía client, dễ lọt vào chỗ dùng thật nếu server chạy trước bước 3a; lệnh ghi trả OK để demo luồng client ↔ server trọn vẹn. Khi có phần cứng (bước 3a), STATUS lấy từ reply thật của thiết bị. Lệnh nào là "lệnh đọc" do chính command khai `kReadCommand` (bảng §4.8), không còn danh sách gộp `isDeviceReadTag`.

**Đăng ký**: `CCMessaging::registerDeviceResponders()` trong `platform/messaging/DeviceMessages.cpp`, **một dòng cho mỗi command**, theo thứ tự tag:

```cpp
namespace {
	// One server responder per device request id; T::kRequestId keeps id and class together.
	template <class T> void registerResponder() {
		static_assert(std::is_base_of<CCCommand::DeviceResponderBase, T>::value, "T must be a device responder");
		MessageRouter::registerCommand<T>(T::kRequestId);
	}
}
void registerDeviceResponders() {
	using namespace CCCommand;
	registerResponder<SetGpioResponderCommand>();          // 0x1101
	registerResponder<SaveGpioResponderCommand>();         // 0x1102
	// ... one line per command, 15 lines, in tag order (§4.8 table)
	registerResponder<Adl4355SetResponderCommand>();       // 0x1111
}
```

Gọi sau `registerDeviceMessages()`. Tách khỏi `registerDeviceMessages()` vì phía client không được có handler request. App `server/server.cpp` gọi hai hàm này sau `MessageRouter::Init()` (đã có, `server.cpp:37-38`, không đổi). Tag dự trữ `0x08`, `0x10` không có command nên không có dòng đăng ký (C6).

**Chỗ đặt (phán quyết Dũng, cùng căn cứ §4.1)**: `DeviceResponderBase` và 15 `<Lệnh>ResponderCommand` đặt phẳng trong `platform/command/`, như responder mẫu `SampleResponderCommand` (commit `87a51e3`): chỉ include `message`, `worker/Context.h`, `log` (chiều đã có, `SampleResponderCommand.cpp:1-7`); không thêm module, không thư mục con, không đổi build (wildcard `*.cpp`). **Không** đặt ở `server/` vì `tests/Makefile` chỉ gom `platform/{…command message messaging}` (`tests/Makefile:5-7`). Khi bước 3a gửi bytes xuống phần cứng thật (driver, kênh), chỗ đặt phần gửi là câu hỏi của đề xuất/LLD bước 3a.

**Kiểm §3.4 (Dũng)**: thay đổi 1.3 chỉ đổi cách **chia file bên trong `platform/command`** (một lớp cơ sở trừu tượng + 15 lớp con thay cho một hàm gộp + một command chung) và nội dung hàm đăng ký ở `messaging` (cùng chiều `messaging → command` đã có). Không thêm/tách module hay thư viện, không thư mục con, không đổi `Makefile`/`SUBDIRS`, không đổi layering, không đổi mô hình luồng (vẫn một command mỗi request do `registerCommand<T>` tạo, chạy trên worker), không đổi byte trên dây hay byte phần cứng. Là refactor bên trong một module: **không phải** thay đổi kiến trúc mức hệ thống, nằm trong QĐ-032/QĐ-035.

### 4.10 Cách thêm một lệnh mới (phía server)

Một lệnh mới = **file bản tin của lệnh + một cặp file command + một dòng factory/id + một dòng đăng ký** (1.4):

1. **File bản tin của lệnh** (nếu lệnh chưa có, §4.4.9): lệnh có VALUE tạo `platform/message/<Lệnh>Request.{h,cpp}`; reply có dữ liệu tạo `platform/message/<Lệnh>Reply.{h,cpp}`. Lệnh không VALUE dùng `DeviceEmptyRequest`, reply chỉ-STATUS dùng `DeviceStatusReply`: không file bản tin mới. Thêm `#include` vào header gom `DeviceRequests.h`/`DeviceReplies.h`; thêm cặp macro `MSG_<LỆNH>_ID`/`MSG_<LỆNH>_REPLY_ID` vào `IMessage.h` và hai dòng `MSG_NAME_CASE` vào `MsgNames.h` (để log in được tên).
2. **Một dòng factory/id**: thêm `case` vào `makeDeviceMessage` và id vào `kDeviceMsgIds` (`DeviceMsgFactory.cpp`, một bảng duy nhất; tăng kích thước mảng).
3. Tạo **một cặp file command** `platform/command/<Lệnh>ResponderCommand.{h,cpp}` theo mẫu §4.8 (include đúng header bản tin của lệnh): `kRequestId`, `kReadCommand`; lệnh có VALUE thêm `kValueLen` (≤ `kDevHwMaxValueLen`; lớn hơn thì tăng hằng này, một chỗ) và `static size_t encodeBody(const <Lệnh>Request&, uint8_t*, size_t)` (kiểm `isValid()`, chỉ ghi VALUE, BE qua `putU16/putU32`) cùng `encodeValue` 4 dòng; lệnh không VALUE: `encodeValue` trả 0.
4. Thêm **một dòng** `registerResponder<<Lệnh>ResponderCommand>();` vào `registerDeviceResponders()`.
5. Test: ca roundtrip bản tin (khuôn D1/D6), ví dụ byte vào D13 (gọi `encodeBody` + `frameDeviceHw`), biên/từ chối vào D14 nếu có ràng buộc.

Không sửa `DeviceResponderBase`, `DeviceRequest`/`DeviceReply`, không sửa bản tin hay command của lệnh khác. Hai người làm hai lệnh khác nhau chỉ đụng chung các file "một dòng": `DeviceMsgIds.h`, `DeviceMsgFactory.cpp`, `DeviceRequests.h`/`DeviceReplies.h`, `DeviceMessages.cpp` (mỗi người thêm dòng của mình).

### Hình 4 — Thành phần phía server (mỗi lệnh một command)

```mermaid
flowchart LR
  subgraph msgr["platform/messaging"]
    regr["registerDeviceResponders(): một dòng registerResponder cho mỗi lệnh"]
    rtr["MessageRouter::registerCommand theo T::kRequestId (có sẵn)"]
  end
  subgraph cmdr["platform/command"]
    base["DeviceResponderBase (chung, trừu tượng): onStart final: kiểm MsgID, isValid, gọi encodeValue, đóng khung, in hex, sendReply STATUS"]
    frame["frameDeviceHw(tag, thân): TAG + thân + 0D 0A; hwToHex (thuần, không biết lệnh nào)"]
    sg["SetGpioResponderCommand: encodeBody (ghép word 32 bit)"]
    oth["6 command có VALUE khác: ManualTestGpio, ManualGpioMask, SetGpioCmd, DacSetFreq, Dac61416Set, Adl4355Set; mỗi cái tự có encodeBody"]
    nov["8 command không VALUE: SaveGpio, ReadGpio, ClearGpio, GpioReload, ResetSystem, ReadFlashId, ReadRdac, ReadMax2871; encodeValue trả 0; lệnh đọc kReadCommand = true"]
  end
  subgraph msgm["platform/message (mỗi lớp một cặp file, 1.4)"]
    rq["SetGpioRequest.h, …, DeviceEmptyRequest.h: command include đúng header lớp của mình"]
    rp["DeviceStatusReply.h, … (factory makeDeviceMessage, một bảng)"]
  end
  regr --> rtr
  regr --> sg
  regr --> oth
  regr --> nov
  sg --> base
  oth --> base
  nov --> base
  base --> frame
  sg --> rq
  oth --> rq
  base --> rp
```

Mũi tên là "include/phụ thuộc". Lớp chung không include `DeviceRequests.h` hay header lớp request nào (không biết lớp request cụ thể nào); chỉ command của từng lệnh include header lớp request của nó (`<Lệnh>Request.h`, 1.4).

### Hình 5 — Luồng phía server bước 2 (đóng format, in, chưa gửi)

```mermaid
sequenceDiagram
  participant Cli as "Client (SetGpioCommand)"
  participant Rt as "MessageRouter (server)"
  participant Base as "DeviceResponderBase::onStart (worker)"
  participant Cmd as "SetGpioResponderCommand (cùng đối tượng)"
  participant Frm as "frameDeviceHw (hàm thuần)"
  participant Out as "stdout"
  Cli->>Rt: "UDP 0x1101: index 5, pOn 1, tOn 1, pOff 0, tOff 2"
  Rt->>Rt: "kiểm len = 14 + Length; SetGpioRequest.decode"
  Rt->>Base: "registerCommand: create SetGpioResponderCommand, onStart(initial = request)"
  Base->>Base: "MsgID == kRequestId? isValid()?"
  alt "hợp lệ"
    Base->>Cmd: "encodeValue(req) → encodeBody(SetGpioRequest)"
    Cmd-->>Base: "thân 05 80 01 00 02 (5 byte)"
    Base->>Frm: "frameDeviceHw(0x01, thân)"
    Frm-->>Base: "01 05 80 01 00 02 0D 0A"
    Base->>Out: "[server] dev MSG_SET_GPIO_ID ... hw 01 05 80 01 00 02 0D 0A (not sent)"
    Base->>Rt: "sendReply 0x2101 STATUS 0 (lệnh đọc: kReadCommand, STATUS 1, G14)"
  else "ngoài miền"
    Base->>Out: "[server] ... INVALID fields"
    Base->>Rt: "sendReply 0x2101 STATUS 1"
  end
  Rt->>Cli: "UDP 0x2101, 15 byte, cùng TID"
  Note over Base: "Không gửi xuống FPGA: bước 3a"
```

---

## 5. Đăng ký factory và handler

1. `MessageRouter::Init()`; `registerDeviceMessages()`.
2. Phía server: `registerDeviceResponders()` (§4.9; app `server/` gọi). Phía client: **không** đăng ký handler request. Test đăng ký `DeviceSim` hoặc responder tùy ca.
3. Reply tới host đi qua `TidTable` tới command đang chờ (B5).
4. Request `0x1108/0x1110` hoặc id chưa đăng ký: router vẫn giải mã header; không handler ⇒ `droppedNoHandler`. Reply `0x2108/0x2110` tới đúng TID: command nhận `IIPBaseMessage` ⇒ `BadReply`.

---

## 6. Lệnh kiểm layering và id (WSL, thư mục gốc repo)

```bash
# 1.4: device message files = Device* plus GpioTiming.* plus the 11 per-class pairs (file name = class name)
MSGCLS="SetGpioRequest ManualTestGpioRequest ManualGpioMaskRequest SetGpioCmdRequest DacSetFreqRequest Dac61416SetRequest Adl4355SetRequest ReadGpioReply ReadFlashIdReply ReadRdacReply ReadMax2871Reply"
MSGF="$(ls platform/message/Device* platform/message/GpioTiming.*) $(for c in $MSGCLS; do echo platform/message/$c.h platform/message/$c.cpp; done)"

# 1.4: every per-class pair exists (expect: 22), the merged .cpp files are gone (expect: "No such file")
ls $(for c in $MSGCLS; do echo platform/message/$c.h platform/message/$c.cpp; done) | wc -l
ls platform/message/DeviceRequests.cpp platform/message/DeviceReplies.cpp

# 1.4: the umbrella headers only include (expect: no output)
grep -vnE '^\s*(#include|#ifndef|#define|#endif|//|$)' platform/message/DeviceRequests.h platform/message/DeviceReplies.h

# message must not include messaging / worker / command / transport (expect: no output)
grep -nE '#include "\.\./(messaging|worker|command|transport)/' $MSGF

# command Device*/SetGpio*/ReadFlash* must not include messaging/transport (expect: no output)
grep -rnE '#include "\.\./(transport|messaging)/' platform/command/Device* platform/command/SetGpioCommand.* platform/command/ReadFlashIdCommand.*

# server side responders: the common base plus the 15 per-command files (SampleResponderCommand excluded)
DEVRSP="platform/command/DeviceResponderBase.* $(ls platform/command/*ResponderCommand.* | grep -v SampleResponderCommand)"

# server side step 2 only prints: no device/file I/O, no thread (C15) (expect: no output)
grep -nE '\b(open|write|fopen|ioctl)\(|ThreadFactory|IThread' $DEVRSP

# 1.3: one responder per command (expect: 30 files = 15 pairs)
ls platform/command/*ResponderCommand.* | grep -v SampleResponderCommand | wc -l

# 1.3: the common part knows no request class (expect: no output)
grep -nE 'DeviceRequests\.h|(SetGpio|ManualTestGpio|ManualGpioMask|SetGpioCmd|DacSetFreq|Dac61416Set|Adl4355Set)Request' platform/command/DeviceResponderBase.*

# 1.3: each responder casts to at most one request class, its own (expect: every count <= 1)
grep -cE 'dynamic_cast<const [A-Za-z0-9]+Request\*>' $(ls platform/command/*ResponderCommand.cpp | grep -v SampleResponderCommand)

# 1.3: bit packing only in SET_GPIO's own files (expect: only SetGpioResponderCommand.cpp and .h, the .h for its comment)
grep -lE '<<|>>' $DEVRSP

# 1.3: the merged encoder and the shared responder are gone (expect: no output, and "No such file" from ls)
grep -rnE 'DeviceHwEncoder|DeviceResponderCommand|encodeDeviceHw|isDeviceReadTag' platform server tests --include=*.cpp --include=*.h
ls platform/command/DeviceHwEncoder.* platform/command/DeviceResponderCommand.*

# MsgIDs 0x11xx / 0x21xx unused before this step (after: only the new Device* files and tests)
grep -rnE '0x(11|21)[0-9A-Fa-f]{2}' platform server client m2m tests --include=*.cpp --include=*.h

# test ports 39081-39084 unused before this step
grep -rnE '3908[1-4]' tests --include=*.cpp --include=*.h

# no bit shifting in the message classes (C13; byte order lives in DeviceMsgCodec.h) (expect: no output)
grep -nE '<<|>>' $(echo $MSGF | tr ' ' '\n' | grep -v DeviceMsgCodec.h)

# no 32-bit GPIO word anywhere on the client side (C14) (expect: no output)
# (SetGpioResponderCommand is the server-side packer and is excluded on purpose)
grep -rniE 'gpio.?word|timing.?word|\bword\(' $MSGF platform/messaging/DeviceMessages.* platform/command/DeviceCommandTypes.h platform/command/SetGpioCommand.*
```

---

## 7. Kế hoạch test (15 ca cơ bản)

Chỉ chạy các ca này (Lang: không chạy cả bộ):

```bash
make -C tests build/run_tests_plain
cd tests && ./build/run_tests_plain <tên ca>
```

"Đỏ trên code cũ": mọi ca đều **đỏ** (không biên dịch: chưa có `DeviceRequest.h`, …) vì là chức năng mới; D12 còn đỏ theo hành vi (không factory ⇒ request bị `droppedNoHandler`, không phải `droppedBadMessage`). Chưa kiểm vì chưa có code.

File: `tests/device_msg_test.cpp` (D1–D8, D12), `tests/device_cmd_test.cpp` (D9–D11), `tests/device_hw_test.cpp` (D13–D15), `tests/device_sim.h`.

| # | Tên ca | Đầu vào | Mong đợi |
|---|---|---|---|
| D1 | `dev_set_gpio_request_bytes_and_roundtrip` | `SetGpioRequest.set(5, {pOn 1, tOn 0x0001, pOff 0, tOff 0x0002})`, `setTID(0x00000001_0000ABCD)`; `encode`; rồi `stampWireLengthAndSeq` | `encode` trả 21; byte đúng Hình 2 (`05 01 00 01 00 00 02` sau header); trước khi stamp, Length trên dây là 0 (C5); `decode` lại cho `index 5` và `timing` bằng nhau; `isValid()` true |
| D2 | `dev_request_length_must_match` | `SetGpioRequest::decode` với Length 5, 6, 8, 0 (len khớp `14+Length`); `DeviceEmptyRequest(0x1102)` Length 1; gói đúng Length nhưng MsgID `0x1103` đưa vào `SetGpioRequest`; gói `len` 20 mà Length 7 | tất cả `-1`; gói đúng trả `21` / `14` |
| D3 | `dev_status_reply_decode` | `DeviceStatusReply(0x2101)` với STATUS 0, 1, 2 (Length 1); STATUS 3; Length 0; Length 2 | 0/1/2 → `decode` > 0, `ok()` đúng; STATUS 3, Length 0, Length 2 → `-1` |
| D4 | `dev_reply_non_ok_has_no_data` | `ReadFlashIdReply`: (STATUS 1, Length 1), (1, 7), (0, 1), (0, 7); rồi `setStatus(1)` + `encode` | (1,1) ok, dữ liệu về 0; (1,7), (0,1) → `-1`; (0,7) ok; `encode` khi STATUS 1 trả 15 |
| D5 | `dev_read_gpio_reply_variable_length` | (a) COUNT 0 (Length 2); (b) hai mục như Hình 2 (Length 16); (c) COUNT 100 (Length 702); (d) COUNT 101; (e) COUNT 2 nhưng Length 15; (f) index 100; (g) trùng index; (h) một mục `tOn = 0x8000`; (i) giải mã (b) rồi giải mã (a) trên **cùng** object | (a)(b)(c) ok, `entries().size()` đúng, byte (b) khớp Hình 2 sau `encode`; (d)–(h) `-1`; (i) còn 0 mục; `addEntry` mục 101 / index 100 / trùng / `pOn = 2` trả `false` |
| D6 | `dev_fixed_replies_roundtrip` | `ReadFlashIdReply(0x0001,0x0060,0x0017)` Length 7; `ReadRdacReply(0x0200)` Length 3; `ReadMax2871Reply(reg6 0x60000006, readStatus 0, die 6, adc 0, adcv 0, vco 0)` Length 10 (gói 24 byte) | `encode` đúng byte big-endian (`00 00 01 00 60 00 17`, …); `decode` lại bằng nhau |
| D7 | `dev_request_is_valid_domain` | `SetGpioRequest` index 99/100, `pOn`/`pOff` 1/2, `tOn`/`tOff` 0x7FFF/0x8000; `Dac61416SetRequest` biên (device 1, ch 15, range 7, code 4095) và từng trường vượt 1; `Adl4355SetRequest` channel 2, fastAttack 4, gain −128; `ManualTestGpioRequest` flag 2 | biên → `true`; vượt → `false`; ADL gain −128 vẫn `true`, `clampGainDb(-128) == -9`, `clampGainDb(100) == 26`; **`decode` của request ngoài miền vẫn thành công** (C10) |
| D8 | `dev_reserved_tags_not_registered` | `makeDeviceMessage` với `0x1108, 0x2108, 0x1110, 0x2110, 0x1100, 0x3101`; với cả 30 id của `kDeviceMsgIds` | 6 id đầu `nullptr`; 30 id kia khác `nullptr`; `kDeviceMsgIds` không có tag `0x08`, `0x10` |
| D9 | `dev_set_gpio_command_ok_and_fail` | Hai `openUdp` (client 39081, `DeviceSim` vai server 39082); sim trả STATUS 0 rồi 1; `SetGpioCommand(index 5, {1, 0x0001, 0, 0x0002})` | `ResultCallback(Ok)` lần 1; `ResultCallback(DeviceFail)` lần 2; sim nhận đúng `index` và bốn trường rời; `ResultCallback` mỗi lần đúng một lần; reply cùng TID |
| D10 | `dev_read_flash_id_command_and_timeout` | Sim trả ID `0001/0060/0017`; sau đó sim `silent`, `timeoutMs = 200` | `ResultCallback(Ok, {1, 0x60, 0x17})`; ca im lặng → `ResultCallback(Timeout)` trong ≤ ~1 s, `FlashId` rỗng |
| D11 | `dev_command_invalid_argument_not_sent` | `SetGpioCommand` index 100; rồi index 5 với `tOn = 0x8000` | cả hai `ResultCallback(InvalidArgument)`; sim nhận **0** request |
| D12 | `dev_bad_value_length_dropped_by_router` | `DeviceSim` có handler `0x1101`; gửi thô gói `0x1101` Length 5 (len 19, khớp `14+Length`) bằng socket UDP POSIX riêng trong test (router không có đường gửi byte thô, QĐ-032 điểm 6) | handler **không** chạy; `stats().droppedBadMessage` tăng 1; `droppedBadLength` không đổi |

| D13 | `dev_hw_encode_matches_uart_examples` | Helper trong test: `C::encodeBody(req, value, sizeof value)` của **command của chính lệnh** rồi `frameDeviceHw(devHwTag(C::kRequestId), value, n, out, sizeof out)` + `hwToHex`. Cho: SET_GPIO (5; 1, 0x0001, 0, 0x0002); DAC_SET_FREQ 434; DAC61416_SET (0, 0, 5, 0x0800); DAC61416_SET (1, 15, 0, 0x0FFF); ADL4355_SET (1, −5, 3); MANUAL_GPIO_MASK (0xFFFFFFFF, 0, 0); SET_GPIO_CMD (0, 0x00001000); **MANUAL_TEST_GPIO flag 1** (mới 1.3: đủ 7 hàm `encodeBody`); lệnh không VALUE: `frameDeviceHw(devHwTag(SaveGpioResponderCommand::kRequestId), nullptr, 0, …)` và tương tự `GpioReloadResponderCommand` | lần lượt đúng từng byte (mọi chuỗi kết thúc `0D 0A`, G12): `01 05 80 01 00 02 0D 0A`; `0E 00 00 01 B2 0D 0A`; `0F 00 00 05 08 00 0D 0A`; `0F 01 0F 00 0F FF 0D 0A`; `11 01 FB 03 0D 0A`; `07 FF FF FF FF 00 00 00 00 00 00 00 00 0D 0A`; `0A 00 00 00 10 00 0D 0A`; `06 01 0D 0A`; `02 0D 0A`; `05 0D 0A`. `encodeBody` trả `kValueLen` (5, 4, 5, 5, 3, 12, 5, 1); `frameDeviceHw` trả số byte (8, 7, 8, 8, 6, 15, 8, 4, 3, 3) |
| D14 | `dev_hw_encode_bit_edges_and_rejects` | (a) SET_GPIO (99; 1, 0x7FFF, 1, 0x7FFF) và (0; 0, 0, 0, 0) qua `encodeBody` + `frameDeviceHw`; (b) `SetGpioResponderCommand::encodeBody` với (5; 0, 0x8000, 0, 0) ngoài miền, `out` điền sẵn `0xEE`; `Dac61416SetResponderCommand::encodeBody` với `device 2`; (c) `SetGpioResponderCommand::encodeBody` `cap` 4 và 5; (d) `frameDeviceHw` thân 5 byte với `cap` 7 (thiếu đúng 1 byte cho `0A`) và 8; `valueLen` 13 (> `kDevHwMaxValueLen`); `value == nullptr` với `valueLen` 1; (e) hằng của command: `kReadCommand` của 15 command; `kRequestId` của 15 command | (a) `01 63 FF FF FF FF 0D 0A`; `01 00 00 00 00 00 0D 0A`; (b) cả hai trả 0, `out[0]` vẫn `0xEE` (không tràn bit, không ghi gì); (c) 0 rồi 5; (d) 0 rồi 8 và đúng `01 05 80 01 00 02 0D 0A`; 0; 0; (e) `true` đúng cho `ReadGpio`, `ReadFlashId`, `ReadRdac`, `ReadMax2871`, `false` cho 11 command còn lại (thay `isDeviceReadTag` đã bỏ); `kRequestId == 0x1100 + tag` đúng bảng §4.8, không command nào mang `0x1108`/`0x1110` (thay ca "MsgID dự trữ" của 1.2: không còn bộ đóng gộp nhận MsgID tùy ý) |
| D15 | `dev_responder_replies_over_udp` | `registerDeviceMessages()` + `registerDeviceResponders()` ở cổng server 39084, client 39083; client gửi (a) SET_GPIO hợp lệ, (b) SET_GPIO `index 100`, (c) `READ_S25FL064L_ID` (bằng `Probe` + `ctx.sendRequest`) | (a) reply `0x2101` STATUS 0; (b) `0x2101` STATUS 1; (c) `0x210B` STATUS 1, Length 1 (G14 a); mỗi reply cùng TID; không kiểm stdout (chỉ in). **Không đổi ở 1.3**: nay (a)(b) đi qua `SetGpioResponderCommand`, (c) qua `ReadFlashIdResponderCommand`, cùng `DeviceResponderBase::onStart` |

D9–D12, D15 dùng `Probe`/`waitUntil` kiểu `router_test.cpp`; mỗi ca `MessageRouter::Reset()` đầu và cuối; D9–D12 dùng 39081/39082, D15 dùng 39083/39084 (ca chạy tuần tự, `Reset()` đóng endpoint giữa các ca). D13–D14 là hàm thuần, không mạng, không worker.

1.3: D13, D14 viết lại cho code 1.2 (cây làm việc có `DeviceHwEncoder`) phải **đỏ** (không biên dịch: chưa có `DeviceResponderBase.h`, `*ResponderCommand.h`); D15 xanh trên cả code 1.2 và 1.3 (hành vi qua mạng không đổi, đó là mục đích). Vân ghi rõ đã kiểm đỏ hay chưa.

---

## 8. Thứ tự commit, điều kiện xong, file

### 8.1 Thứ tự commit dự kiến (mỗi commit build và qua ca của nó)

| # | Commit (tiếng Anh) | Nội dung | Ca test |
|---|---|---|---|
| 1 | `Message: device message classes and factory` | `DeviceMsgIds.h`, `DeviceMsgCodec.h`, `DeviceRequest.*`, `DeviceReply.*`, `DeviceEmptyRequest.h`, `DeviceStatusReply.h`, `GpioTiming.{h,cpp}`, 11 cặp `<TênLớp>.{h,cpp}` (§4.4.9), header gom `DeviceRequests.h`, `DeviceReplies.h`, `DeviceMsgFactory.*`; `tests/device_msg_test.cpp` phần D1–D8. **Không** đưa vào commit: `DeviceRequests.cpp`, `DeviceReplies.cpp` (bỏ khỏi cây làm việc, 1.4) | D1–D8 |
| 2 | `Messaging: registerDeviceMessages` | `DeviceMessages.*` (chỉ `registerDeviceMessages`); `tests/device_sim.h`; test D12 | D12 |
| 3 | `Command: SetGpio and ReadFlashId device commands` | `DeviceCommandTypes.h`, hai command client; `tests/device_cmd_test.cpp` | D9, D10, D11 |
| 4 | `Command: per-command device server responders` | `DeviceResponderBase.{h,cpp}` và 15 cặp `<Lệnh>ResponderCommand.{h,cpp}` (§4.8); thêm `registerDeviceResponders()` (một dòng mỗi command) vào `DeviceMessages.*`; `tests/device_hw_test.cpp`. **Không** đưa vào commit: `DeviceHwEncoder.*`, `DeviceResponderCommand.*` (bỏ khỏi cây làm việc; chưa từng commit nên không phải xóa file git theo dõi, không G4) | D13, D14, D15 |
| 5 | `Apps: server registers device responders` | `server/server.cpp` (+ `client/client.cpp` nếu G15) | `make -C tests apps-check`, `make -C tests demo` (build) |
| 6 | `Docs: device MsgID range in ARCHITECTURE` | Dũng sửa `docs/ARCHITECTURE.md` §4.5 (dải `0x11xx/0x21xx`, ranh giới client ↔ server ↔ phần cứng sau khi Lang trả lời D10) | không |

(Dũng 1.1: gộp commit 1 và 2 của bản 1.0. Bản 1.0 cho commit 1 "kèm hai lớp nhỏ đủ cho ca" D2–D4, tức phải tách một phần lớp bản tin sang commit trước: dễ commit không build hoặc tách hunk. 1.4: dù nay mỗi lớp một file, vẫn giữ một commit cho cả bộ lớp bản tin vì factory và D8 cần đủ 30 id cùng lúc.)

Vân viết test trước mỗi commit (đỏ vì chưa biên dịch), Long code cho qua (Lang chỉ định Long làm cả `platform/command` ở bước này). Mọi commit trên `main` (QĐ-030), dòng cuối thân commit `Agent: <mã>`, Quân đọc diff trước khi commit.

### 8.2 Điều kiện xong

- 15 ca D1–D15 qua (chạy riêng từng ca, `plain`; thêm `asan` cho riêng các ca này, không chạy cả bộ). LLD này chưa chạy gì.
- `make -C tests apps-check` và `make -C tests demo` exit 0 sau commit 5.
- Các lệnh grep §6 đúng kỳ vọng; `git diff --stat` chỉ có file mới trong `platform/{message,messaging,command}`, `tests`, cộng `server/server.cpp` (và `client/client.cpp` nếu G15), `docs/ARCHITECTURE.md` (C12).
- Các ca bước 1 vẫn qua.
- Không có đường nào gửi bytes phần cứng ra ngoài tiến trình (C15).
- (1.3) Mỗi lệnh một command server, một cặp file; phép đóng thân của mỗi lệnh có VALUE chỉ nằm trong file của lệnh đó; `DeviceResponderBase` không biết lớp request nào; `DeviceHwEncoder.*`, `DeviceResponderCommand.*` không còn trên cây (các grep 1.3 ở §6).
- (1.4) Mỗi lớp bản tin riêng một cặp file tên bằng tên lớp (11 cặp), phần chung `DeviceEmptyRequest.h`, `DeviceStatusReply.h`, `GpioTiming.{h,cpp}`; `DeviceRequests.h`/`DeviceReplies.h` chỉ `#include`; `DeviceRequests.cpp`, `DeviceReplies.cpp` không còn (các grep 1.4 ở §6). 15 ca D1–D15 không đổi nội dung, vẫn qua.

### 8.3 File và người làm

| File | Việc | Người |
|---|---|---|
| `platform/message/DeviceMsgIds.h`, `DeviceMsgCodec.h` | tạo | Long |
| `platform/message/DeviceRequest.{h,cpp}`, `DeviceReply.{h,cpp}` | tạo | Long |
| `platform/message/DeviceEmptyRequest.h`, `DeviceStatusReply.h`, `GpioTiming.{h,cpp}` (phần dùng chung, mỗi thứ một file, 1.4) | tạo | Long |
| 11 cặp lớp bản tin: `platform/message/{SetGpioRequest,ManualTestGpioRequest,ManualGpioMaskRequest,SetGpioCmdRequest,DacSetFreqRequest,Dac61416SetRequest,Adl4355SetRequest,ReadGpioReply,ReadFlashIdReply,ReadRdacReply,ReadMax2871Reply}.{h,cpp}` (1.4) | tạo (mỗi cặp làm/sửa độc lập) | Long |
| `platform/message/DeviceRequests.h`, `DeviceReplies.h` | tạo: header gom, chỉ `#include` (1.4) | Long |
| `platform/message/DeviceRequests.cpp`, `DeviceReplies.cpp` (bản 1.3, chưa commit) | **bỏ** khỏi cây làm việc (1.4; nội dung chuyển sang file theo lớp) | Long |
| `platform/message/DeviceMsgFactory.{h,cpp}` | tạo | Long |
| `platform/messaging/DeviceMessages.{h,cpp}` (`registerDeviceMessages`, `registerDeviceResponders`) | tạo | Long |
| `platform/command/DeviceCommandTypes.h`, `SetGpioCommand.{h,cpp}`, `ReadFlashIdCommand.{h,cpp}` | tạo | Long (Lang chỉ định 19/12/2026, thay Hưng ở bước này) |
| `platform/command/DeviceResponderBase.{h,cpp}` (phần chung: `frameDeviceHw`, `hwToHex`, lớp cơ sở) | tạo | Long |
| 7 cặp có VALUE: `platform/command/{SetGpio,ManualTestGpio,ManualGpioMask,SetGpioCmd,DacSetFreq,Dac61416Set,Adl4355Set}ResponderCommand.{h,cpp}` | tạo (mỗi cặp làm/sửa độc lập; chia người theo lệnh được) | Long |
| 8 cặp không VALUE: `platform/command/{SaveGpio,ReadGpio,ClearGpio,GpioReload,ResetSystem,ReadFlashId,ReadRdac,ReadMax2871}ResponderCommand.{h,cpp}` (G16 a, đã chốt) | tạo | Long |
| `platform/command/DeviceHwEncoder.{h,cpp}`, `DeviceResponderCommand.{h,cpp}` (bản 1.2, chưa commit) | **bỏ** khỏi cây làm việc | Long |
| `server/server.cpp` (`client/client.cpp` nếu G15) | sửa: đăng ký responder (và một lệnh demo) | Long |
| `tests/device_msg_test.cpp`, `device_cmd_test.cpp`, `device_hw_test.cpp`, `device_sim.h` | tạo | Vân |
| `docs/ARCHITECTURE.md` §4.5 | dải MsgID thiết bị | Dũng |
| `platform/*/Makefile`, `tests/Makefile`, `SUBDIRS` | **không sửa** (phương án A) | — |

---

## 9. Điểm chưa chắc

### 9.1 [GIẢ ĐỊNH]

Cột "Dũng" là phán quyết khi duyệt bản 1.1.

| # | Giả định | Phương án khác | Dũng |
|---|---|---|---|
| G1 | Reply `STATUS != 0` **không** mang dữ liệu, `Length == 1` (§4.3) | Luôn đủ độ dài, điền 0 | **Duyệt.** Độ dài vẫn xác định hoàn toàn bởi (MsgID, STATUS), không trái QĐ-032 điểm 5; giữ [CẦN XÁC NHẬN] mục 3. Với QĐ-034, người trả reply là **server** (đội tự code), nên đây là quyết định của đội, không còn phụ thuộc firmware |
| G2 | `decode` chỉ kiểm khung; miền giá trị kiểm ở `isValid()` | `decode` bác cả giá trị ngoài miền | **Duyệt** cho request (server phải nhận được để trả `FAIL`). Reply `READ_GPIO`: xem G11 |
| G3 | `READ_GPIO` không ràng buộc thứ tự index; nhận mục toàn 0; trùng/ngoài miền thì bác cả reply | Bắt buộc tăng dần | **Duyệt** |
| G4 | Timeout: mặc định 1 s; flash 5 s; READ_GPIO 5 s; RESET 15 s | Theo số đo của FPGA | **Duyệt** làm giá trị tạm; chỉ `kDevTimeoutDefaultMs` được dùng ở bước này |
| G5 | Đặt file phẳng trong ba thư mục có sẵn (phương án A) | B hoặc C: `[CHỜ DUYỆT KT]` | **Duyệt, nằm trong QĐ-032** (§4.1, §4.9). Không phải `[CHỜ DUYỆT KT]` |
| G6 | `ResultCallback` là `std::function` chạy trên worker, không gọi khi `Shutdown` | `std::promise` | **Duyệt** (`ICommand.h:38-43`: `onShutdown` không theo sau callback nào) |
| G7 | Server trả `STATUS = 2` khi request sai độ dài VALUE | Im lặng / bỏ gói | **Đổi**: với framework hiện có, request sai độ dài bị router bỏ ở `decode` (`droppedBadMessage`, `MessageRouter.cpp:282-285`) **trước** khi tới handler, nên server **không** trả gì; client hết timeout. `STATUS = 2` chỉ dùng khi server thấy định dạng sai sau decode (hiện không có ca nào). Không thêm đường trả lời cho gói hỏng (dữ liệu không tin cậy, tránh khuếch đại) |
| G8 | Tên lớp/hằng giữ `Adl4355` theo UART doc | Đổi `Adl5205` nếu FPGA xác nhận | **Duyệt** |
| G9 | `SET_GPIO` mang `word(4)` hay bốn trường rời | — | **Đã chốt** (Lang 19/12/2026, QĐ-034): **bốn trường rời**, server ghép word 32 bit. Đổi được cô lập ở `GpioTiming`/`SetGpioRequest`/`ReadGpioReply` |
| G10 | Rà C14: giữ `MANUAL_GPIO_MASK` ba mask u32, `SET_GPIO_CMD.value` u32 thô, MAX2871 `reg6` thô | Mask → danh sách chỉ số GPIO; bỏ `SET_GPIO_CMD` khỏi giao diện client ↔ server hoặc tách trường; bỏ `reg6` | Dũng đề xuất giữ (§3 bảng rà); **Quân báo Lang** vì có hai cách hiểu "trường rời" |
| G11 | `ReadGpioReply::decode` bác cả reply khi `pOn/pOff > 1` hoặc `tOn/tOff > 0x7FFF` | Nhận mọi giá trị, để client tự `isValid()` | Dũng chọn bác: reply do server dựng từ word 32 bit nên giá trị ngoài miền là lỗi server; rẻ và chặt |
| G12 | Format phần cứng khi đóng = `TAG + VALUE` BE + `0D 0A`, mỗi request một message UART | — | **Đã chốt** (Lang 19/12/2026: "có cần 0D0A nhé"), §4.8. Format này chỉ in ở bước 2; dùng nó làm format gửi thật xuống FPGA vẫn là câu hỏi D10 cho Lang |
| G13 | "In ra màn hình chỗ onMessage" = chỗ command server xử lý request, tức `onStart(initial)` của command tạo bởi `registerCommand<T>` | Command sống lâu nhận request qua `onMessage`: đổi mô hình định tuyến (G2a) | Dũng chọn `onStart`, không đổi framework; **Quân báo Lang** một dòng |
| G14 | Reply khi chưa có phần cứng: lệnh ghi `STATUS 0`, lệnh đọc `STATUS 1` (§4.9 phương án a) | (b) đọc trả dữ liệu giả từ UART doc; (c) mọi lệnh `STATUS 1` | Dũng khuyến nghị (a); **Quân báo Lang** |
| G16 | (1.3) Lệnh không VALUE (8 lệnh): mỗi lệnh vẫn một command server riêng, một cặp file (§4.8 phương án a) | (b) một command chung cho lệnh không thân (template `DeviceNoValueResponder<Id, Read>`, một cặp file) | **ĐÃ CHỐT (Lang 19/12/2026)**: phương án (a), "mỗi lệnh một command riêng". Dũng đã khuyến nghị (a) ở 1.3: đúng ý "không nên gộp", bước 3a mỗi lệnh (nhất là 4 lệnh đọc, RESET) có xử lý phần cứng riêng |
| G15 | Demo: `server/` đăng ký responder (bắt buộc); `client/` thêm **một** `SetGpioCommand` lúc khởi động để thấy dòng in ở server | Không sửa `client/`; demo bằng test D15 | Dũng khuyến nghị sửa cả `client/` (một lệnh, in kết quả `ResultCallback`), Long làm; Quân có thể bỏ nếu Lang không cần |

### 9.2 [CẦN XÁC NHẬN] (sự thật, không giả định)

1. **Tên chip**: `ADL4355` hay `ADL5205` (tag `0x11`; UART doc đặt `ADL4355_SET` nhưng mô tả "ADL5205 gain stage"). Câu hỏi FPGA 10.
2. **FPGA nhận gì và trả gì** (câu hỏi FPGA 6, 8, nay gắn với D10): theo QĐ-034 reply 0x21xx do **server** dựng; câu hỏi còn lại là firmware trả lời server bằng chữ (UART cũ) hay nhị phân, để server mở reply thiết bị ở bước 3a. Ngoài LLD này.
3. **Reply `STATUS != 0` có kèm dữ liệu không** (G1): nay là quyết định của đội (server tự dựng reply), Dũng đã duyệt G1; câu hỏi FPGA chỉ còn để server biết khi nào thiết bị báo lỗi.
4. **Thời gian thật** của `SAVE_GPIO`, `CLEAR_GPIO`, `READ_GPIO` (UART cũ in mỗi dòng cách 300 ms; đọc đủ 100 mục có thể lâu hơn "vài giây") và thời gian link rớt sau `RESET_SYSTEM` (câu hỏi FPGA 7).
5. **`READ_GPIO`**: firmware trả tối đa bao nhiêu mục trong **một** bản tin (100 mục = Length 702, vừa khung 2 KB); thứ tự index (G3).
6. **Nghĩa trường `status` của `READ_MAX2871_DIE_ID`** (`REG6=… status=0`) và `ADCV` (cờ hay giá trị).
7. **`SET_GPIO_CMD`**: `regIndex` tối đa (offset `0x2C + index×4`); **`DAC_SET_FREQ`**: miền `freqMHz` hợp lệ. Hiện `isValid()` luôn `true` cho hai lệnh này.
8. **Hành vi thiết bị với MsgID lạ/dự trữ** (UART cũ: `CMD FORMAT FAIL` cả message): trả `STATUS = 2` với MsgID reply nào, hay im lặng.
9. **`ADL4355_SET`**: thiết bị kẹp `gainDb` (UART doc: "kẹp") hay trả `FAIL` khi ngoài −9..+26.
10. Còn máy nào chạy build 12 byte cũ (đề xuất 5.2; không ảnh hưởng LLD này).

---

## 10. Rủi ro và cổng PO

- **Cổng PO**: không chạm G2 mới (Dũng phán §4.1, §4.9: nằm trong QĐ-032); 15 lệnh bản tin + 2 command client là đúng đề xuất mục 6 dòng "2." (bản tin theo bảng, command 1-2 lệnh mẫu); responder server và bộ đóng là phạm vi Lang mở thêm 19/12/2026. Không G3/G4/G5 (không mở cổng mạng mới: demo vẫn `127.0.0.1`).
- **Phải đưa Lang (G2a, trước LLD bước 3a, không chặn bước 2)**: D10 — ranh giới client ↔ server ↔ phần cứng của QĐ-034 lệch đề xuất mục 1.1 điểm 1 và 6 (FPGA nói cùng khuôn bản tin 14 byte). Kênh FPGA chở gì: (A) bản tin 14 byte với VALUE trường rời như client ↔ server (FPGA tự ghép bit); (B) format phần cứng `TAG + VALUE` do server đóng (§4.8), trong khung GFP; (C) khác. Dũng nghiêng (B) vì khớp câu "việc gửi, nhận xuống phần cứng sẽ được đóng theo đúng format", nhưng khi đó TID/MsgID không còn tới FPGA và `TidTable`/reply-đúng-kênh (QĐ-032 điểm 4) phải nằm ở server: đổi thiết kế bước 3a/3b đã duyệt, phải có đề xuất sửa.
- **Báo Lang (không chặn code)**: G10, G13, G14, G15; chỗ đặt code (§4.1) để Lang biết. G16 đã chốt (a) (Lang 19/12/2026).
- **1.4 không chạm kiến trúc mức hệ thống** (Dũng kiểm theo §3.4, cuối §4.4.9): chỉ chia lại file bên trong `platform/message`, build vẫn wildcard, layering, API, byte không đổi.
- **1.3 không chạm kiến trúc mức hệ thống** (Dũng kiểm theo §3.4, cuối §4.9): refactor trong `platform/command` + nội dung hàm đăng ký ở `messaging`, không module/thư mục/Makefile mới, không đổi layering, mô hình luồng, byte trên dây hay byte phần cứng.
- **Nếu chọn phương án B/C ở §4.1**: `[CHỜ DUYỆT KT]`, phải đưa Lang.
- **Rủi ro**: phép đóng (§4.8) dựa trên UART doc chưa được bên FPGA xác nhận dùng tiếp; sai ở lệnh nào thì chỉ sửa `encodeBody` trong command của lệnh đó (thuần, có D13–D14); sai khung chung (`0D 0A`) thì chỉ sửa `frameDeviceHw`. Lớp bản tin không phụ thuộc.
- **Đồng thời**: `decode`/`encode`/`encodeBody`/`frameDeviceHw` không giữ trạng thái chung; `makeDeviceMessage` thuần. Handler của `DeviceSim` chạy trên thread nhận endpoint và gọi `send` từ đó (như `PeerMonitor::answerHeartbeat`), có tiền lệ trên UDP. Mỗi `<Lệnh>ResponderCommand` chạy trên worker, một command mỗi request, `CMD_STOP` ngay: không giữ trạng thái giữa request.
- **Dữ liệu không tin cậy phía server**: request tới từ mạng; router chỉ giao cho responder sau `decode` thành công (độ dài đúng); responder kiểm `isValid()` **trước** khi ghép bit (chặn tràn `tOn` vào bit `p_on`); bytes in ra là hex, không in chuỗi do mạng gửi.

## 11. Nhật ký phiên bản

| Phiên bản | Ngày | Ghi chú |
|---|---|---|
| 1.0 | 2026-12-19 | Lan soạn từ phiếu GV-20261219-02, đã gộp chỉ đạo của Lang "không chia theo bit"; chờ Dũng duyệt |
| 1.1 | 2026-12-19 | Dũng duyệt và sửa thẳng: G9 chốt bốn trường rời (`GpioTiming`, `SET_GPIO` Length 7, `READ_GPIO` 7 byte/mục, tối đa 702); C14 quy tắc trường rời và bảng rà 15 lệnh; Hình 1b ranh giới; phán chỗ đặt code (§4.1); phạm vi Lang mở thêm: `DeviceHwEncoder`, `DeviceResponderCommand`, `server/` (§4.8, §4.9, Hình 4, D13–D15); Long làm cả `platform/command`; gộp commit 1+2; `clearData` trước `readData`; G7 đổi; D10 lệch đề xuất cho bước 3a |
| 1.2 | 2026-12-19 | Dũng: G12 đã chốt (Lang 19/12/2026, "có cần 0D0A nhé"): mỗi request đóng thành một message UART `TAG + VALUE + 0D 0A`; `kDevHwMaxLen` 13 → 15; byte mong đợi D13, D14, Hình 1b, Hình 4. Không đổi tên hàm hay chữ ký |
| 1.2 (sửa chữ) | 2026-12-19 | Dũng sửa số học theo phát hiện của Vân: `ReadMax2871Reply` dữ liệu 9 byte (4+1+1+1+1+1), Length OK **10** (không phải 9) ở bảng tóm tắt §4.2, bảng reply §4.2, comment §4.4.6, D6; phương án "bỏ `reg6`" ở bảng rà C14 thành Length 6. Đã soát lại các Length khác (request 7/1/12/5/4/5/3/0; reply 1, `2 + 7×COUNT` ≤ 702, 7, 3; gói 21/15/30/716 byte): đúng. Code và test (10) không đổi |
| 1.3 | 2026-12-19 | Dũng, theo review code của Lang ("việc encodeBody của từng message nên đẩy vào từng command, để sau này dễ maintain và chia việc, không nên gộp"): mỗi lệnh một command server `<Lệnh>ResponderCommand` (15 cặp file), lệnh có VALUE tự chứa `static size_t encodeBody(const <Lệnh>Request&, uint8_t*, size_t)`; phần chung `DeviceResponderBase` (lớp cơ sở, `onStart` final, hàm ảo `encodeValue`; `frameDeviceHw`, `hwToHex`), không còn chuỗi `dynamic_cast`; `kReadCommand` theo command thay `isDeviceReadTag`; đăng ký một dòng mỗi command; §4.10 cách thêm lệnh; bỏ `DeviceHwEncoder.*`, `DeviceResponderCommand.*` (chưa commit). Hình 1, 1b, 4 (mới: thành phần server), 5 (luồng, trước là Hình 4); D13 thêm MANUAL_TEST_GPIO, D13/D14 gọi `encodeBody` từng command + `frameDeviceHw`, D14 thay ca "MsgID dự trữ" và `isDeviceReadTag` bằng kiểm hằng; D15 giữ; §6 grep; §8; G16 mới. Byte trên dây và byte phần cứng **không đổi**. Không chạm kiến trúc mức hệ thống (§4.9 cuối) |
| 1.4 | 2026-12-19 | Dũng, theo hai chốt của Lang 19/12/2026 ("mỗi lệnh một command riêng, tách luôn các lớp bản tin nhé"): (1) G16 **đã chốt (a)**: 8 lệnh không VALUE mỗi lệnh một command riêng (§4.8, §9.1, §10); (2) **tách lớp bản tin**: mỗi lớp một cặp file tên bằng tên lớp (11 cặp), phần chung `DeviceEmptyRequest.h`, `DeviceStatusReply.h`, `GpioTiming.{h,cpp}` (`GpioEntry` trong `ReadGpioReply.h`); giữ `DeviceRequest`, `DeviceReply`, `DeviceMsgIds.h`, `DeviceMsgCodec.h`, `DeviceMsgFactory` (một bảng); `DeviceRequests.h`/`DeviceReplies.h` thành header gom, bỏ `DeviceRequests.cpp`/`DeviceReplies.cpp` (chưa commit). Sửa: bảng đầu, Hình 1, C13, §4.4.5, §4.4.6, §4.4.9 (mới: quy tắc file, kiểm §3.4), mẫu include §4.8, §4.9 điểm 3, §4.10 (lệnh mới = file bản tin + cặp file command + một dòng factory/id + một dòng đăng ký), Hình 4, §6 (biến `MSGF`, grep 1.4), §8.1, §8.2, §8.3. Không đổi tên lớp, chữ ký, hành vi, byte; test D1–D15 không đổi. Không chạm kiến trúc mức hệ thống |

## Duyệt

**Dũng (tech lead), 19/12/2026 — kết luận: Đạt có sửa** (đã sửa thẳng vào bản 1.1; không còn điểm Cao/TB mở trong phạm vi bước 2).

| # | Điểm (bản 1.0) | Mức | Xử lý ở 1.1 |
|---|---|---|---|
| R1 | `SET_GPIO`/`READ_GPIO` mang `word(4)` trái chốt mới của Lang (QĐ-034) | TB | Sửa: bốn trường rời, `GpioTiming` dùng chung, Hình 2, D1/D2/D5/D7/D9/D11 |
| R2 | Grep §6 "no bit-level helper" bắt tên `pOn`, `tOn`, …: nay là tên trường hợp lệ, grep sẽ báo sai | TB | Sửa: grep dịch bit (`<<`, `>>`) trên file lớp bản tin; grep "word" chỉ phía client |
| R3 | Commit 1 "kèm hai lớp nhỏ đủ cho ca" D2–D4: phải tách hunk/lớp sang commit trước, dễ commit không build | Thấp | Sửa: gộp commit 1 và 2 |
| R4 | `ReadGpioReply::readData` `push_back` vào `mEntries` không xóa trước: `decode` lần hai trên cùng object giữ mục cũ | Thấp | Sửa: `DeviceReply::decode` gọi `clearData()` trước khi đọc; D5 (i) |
| R5 | G7 giả định server trả `STATUS 2` khi sai độ dài, nhưng router bỏ gói ở `decode` trước handler (`MessageRouter.cpp:282-285`) | Thấp | Đổi G7: không trả lời, client hết timeout |
| R6 | D12 "gửi thô UDP" chưa nói bằng gì (router không có đường byte thô) | Thấp | Sửa: socket UDP POSIX riêng trong test |
| R7 | Code nền ghi `7618d36` + cây làm việc; bước 1 đã commit `1d4a453` | Thấp | Sửa bảng đầu; trích dẫn B1–B12 đã đối chiếu lại: khớp |
| R8 | "Thiết bị giả lập" gọi sai vai theo ranh giới QĐ-034 | Thấp | Sửa: "server giả lập", Hình 1b |
| R9 | §2.2 "nhỏ hơn 520 byte" | Thấp | Sửa: tối đa 716 |

Đã kiểm: API `IIPBaseMessage::decode(uint8_t[], uint16_t)` / `encode(...) const` (`IMessage.h:96-100`) cho phép `final`; `MessageFactory` trả `unique_ptr<IMessage>` (`MessageRouter.h:51`) khớp `makeDeviceMessage`; `registerCommand<T>` giao request ở `onStart` (`MessageRouter.h:77-88`); `Context::sendRequest/sendReply` nhận `unique_ptr<IIPBaseMessage>`; layering §6 đúng chiều hiện có; `kMaxMsgSize` 2048 ≥ 716; cổng 39081–39084 chưa dùng. Hình mermaid: Hình 1 (thành phần), 1b (ranh giới), 3 và 4 (luồng) — đủ §3.6.

**Sẵn sàng cho Vân viết test và Long code** theo bản 1.1, với các [GIẢ ĐỊNH] G10–G15 làm như khuyến nghị (đổi sau chỉ chạm phía server và bảng rà C14). D10 không chặn bước 2.

**Dũng, 19/12/2026 — bản 1.3** (theo review code của Lang): thiết kế lại phía server §4.8–§4.10 thành mỗi lệnh một command, tự chứa phép đóng thân; phần chung nhỏ `DeviceResponderBase`. Đã kiểm: `registerCommand<T>` chỉ cần `T(Peer)` (`MessageRouter.h:79-88`) nên mỗi command khai `kRequestId` và truyền cho lớp chung qua hàm dựng; byte D13–D15 giữ nguyên; không chạm §3.4. **Sẵn sàng cho Vân viết lại D13–D14 và Long code** theo 1.3, G16 làm theo (a).

**Dũng, 19/12/2026 — bản 1.4** (hai chốt của Lang): G16 đã chốt (a). Tách lớp bản tin theo quy tắc §4.4.9. Đã kiểm trên cây làm việc: `readGpioTiming`/`writeGpioTiming` đang là hàm không inline trong `DeviceRequests.cpp` nên `GpioTiming` cần `.cpp`; `GpioEntry` chỉ `ReadGpioReply` dùng (`DeviceReplies.h:19`, `DeviceReplies.cpp`); `platform/message/Makefile` và `tests/Makefile` gom bằng wildcard (B9) nên không sửa build; command và test đang include `DeviceRequests.h`/`DeviceReplies.h` vẫn biên dịch nhờ header gom. Không chạm §3.4. **Sẵn sàng cho Long tách code** theo 1.4; test không cần sửa.
