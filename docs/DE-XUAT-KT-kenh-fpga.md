# Đề xuất kiến trúc hệ thống: kênh server xuống FPGA chở dạng phần cứng (sửa bước 3a, 3b)

| | |
|---|---|
| Mã | KT-20261231-01 |
| Người viết | Dũng |
| Ngày | 31/12/2026 |
| Liên quan | QĐ-114 (Lang chốt Q-006: `TAG + VALUE + 0D 0A` trong khung GFP). Sửa bước 3a, 3b của `docs/DE-XUAT-KT-ban-tin-thiet-bi.md` (gọi tắt "đề xuất gốc", QĐ-032). Code nền `b587e1b` |
| Trạng thái | Bản 2.1: đã qua phản biện chéo (Thảo đạt, Tú đạt; mục 7). **Lang duyệt làm khung (bước 3a) 31/12/2026, QĐ-115**; từng lệnh và bước 3b bàn với đội FPGA sau (mục 8) |

Quy ước: **[CẦN XÁC NHẬN]** là sự thật phải hỏi, tài liệu này không giả định. **[GIẢ ĐỊNH]** là lựa chọn thiết kế của Dũng, Lang sửa được.

**Tóm tắt.** Mỗi lúc chỉ một lệnh nằm ở FPGA; đang bận thì lệnh khác nhận FAIL ngay. Server giữ TID của lệnh đang chạy và gắn lại vào trả lời, nên dùng lại nguyên `sendRequest`, `TidTable` và timer của worker. Không thêm luồng, hàng đợi hay biến toàn cục. Bỏ phần chia/ghép mảnh của bước 3b cũ, vì mảnh không còn mang TID và SEQ.

## 1. Bối cảnh

### 1.1 Hiện trạng trên code

| Đã có | Chỗ |
|---|---|
| Header 14 byte; router đóng dấu và kiểm Length (bước 1) | `platform/message/IMessage.h:82-112`, `messaging/MessageRouter.cpp:420, 456` |
| 15 cặp bản tin `0x11xx/0x21xx` trường rời, mỗi lệnh một command phía server (bước 2) | `messaging/DeviceMessages.cpp:30-53` |
| Bộ đóng `TAG + VALUE + 0D 0A`; VALUE tối đa 12 byte, cả bản tin tối đa 15 byte | `command/DeviceResponderBase.cpp:13-22`, `DeviceResponderBase.h:13-15` |
| Mỗi lệnh tự đóng VALUE phần cứng (ví dụ word GPIO 32 bit) | `command/SetGpioResponderCommand.cpp:9-21` |
| **Trả lời giả**: server in hex, không gửi đi đâu; lệnh ghi luôn trả OK, lệnh đọc luôn trả FAIL | `command/DeviceResponderBase.cpp:100-105` |
| Reply chỉ tra theo TID, **không** kiểm kênh | `messaging/MessageRouter.cpp:488-490`, `worker/TidTable.h:19-22` |
| Hạn chờ phía client 1 s / 5 s / 15 s, còn ghi là giả định | `command/DeviceCommandTypes.h:27-31`, dùng ở `api/ApiDevice.cpp` |

Chưa có: đường gửi xuống FPGA, phần đọc trả lời của thiết bị, và mọi thứ của bước 3a/3b (`IFrameEndpoint`, `FrameChannel`, `FrameAssembler`, `FrameSplitter`).

### 1.2 Hình 1 — Hiện trạng

```mermaid
flowchart TB
  cli["Client: bản tin 0x11xx trường rời"]
  subgraph srv["Server"]
    rt["messaging: MessageRouter"]
    cmd["command: 15 responder, đóng TAG + VALUE + 0D 0A rồi in hex"]
    ep["transport: UdpEndpoint, FifoEndpoint"]
  end
  hw["FPGA (RFU)"]
  cli -->|"UDP"| ep
  ep --> rt
  rt -->|"registerCommand"| cmd
  cmd -->|"reply giả: ghi OK, đọc FAIL"| rt
  cmd -.->|"chưa có đường nối"| hw
```

### 1.3 Điều tài liệu thiết bị nói

Nguồn: `docs/UART_COMMANDS.doc` và `docs/Aurora_subsystem_v0.4.docx` §4.3. Đây là lời tài liệu, chưa phải xác nhận của bên FPGA.

- **Trả lời bằng chữ** (`SET_GPIO_TAG OK`), không có TAG nhị phân, không có TID. Lệnh chạy lần lượt, mỗi lệnh trả lời riêng.
- `READ_GPIO` in từng dòng, cách nhau 300 ms. Đủ 100 dòng là khoảng 30 s và khoảng 4,6 KB: vượt hạn 5 s đang dùng và vượt trần 2048 byte một bản tin.
- `READ_S25FL064L_ID` trả dòng OK **trước**, dữ liệu sau. `READ_MAX2871_DIE_ID` không có dòng OK/FAIL.
- Khung GFP theo Aurora: tối đa **1200 byte** (QĐ-032 ghi 2048); phần dữ liệu là `TAG, LENGTH, VALUE`, khác dạng vừa chốt; TAG dùng 3 bit cao làm loại khung (ví dụ ACK = 110), nên TAG trả lời có thể khác TAG gửi. **Nếu bên FPGA chỉ nhận `TAG, LENGTH, VALUE` thì phải quay lại Lang**, vì đó là đổi QĐ-114.
- VALUE có thể chứa `0D 0A`. `SET_GPIO` index 5 với word `0x800D0A09` hợp lệ và ra `01 05 80 0D 0A 09 0D 0A`. Nếu FPGA cắt bản tin theo `0D 0A`, phần sau thành `09 0D 0A`, tức `RESET_SYSTEM`. [CẦN XÁC NHẬN: FPGA lấy VALUE theo TAG và độ dài khung, hay dò `0D 0A`]

### 1.4 Hình 2 — Hình đích theo layer

```mermaid
flowchart TB
  cli["Client"]
  subgraph L4["command"]
    rsp["15 responder (sửa): đóng VALUE, đổi trả lời thiết bị thành 0x21xx"]
  end
  subgraph L3["worker (gần như giữ nguyên)"]
    wk["Context::sendRequest, TxLedger, timer ReplyTimeout, TidTable có thêm kênh gửi"]
  end
  subgraph L2["messaging"]
    rt["MessageRouter: định tuyến, reply phải về đúng kênh"]
    dl["DeviceLink (mới, bọc endpoint FPGA): giữ một lệnh đang chờ, bỏ và gắn lại header 14 byte"]
  end
  subgraph L1["transport"]
    udp["UdpEndpoint"]
    ge["Endpoint FPGA (mới, IEndpoint): khung GFP hoặc gọi driver"]
  end
  subgraph dt["message"]
    hm["DeviceHwMsg (mới): VALUE là nguyên bản tin phần cứng"]
  end
  hw["FPGA (RFU)"]
  cli <-->|"0x11xx / 0x21xx, header 14 byte"| udp
  udp <--> rt
  rt <--> rsp
  rsp -->|"sendRequest(DeviceHwMsg)"| wk
  wk --> rt
  rt <-->|"openEndpoint có sẵn"| dl
  dl <-->|"TAG + VALUE + 0D 0A"| ge
  ge <-->|"khung GFP"| hw
  rsp --> hm
```

| Layer | Làm | Không làm |
|---|---|---|
| `command` | Đóng VALUE và đọc **phần giữa** của trả lời theo từng lệnh; quyết STATUS trả client; giữ bảng hạn chờ theo lệnh | Không biết GFP, không giữ lệnh của command khác |
| `worker` | TID, timer, đúng một kết quả (như hôm nay) | Không biết FPGA |
| `messaging` | Mỗi lúc một lệnh; gắn lại TID; kiểm **TAG, đuôi `0D 0A`, độ dài** của trả lời, và VALUE chép lại nếu có (b+, mục 3.1) | Không hiểu VALUE, không quyết STATUS, không tự có luật theo lệnh: bảng TAG → hạn chờ được **truyền vào** lúc tạo |
| `transport` | Đưa byte tới FPGA, khung GFP, bỏ khung hỏng | Không biết TAG, TID, bản tin |

`DeviceLink` làm `messaging` có thêm một trạng thái: "lệnh nào đang chờ FPGA". Đây là trạng thái ghép của giao thức, không phải nghiệp vụ, nhưng **Lang duyệt cùng đề xuất này**, vì QĐ-066 ghi `messaging` không giữ trạng thái nghiệp vụ.

Header 14 byte trên đoạn `command` tới `DeviceLink` chỉ nằm **trong bộ nhớ server**. Xuống FPGA vẫn đúng dạng Lang chốt.

### 1.5 Hình 3 — Luồng chính

**T** là hạn chờ FPGA trả lời. **Q** là thời gian giữ chỗ thêm sau khi quá T.

```mermaid
sequenceDiagram
  participant C as Client
  participant R as Responder (worker)
  participant L as TxLedger, TidTable
  participant D as DeviceLink
  participant F as FPGA
  C->>R: 0x1101 SET_GPIO, TID của client
  R->>R: encodeValue, frameDeviceHw (có sẵn)
  R->>L: sendRequest(DeviceHwMsg, hạn T)
  L->>D: sendTo, TID nội bộ
  alt đang rảnh
    D->>D: ghi lệnh đang chờ, nhả khóa
    D->>F: khung GFP chứa TAG + VALUE + 0D 0A
    alt FPGA trả lời trong hạn T
      F-->>D: khung trả lời
      D->>L: gắn lại TID, vào MessageRouter::onReceive
      L-->>R: onMessage
      R-->>C: 0x2101 STATUS
    else quá T, hoặc gửi lỗi giữa chừng
      L-->>R: onReplyTimeout
      Note over R,C: không trả lời, client nhận Timeout
      Note over D: giữ chỗ thêm Q để nuốt trả lời trễ
    end
  else đang bận
    D-->>L: từ chối, chưa byte nào ra
    L-->>R: sendRequest trả 0
    R-->>C: FAIL ngay, gửi lại được
  end
```

## 2. Vì sao đây là thay đổi kiến trúc mức hệ thống

- [ ] Ranh giới module/lớp: không đổi chiều phụ thuộc nào.
- [x] Mô hình luồng: **bỏ** thread nhận và hàng đợi riêng mà QĐ-032 đã duyệt (mục 3.4).
- [ ] Mô hình tiến trình: không đổi.
- [x] Transport/messaging: thêm kênh FPGA; `messaging` giữ trạng thái "một lệnh đang chờ"; reply phải về đúng kênh.
- [x] Định dạng trên dây: đoạn server xuống FPGA không còn là bản tin 14 byte.
- [x] Thành phần: thêm `DeviceLink` và endpoint FPGA; bỏ bốn lớp đã dự kiến.
- [ ] Cấu trúc build: không đổi (Makefile gom `*.cpp`).
- [x] Quyết định đã ghi: QĐ-032 và các câu ở mục 5.2.

Cũng chạm **G5**: từ bước này, một gói UDP điều khiển được phần cứng thật (mục 5.3).

## 3. Các phương án

### 3.1 Ghép trả lời với request khi không có TID

| Phương án | Ưu | Nhược / rủi ro |
|---|---|---|
| (a) Giữ nguyên: in hex, trả lời giả | Không tốn công | Không điều khiển được thiết bị |
| **(b) Mỗi lúc một lệnh, kiểm TAG của trả lời (khuyến nghị)** | Không ghép nhầm giữa hai lệnh đang chạy. Theo UART doc, thiết bị vốn chạy lần lượt | Lệnh chậm (ghi flash) chặn lệnh khác; còn rủi ro trả lời trễ, xem dưới |
| **(b+) Như (b), và FPGA chép lại VALUE của request vào trả lời (khuyến nghị nếu FPGA làm được)** | Phân biệt được hai lệnh ghi cùng TAG khác VALUE. Không trái QĐ-114, vì QĐ này chỉ chốt chiều xuống | Lệnh không có VALUE (đọc, `SAVE_GPIO`) vẫn không phân biệt được; FPGA phải sửa |
| (c) Gửi nhiều lệnh, ghép theo TAG | Lệnh nhanh không phải chờ lệnh chậm | Hai `SET_GPIO` cùng TAG không phân biệt được |
| (d) Gửi nhiều lệnh, ghép theo thứ tự | Không cần TAG | Mất một trả lời là lệch toàn bộ phía sau |

**Rủi ro trả lời trễ.** Trả lời tới sau T nhưng trong Q mang TID cũ nên bị bỏ đúng cách. Tới sau T + Q thì bị tính cho lệnh đang chờ nếu cùng TAG. Lỗi này **có thể lặp lại**: T = Q = 1 s mà FPGA luôn trả sau 2,5 s, client gửi `SET_GPIO` liên tục, thì cứ cách một lệnh lại nhận OK của lệnh trước.

- Điều kiện để không xảy ra: **T + Q không nhỏ hơn độ trễ xấu nhất của FPGA**. Số này bên FPGA phải xác nhận; trước đó T và Q chỉ là số tạm (Q = 1 s [GIẢ ĐỊNH]).
- Với (b+), `DeviceLink` so từng byte VALUE chép lại với bản tin đã gửi, không cần hiểu nội dung. Lệch thì bỏ, đếm và vẫn giữ chỗ chờ tiếp, như khi sai TAG. Chỉ áp dụng nếu FPGA làm được; ca test đưa vào LLD 3a.
- (b+) chặn thêm phần lớn lệnh ghi. Kênh đếm và log mỗi lần quá hạn để thấy khi điều kiện trên bị vi phạm.

### 3.2 Khi kênh đang bận

| Phương án | Ưu | Nhược |
|---|---|---|
| **(a) FAIL ngay (khuyến nghị)** | Gọn nhất: không chờ, không giới hạn số lệnh chờ, không biến đếm, không lo lượt | Hai client dùng cùng lúc sẽ thấy FAIL và phải gửi lại |
| (b) Chờ tối đa W = 1 s rồi FAIL | Che được va chạm ngắn giữa hai client | Vẫn FAIL khi lệnh trước là `SAVE_GPIO` (5 s) hay `RESET_SYSTEM` (15 s). Phải thêm giới hạn 32 lệnh chờ, biến đếm và luật chia lượt để lệnh chờ không bị lệnh mới vượt |
| (c) Hàng đợi có giới hạn trong kênh | Giữ thứ tự | Cần timer hoặc luồng riêng để đẩy lệnh kế tiếp |

Bản 1 khuyến nghị (b). Sau phản biện đổi sang (a): W = 1 s không giúp ở đúng những lệnh hay gây bận, mà kéo theo ba vấn đề Tú nêu (F4, F5, F13).

**FAIL khi bận nghĩa là lệnh chưa được gửi và gửi lại được.** Client thấy cùng mã với "thiết bị từ chối"; log của server ghi rõ lý do. Không thêm mã STATUS mới (mục 3.3).

### 3.3 Hạn chờ và lỗi

Luật phải giữ: **hạn của client ≥ T + 1 s dự phòng**. Hôm nay chỉ có một bộ số cho cả hai phía. Nay bảng T theo lệnh đặt một chỗ ở `DeviceCommandTypes.h`; hạn của client suy ra từ đó.

| Nhóm lệnh | T: chờ FPGA | Client chờ |
|---|---|---|
| Lệnh thường | 1 s [CẦN XÁC NHẬN] | 2 s |
| `SAVE_GPIO`, `CLEAR_GPIO`, `READ_GPIO` | 5 s [CẦN XÁC NHẬN]; trả bằng chữ thì `READ_GPIO` cần khoảng 30 s | 6 s |
| `RESET_SYSTEM` | 15 s [CẦN XÁC NHẬN] | 16 s |

| Tình huống | Client nhận | Vì sao |
|---|---|---|
| Sai miền, đang bận, kênh thiết bị tắt | FAIL | Chắc chắn chưa byte nào ra |
| FPGA trả FAIL / sai định dạng | FAIL / BAD_FORMAT (STATUS 1 / 2) | Thiết bị từ chối |
| **Đã bắt đầu gửi mà lỗi** | Timeout | Có thể byte đã ra; kênh giữ chỗ, **không gửi lại** |
| FPGA không trả lời trong T | Timeout (server không trả lời) | Không biết lệnh đã chạy hay chưa. Cùng cách với `FwUpdateOpenCommand` |
| Khung hỏng, sai TAG, sai đuôi, sai độ dài, VALUE chép lại bị lệch | Timeout | Bỏ và đếm, vẫn chờ tới hết T |

- **Hợp đồng gửi của `DeviceLink`:** chỉ báo lỗi (`< 0`) khi chắc chắn chưa byte nào ra. Đã gọi endpoint FPGA thì luôn báo đã gửi, kể cả khi endpoint lỗi. Server không bao giờ tự gửi lại một lệnh.
- **Không thêm mã "thiết bị không trả lời":** client bản cũ coi STATUS lạ là bản tin hỏng (`DeviceReply::isKnownStatus`), và Timeout đã nói đúng ý "không biết kết quả".
- **Timeout ở `cmdline`:** hôm nay chỉ vài lệnh in "may already have run" (`cmdline/cmd_gpio.cpp:14`). Bước 3a gọi `printMayHaveRun` có sẵn cho **mọi lệnh ghi**.
- **Hệ quả của "mỗi lúc một lệnh":** trong lúc ghi flash (tới 5 s) hoặc reset, mọi lệnh khác nhận FAIL. FPGA tắt hẳn thì client thấy Timeout, xen với FAIL khi gửi dồn.
- Độ dài trả lời lấy từ khung GFP; **không dò `0D 0A`** để cắt bản tin.
- Sau `RESET_SYSTEM`, link rớt tới khi nạp xong. [CẦN XÁC NHẬN: bao lâu.] Có số thì kênh giữ chỗ suốt khoảng đó.

### 3.4 Đường nhận từ FPGA

| Phương án | Ưu | Nhược |
|---|---|---|
| (a) Như QĐ-032: `IFrameEndpoint`, thread nhận riêng, hàng đợi | Driver tách hẳn khỏi platform | Thêm một luồng, một hàng đợi, một interface |
| **(b) `IEndpoint` có sẵn, không thêm luồng (khuyến nghị)** | Dùng lại interface và `RxThread`; đúng QĐ-110 | Nếu driver gọi callback, phần nhận chạy trên thread của driver |

QĐ-032 cần luồng riêng vì heartbeat trả lời ngay trên thread nhận, tức gọi ngược vào driver. Kênh mới không nhận request nào: đường nhận chỉ tra `TidTable` rồi đưa vào hàng đợi của worker. Nếu kênh là file mô tả (fd) thì endpoint dùng `RxThread` như UDP và FIFO, vẫn một thread nhận mỗi endpoint như hôm nay.

**Điều kiện để (b) đúng**, bên FPGA phải xác nhận **trước bước 3a**:
1. Callback không chạy trong ngữ cảnh cấm khóa hoặc cấm cấp phát. Không đạt thì quay lại (a).
2. Hủy đăng ký xong thì callback không chạy nữa (hợp đồng `IEndpoint.h:21-24`).
3. Lời gọi gửi không chặn worker. Không đạt thì **(a) cũng không cứu được**, vì (a) chỉ tách đường nhận; khi đó phải sửa đề xuất và trình lại Lang.

**Luật khóa của `DeviceLink`:** ghi lệnh đang chờ trước, nhả khóa, rồi mới gọi gửi hoặc `onReceive`; chỉ xóa lệnh đang chờ nếu TID vẫn là của mình. Chi tiết và cách trả lại cờ `tOnReceiveThread` đưa vào LLD 3a.

### 3.5 Ngoài phạm vi: những thứ bị bỏ so với QĐ-032

- **Chia/ghép mảnh.** Request tối đa 15 byte. Mảnh không còn MsgID, TID, SEQ nên không phát hiện được mất mảnh. Trả lời nhị phân dài nhất (`READ_GPIO`, 100 mục × 5 byte) khoảng 505 byte, vừa một khung. Khung khác SINGLE thì bỏ và đếm. Điều này chỉ đúng khi trả lời là nhị phân.
- **Heartbeat với FPGA** và **tin FPGA tự gửi** (dải `0x31xx` của đề xuất gốc): bị bỏ và đếm. Tài liệu Aurora nói bus này còn mang status và monitoring, nên nếu cần giám sát thiết bị thì phải có đề xuất riêng sau.

## 4. Khuyến nghị

3.1 (b), thêm (b+) nếu FPGA làm được; 3.2 (a); 3.4 (b); bỏ các mục ở 3.5. Lý do chính: dùng lại nguyên cơ chế request/reply đang chạy, chỉ thêm một chỗ gắn lại TID.

**Kế thừa và thêm mới (QĐ-110).**

| Dùng lại | Cho việc |
|---|---|
| `frameDeviceHw`, `encodeValue` của từng lệnh, `isValid` | Đóng bản tin phần cứng, không sửa |
| `Context::sendRequest`, `onMessage`, `onReplyTimeout` | Gửi, chờ, hết hạn |
| `TidTable`, `TxLedger`, `MessageRouter::onReceive` | Ghép trả lời, đúng một kết quả |
| `MessageRouter::openEndpoint`, `EndpointChannel`, `Close()` | Đăng ký trước khi mở, gỡ khi lỗi, đóng: không sửa |
| `IEndpoint`, `RxThread` | Giao diện của `DeviceLink` và endpoint FPGA |
| `FifoPeer` và `kind()` = "fifo" | Địa chỉ FPGA. Đây là **mượn tên**: FPGA không phải FIFO tên. Đổi lấy việc không thêm loại peer |
| `registerHandler` + `createFromRequest<T>(req, from, args...)` | Đưa peer FPGA vào responder. Thay cho `registerCommand<T>`, vì hàm này không truyền tham số (`MessageRouter.h:98-109`); 15 hàm tạo đổi theo |
| `printMayHaveRun`, `[section]` ini, `allow_network` như `[fwupdate]` | Cảnh báo, cấu hình |

| Thêm mới | Vì sao không dùng được cái có sẵn |
|---|---|
| `DeviceLink` (một `IEndpoint` bọc endpoint FPGA) | Không lớp nào giữ TID thay cho đầu kia. Đặt ở `messaging` vì phải biết header 14 byte |
| `DeviceHwMsg`, MsgID nội bộ `0x1501/0x2501` | Factory của `0x21xx` đòi đúng khuôn STATUS + trường rời, không đọc được trả lời thô |
| Endpoint FPGA (bước 3b) | UDP và FIFO tên không có khung GFP |
| Hàm mở trả lời của từng lệnh đọc | Chưa có chiều đọc |
| Trường kênh trong `TidTable` | Luật "reply đúng kênh" (QĐ-032) chưa được code |

## 5. Ảnh hưởng

### 5.1 Code, cấu hình, tương thích

- Sửa: `command/DeviceResponderBase.*`, 15 responder, `DeviceCommandTypes.h`, `messaging/MessageRouter.*`, `DeviceMessages.*`, `worker/TidTable.*`, `TxLedger.cpp`, `server/server.cpp`, `server.ini`, `cmdline`.
- Bản tin client với server và chữ ký API C **không đổi**. Client phải build lại để có hạn chờ mới.
- Mục `[device]` của server:

| Cấu hình | Lệnh thiết bị | Ghi chú |
|---|---|---|
| Thiếu mục, hoặc tắt (mặc định) | **FAIL**, không byte nào xuống | Đổi hành vi: hôm nay lệnh ghi trả OK giả |
| `simulate = true` | Như hôm nay: in hex, ghi OK, đọc FAIL | Chỉ để demo và test; WARN lúc khởi động; không bật cùng `enabled` |
| `enabled = true` | Xuống FPGA thật | Mở kênh lỗi thì log ERROR, lệnh thiết bị FAIL, **server vẫn chạy** để còn nâng cấp firmware |

Test và kịch bản `tests/cmdline_run.sh` đang dựa vào OK giả phải bật `simulate`.

### 5.2 Câu phải sửa sau khi Lang duyệt

| Tài liệu | Chỗ | Đổi thành |
|---|---|---|
| Đề xuất gốc 1.1 | Điểm 1 | Khuôn 14 byte chỉ giữa client và server |
| | Điểm 2, 3, 4, 6 | Khung GFP chở `TAG + VALUE + 0D 0A`; chỉ SINGLE; trần khung theo FPGA; không đưa header lên platform |
| | Điểm 8, 10 | Bỏ thread và hàng đợi riêng; bỏ hạn ghép 3 s, trần 16 KB |
| | Điểm 9 | Giữ; kiểm ở server |
| Đề xuất gốc, phần khác | Hình 2, 3; mục 3, 4.1 (quy tắc khung), 4.2, 4.3, 5.3; mục 6 dòng 3a, 3b; mục 7 câu 6, 11, 12, 13 | Ghi "thay bởi KT-20261231-01" |
| `ARCHITECTURE.md` | §3 | Thêm kênh FPGA; `messaging` giữ "một lệnh đang chờ" |
| | §4.3 và rủi ro F17 ở §4.11 | Reply sai kênh bị bỏ; giả nguồn trên cùng kênh vẫn còn |
| | §4.5 | SEQ không còn "dành cho phân mảnh"; thêm `0x15xx/0x25xx` nội bộ; thêm mục kênh FPGA |
| `DESIGN-worker-event.md` | §4.6 và câu "reply không kiểm tra peer" | Reply phải về đúng kênh |

### 5.3 Bảo mật (G5)

Hôm nay lệnh thiết bị vô hại vì không xuống phần cứng. Sau bước này:
- Server **không xác thực** client. `allowed_clients` chỉ lọc địa chỉ nguồn, mà địa chỉ UDP giả được: **một gói giả là đủ** để reset FPGA, xóa flash hoặc đổi điện áp DAC, không cần nhận trả lời.
- Chỉ nghe `127.0.0.1` thì mọi tiến trình trên board vẫn gửi được lệnh.
- Một client gửi dồn làm client khác luôn thấy bận, hoặc lặp `SAVE_GPIO` làm mòn flash.

Biện pháp: `[device]` mặc định tắt; nghe ngoài `127.0.0.1` phải có thêm `allow_network = true`; **log mỗi lệnh thật xuống phần cứng** (nguồn, TAG, kết quả), vì phần in hiện nay bỏ bớt dòng khi nhiều lệnh. Các biện pháp này không thay cho xác thực.

Trả lời từ FPGA vẫn là dữ liệu không tin cậy, kiểm trước khi chép. `0x1501` từ client bị bỏ vì không có handler; `0x2501` từ UDP bị chặn bởi luật đúng kênh. Trần độ dài trả lời, bọc ngoại lệ trên thread driver, và chỉ nhận gửi `0x1501`: đưa vào LLD 3a.

## 6. Kế hoạch chuyển đổi

| Bước | Nội dung | Cần có trước | Cỡ và mức |
|---|---|---|---|
| **3a. Đường lệnh** | Commit đầu: `TidTable` theo kênh (luật "reply đúng kênh" phải có trước khi mở kênh FPGA). Sau đó: `DeviceHwMsg`, `DeviceLink`, responder gửi thật và mở trả lời, `[device]`, cảnh báo ở `cmdline`. Test bằng `IEndpoint` giả | Lang duyệt; câu 4 (phần callback, gửi có chặn) và câu 5 | Khoảng 500–700 dòng, 15–20 ca; duyệt M4, làm như M3 |
| **3b. Nối thiết bị** | Endpoint FPGA thật, khung GFP nếu platform phải làm, chạy với board | Câu 4 (phần còn lại), 6, 7 | Khoảng 200–400 dòng, khoảng 10 ca; M3 |

**Lang duyệt hướng được ngay**, nhưng 3a chưa code cho tới khi bên FPGA trả lời câu 5 và phần callback, gửi có chặn của câu 4.

`[device]` tắt thì không byte nào xuống phần cứng, nên hệ thống chạy được giữa hai bước. Quay lui: `git revert` từng bước.

**Tiêu chí nghiệm thu** (Thảo đề xuất, Dũng chỉnh theo 3.2 (a)):

| # | Bước | Đạt khi |
|---|---|---|
| AC1 | 3a | 15 lệnh: endpoint giả nhận đúng từng byte `TAG + VALUE + 0D 0A`, không có header 14 byte; client nhận reply đúng TID |
| AC2 | 3a | Hai lệnh cùng lúc chỉ một lệnh xuống FPGA; lệnh kia FAIL và không byte nào được gửi |
| AC3 | 3a | Không trả lời trong T thì client nhận Timeout, không phải FAIL; trả lời trễ trong Q không vào lệnh sau; `cmdline` cảnh báo với mọi lệnh ghi |
| AC4 | 3a | Hạn client ≥ T + 1 s với cả 15 lệnh |
| AC5 | 3a | `[device]` tắt hoặc thiếu: FAIL, không byte nào xuống; `simulate = true`: trả lời giả, cũng không byte nào xuống phần cứng; thiếu `allow_network` thì không dùng được ngoài `127.0.0.1` |
| AC6 | 3a | Endpoint giả ghi xong rồi báo lỗi: đúng một lần gửi, client nhận Timeout |
| AC7 | 3b | 15 lệnh từ `cmdline` trên board khớp phần cứng, gồm mẫu `01 05 80 0D 0A 09 0D 0A` không gây reset (chạy tay) |

Ca test khác cho LLD 3a: endpoint giả gọi callback ngay trong lúc gửi; đóng kênh khi callback đang chạy; `0x2501` từ kênh UDP bị bỏ; sai TAG.

### Câu hỏi

**Lang quyết:**
1. **Khi FPGA đang bận:** FAIL ngay, hay chờ tối đa 1 s rồi FAIL? Khuyến nghị FAIL ngay. Cả hai đều có nghĩa "chưa gửi, gửi lại được".
2. **Bỏ bớt so với QĐ-032:** không luồng nhận riêng, không chia/ghép mảnh, không heartbeat và không nhận tin FPGA tự gửi, trần khung theo FPGA thay cho 2048? Khuyến nghị bỏ.
3. **An toàn và rủi ro chấp nhận:** (a) lệnh thiết bị mặc định tắt (trả FAIL), mở ra mạng cần `allow_network`, và chưa xác thực client, tức một gói UDP giả có thể reset hoặc xóa flash; (b) nếu FPGA trả lời trễ quá hạn chờ cộng 1 s, một lệnh có thể nhận nhầm OK của lệnh trước, và có thể lặp lại. Khuyến nghị chấp nhận (a) trên mạng riêng; chấp nhận (b) khi bên FPGA đã xác nhận độ trễ xấu nhất.

**Bên FPGA (nhờ Lang chuyển), tất cả là [CẦN XÁC NHẬN]:**
4. Kênh nối:
   - Nối bằng gì (file thiết bị, FIFO, UART, thư viện driver)?
   - Ai đóng SOF, checksum, CRC?
   - Khung tối đa 1200 hay 2048 byte?
   - Callback chạy trên thread nào? Hủy đăng ký xong có chắc nó dừng không?
   - Lời gọi gửi có chặn không?
5. Dạng bản tin:
   - Đọc được `TAG + VALUE + 0D 0A` không, hay cần `TAG, LENGTH, VALUE`?
   - Lấy VALUE theo TAG, hay dò `0D 0A`?
   - Trả lời nhị phân hay dòng chữ?
   - TAG trả lời có giống TAG gửi không?
   - Có chép lại VALUE của request vào trả lời được không?
   - Đội mong: `TAG + STATUS + VALUE của request + dữ liệu + 0D 0A`, trong một khung.
6. Mỗi loại lệnh mất tối đa bao lâu? Sau `RESET_SYSTEM` link rớt bao lâu?
7. Bao giờ có board hoặc mô phỏng để chạy 3b, ai xác nhận kết quả?

Đội tự quyết, không hỏi: Q, hạn client suy từ T, cách khóa, tên lớp.

## 7. Phản biện chéo (QĐ-113)

Vòng 1, 31/12/2026. Thảo (góc nghiệp vụ) và Tú (góc kỹ thuật) kết luận bản 1 **chưa đạt**, hướng chính (b) đúng. Đọc lại bản 2: **Thảo đạt, Tú đạt**; T1, F1, F2 đã đóng. Bốn điểm nhỏ của vòng đọc lại đã sửa ở bản 2.1.

| # | Mức | Điểm | Dũng trả lời |
|---|---|---|---|
| T1, F9 | Cao | Tắt `[device]` mà lệnh ghi vẫn báo OK giả | **Sửa** 5.1: tắt thì FAIL; giả chỉ khi `simulate = true` |
| T2 | TB | Bận và bị từ chối cùng mã; W = 1 s không giúp lệnh dài | **Sửa** 3.2: nêu cả hai lựa chọn, đổi khuyến nghị sang FAIL ngay; không thêm STATUS |
| T3 | TB | Mọi lệnh ghi cần cảnh báo khi Timeout | **Sửa** 3.3, AC3, bước 3a |
| T4 | TB | Bỏ heartbeat và tin tự gửi mà không nêu | **Sửa** 3.5, câu 2 |
| T5 | TB | Câu hỏi trộn ba loại | **Sửa** mục 6 theo khung của Thảo |
| T6 | Thấp | FPGA cần TLV thì quay lại Lang; 3 bit cao của TAG | **Sửa** 1.3 |
| T7 | TB | Thiếu tiêu chí nghiệm thu | **Sửa** mục 6. AC4 bỏ W vì FAIL ngay; thêm AC6 cho F1 |
| F1 | Cao | Không phân biệt bận với gửi lỗi, có thể gửi lặp lệnh | **Sửa** 3.3: hợp đồng gửi, không bao giờ tự gửi lại; AC6 |
| F2 | Cao | Ghép nhầm có thể kéo dài | **Sửa** 3.1: nêu kịch bản lặp, điều kiện T + Q, phương án (b+); đưa vào câu 3, 5, 6. Bản 1 nói phải đổi format đã chốt là sai |
| F3 | TB | Kênh không biết T | **Sửa** 1.4, 3.3: một bảng ở `command`, truyền vào lúc tạo |
| F4 | TB | W nhỏ hơn thời gian giữ chỗ | **Sửa**: bỏ W; hệ quả ghi ở 3.3 |
| F5, F13 | TB, Thấp | Đói lượt; biến đếm 32 | **Không còn** với FAIL ngay. Nếu Lang chọn chờ 1 s thì LLD 3a phải có vé theo thứ tự và để bộ đếm trong `DeviceLink` |
| F6 | TB | Luật khóa | **Sửa** 3.4; chi tiết đưa vào LLD 3a |
| F7 | TB | Lối lùi không cứu được gửi chặn | **Sửa** 3.4: ba điều kiện, phải có trước 3a |
| F8 | TB | Chưa dùng lại hết `openEndpoint` | **Sửa** 1.4, 4: `DeviceLink` là `IEndpoint`, bỏ `IChannel::close()`; ghi rõ mượn tên "fifo" |
| F10 | TB | `0D 0A` trong VALUE chiều xuống | **Sửa** 1.3, câu 5, AC7 |
| F11 | TB | Rủi ro G5 nêu chưa đủ | **Sửa** 5.3, câu 3; thêm log mỗi lệnh |
| F12 | TB | Kiểm trả lời chưa có chủ; thiếu STATUS 2 | **Sửa** 1.4, 3.3, câu 5 |
| F14 | Thấp | `registerCommand<T>` không truyền tham số | **Sửa** mục 4 |
| F15 | Thấp | Trần độ dài, ngoại lệ, chỉ nhận `0x1501` | **Ghi tài liệu** 5.3; đưa vào LLD 3a |
| F16 | Thấp | Mở kênh lỗi làm server không khởi động | **Sửa** 5.1: server vẫn chạy, lệnh thiết bị FAIL |
| Thêm | – | Trạng thái mới của `messaging`; thứ tự "reply đúng kênh"; STATUS "không trả lời" | **Sửa** 1.4, 2; bước 3a; 3.3 (nêu và lý do không chọn) |
| F17 (đọc lại) | TB | Chưa rõ ai so VALUE chép lại | **Sửa** 1.4, 3.1, 3.3: `DeviceLink` so từng byte |
| Thảo (đọc lại) | Thấp | Câu 3 (b) dùng ký hiệu; AC5 thiếu `simulate`; câu 4, 5 khó đọc | **Sửa** mục 6 |

**Điểm còn bất đồng:** không có.

## 8. Quyết định của Lang (PO)

**31/12/2026, QĐ-115.** Lang: "ban đầu chúng ta làm khung đã nhé, sau này từng lệnh cụ thể chúng ta sẽ thảo luận với đội fpga sau. Theo tôi được biết các lệnh chỉ là đơn giản ghi vào memory là trả về OK luôn".

- Duyệt hướng để làm **khung** (bước 3a) ngay, không chờ trả lời của bên FPGA. Câu "3a chưa code cho tới khi bên FPGA trả lời câu 5 và câu 4" ở mục 6 không còn hiệu lực.
- Dạng VALUE và dạng trả lời của từng lệnh, hạn chờ từng lệnh, kênh vật lý (bước 3b): bàn với đội FPGA sau. Khung để phần đóng và mở bản tin của từng lệnh ở một chỗ thay được.
- Câu 1, 2: Quân hiểu theo khuyến nghị (FAIL ngay; bỏ bớt) [GIẢ ĐỊNH của Quân]. Câu 3 (G5) chưa quyết, tách thành Q-104, phải chốt trước khi bật `enabled = true` với phần cứng thật.
