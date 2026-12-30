# Đề xuất kiến trúc hệ thống: bản tin điều khiển thiết bị (header 14 byte, kênh FPGA, chia/ghép mảnh)

| | |
|---|---|
| Mã | KT-20261218-01 |
| Người viết | Lan (thiết kế phần mềm). Dũng soát. |
| Ngày | 18/12/2026 |
| Liên quan | Buổi trao đổi Lang, 18/12/2026 (nội dung ở mục 1.1). Nguồn yêu cầu: `docs/UART_COMMANDS.doc` (bảng lệnh), `docs/Aurora_subsystem_v0.4.docx` §4.3 "The GFP Structure frame". Code nền `main` tại `7618d36`. Chưa có nhánh code (làm thẳng trên `main`, QĐ-030). |
| Trạng thái | **Đã duyệt** — Lang (PO), 19/12/2026, **QĐ-032** (Q-005): phương án (c)+(g)+(h), làm hai nấc theo (e). Bản 3: Dũng soát và sửa theo QĐ-032 (19/12/2026). Bản 3.1 (19/12/2026, Dũng): dọn các câu còn sót trái QĐ-032 ở mục 5.3, 5.5, 5.6, 6 (Length từng mảnh, bên ghép chỉ có trần 16 KB, hạn 3 s); không đổi phương án. Được viết LLD và code **đúng phương án này**, theo thứ tự bước ở mục 6; `ARCHITECTURE.md`/`DESIGN-*.md` sửa theo từng bước (mục 5.1). Các điểm đã thay đổi so với bản 2 (Tú đã review) ghi ở mục 9. |

Quy ước đánh dấu: **[ĐÃ CHỐT]** = Lang đã chốt 18/12/2026, không mở lại. **[ĐÃ CHỐT QĐ-032]** = Lang chốt khi duyệt đề xuất, 19/12/2026. **[GIẢ ĐỊNH]** = Quân hoặc Lan đề xuất, Lang chưa chốt rõ. **[CẦN XÁC NHẬN]** = sự thật phải hỏi bên FPGA, không giả định.

## 1. Bối cảnh

ccplatform cần điều khiển thiết bị FPGA (RFU) qua một kênh nối tiếp mới. Hôm nay có hai thứ chưa khớp nhau:

- **Phía platform**: bản tin nhị phân `IIPBaseMessage` có header **12 byte** (`MsgID u16 | Len u16 | TidSeq u32 | TidRnd u32`, big-endian; `platform/message/IMessage.h:11-22`, `docs/ARCHITECTURE.md` §4.5, `docs/DESIGN-worker-event.md` §4.6 dòng 292). `MessageRouter` nhận từ `IEndpoint` (UDP, FIFO tên), giải mã cả bản tin trong một lần, một gói = một bản tin, tối đa 1024 byte (`MessageRouter.h:38-39`, `IEndpoint.h:10`).
- **Phía thiết bị**: giao thức UART văn bản `TAG VALUES … 0D 0A`, không header, không độ dài, không checksum, tối đa 512 byte, trả lời bằng chữ (`docs/UART_COMMANDS.doc`); và khung GFP trong tài liệu Aurora: `SOF 0x4E | PACKET_LENGTH (2) | FRAME_TYPE | HEADER_CHECKSUM | DATA… | CRC-8` (§4.3).

Lang chốt hướng: thiết bị nói **cùng khuôn bản tin với platform** (payload chung), FPGA tự lo khung GFP và parse header; platform chỉ nhận một **callback** đã có payload và thông tin header. Bản tin của platform cũng thêm trường SEQ nên đổi header trên dây. Đó là đổi định dạng bản tin trên dây, thêm kiểu kênh và thêm cơ chế chia/ghép mảnh: thuộc kiến trúc mức hệ thống (G2a), nên có đề xuất này.

### 1.1 Nội dung đã chốt [ĐÃ CHỐT]

1. **Payload chung cho mọi transport**: `MsgID (2) | Length (2) | TID (8) | SEQ (2) | VALUE …`, big-endian. Giữ thứ tự `MsgID, Length, TID` như hôm nay; SEQ 2 byte **luôn có**, nằm ngay sau TID; khung SINGLE thì SEQ không được quan tâm (gửi 0, nhận bỏ qua). Header bản tin platform từ 12 thành **14 byte**, kể cả trên UDP (heartbeat, `SampleMsg`, app mẫu server/client đổi theo).
2. **Header theo transport**: UDP dùng header UDP (datagram chở thẳng payload). FIFO tới FPGA dùng 5 byte header GFP giữ nguyên để FPGA tự parse: `SOF 0x4E`, `PACKET_LENGTH` (2 byte, byte cao trước), `FRAME_TYPE` (1), `HEADER_CHECKSUM` (1); cuối khung có CRC-8 (`x^8+x^2+x+1`, khởi tạo `0x00`).
3. **FRAME_TYPE chỉ 4 giá trị**, cho biết phân mảnh: `0 SINGLE`, `1 FIRST`, `2 MIDDLE`, `3 LAST`. Mọi mảnh đều mang đủ `MsgID, Length, TID, SEQ` rồi mới tới đoạn VALUE.
4. **Kích thước khung tối đa mặc định 2 KB** (2048 byte), cấu hình được.
5. **MsgID tương ứng với lệnh**; không dùng TLV; VALUE cố định theo từng MsgID.
6. **Kênh FIFO sau này là một callback**: phía FPGA đã parse header rồi gọi lên platform, đưa payload kèm thông tin header (FRAME_TYPE, độ dài). Platform không tự dò SOF trên luồng byte.

Lang chốt thêm khi duyệt đề xuất (19/12/2026, QĐ-032) [ĐÃ CHỐT QĐ-032]:

7. **Length = số byte VALUE** của bản tin (hoặc của mảnh) đang nằm trên dây, **không tính 14 byte header**. Khi phân mảnh, **mỗi mảnh mang Length của chính nó** (số byte VALUE trong mảnh đó), không mang tổng cả bản tin. Lời Lang: "Length bằng số byte của VALUE tại bản tin nhận được"; "Length là của từng mảnh, đúng rồi".
8. **Kênh FPGA có thread nhận + hàng đợi có giới hạn của platform** (phương án (g)).
9. **Reply phải về đúng kênh đã gửi request**; sai kênh thì bỏ và đếm (G5).
10. **Hạn ghép mảnh mặc định 3 s** (thay 2 s). Các giả định khác giữ nguyên: MsgID `0x1100 + tag` / `0x2100 + tag`, STATUS 1 byte đầu reply, trần ghép 16 KB.
11. **Đội code cả hai đầu** (client và server trong repo, cùng bản build header 14 byte). Nguyên tắc: **encode bản tin trước khi gửi, nhận thì decode lại**; không có đường gửi byte thô bỏ qua `IIPBaseMessage`.

### 1.2 Hình 1 — Hiện trạng

```mermaid
flowchart TB
  subgraph app["Ứng dụng và command"]
    cmd["Command: ctx.sendRequest / sendReply"]
  end
  subgraph msging["platform/messaging"]
    router["MessageRouter: nhận một gói = một bản tin, giải mã header 12 byte, tra TidTable hoặc handler"]
  end
  subgraph msgmod["platform/message"]
    imsg["IIPBaseMessage / MsgHdr_t: 12 byte, kMsgHeaderSize = 12"]
  end
  subgraph trans["platform/transport"]
    udp["UdpEndpoint: datagram chở thẳng bản tin"]
    fifo["FifoEndpoint: khung tự định nghĩa u16 frameLen, u16 pathLen, path, payload"]
  end
  cmd --> router
  router --> imsg
  router --> udp
  router --> fifo
  udp -.->|"byte thô tối đa 1024"| router
  fifo -.->|"byte thô tối đa 1024"| router
  dev["Thiết bị FPGA: UART văn bản TAG VALUES CRLF, không header"]
  dev -.-|"chưa có đường nối"| trans
```

`MessageRouter::onReceive` kiểm `len <= 1024`, `len >= kMsgHeaderSize`, đọc MsgID ở byte 0..1 rồi `decode` cả gói (`MessageRouter.cpp:223-240`). Không có khái niệm "một bản tin gồm nhiều gói".

**Hiện trạng của trường Length** (đã kiểm trên code): router **không** đọc hay so `mLen` ở đường nhận (`MessageRouter.cpp:223-285`). `IIPBaseMessage::encode` chỉ `memcpy` header, không tự đặt Length (`IMessage.cpp:17-21`). `HeartbeatMsg` là bản tin duy nhất tự đặt (`setMsgLen(kMsgHeaderSize)`, `HeartbeatMsg.cpp:6`); `SampleMsg` không gọi `setMsgLen` nên Length = 0 trên dây; bản tin mới khởi tạo có `getMsgLen() == 0` (`message_test.cpp:57`). Nghĩa là hôm nay Length chỉ là thông tin, không ai kiểm.

### 1.3 Hình 2 — Hình đích: các lớp (khuyến nghị: phương án (c), mục 3)

```mermaid
flowchart TB
  subgraph app["Ứng dụng và command"]
    cmd["Command thiết bị: SetGpioCmd, ReadGpioCmd, ... theo MsgID 0x11xx"]
  end
  subgraph msging["platform/messaging"]
    router["MessageRouter: send đóng dấu Length = n - 14 và SEQ; onReceive kiểm len == 14 + Length; reply phải về đúng kênh"]
    asm["FrameAssembler (mới, thuộc FrameChannel): ghép FIRST-MIDDLE-LAST, tối đa 1 phần ghép mỗi kênh, kiểm len == 14 + Length từng mảnh, MsgID, TID, SEQ, trần 16 KB, số mảnh tối đa, hạn 3 s"]
    split["FrameSplitter (mới, hàm thuần): chia bản tin quá khung thành mảnh"]
    chan["FrameChannel (mới): IChannel cho kênh có FRAME_TYPE; khóa gửi theo kênh giữ suốt FIRST..LAST; ghép xong gọi lại MessageRouter::onReceive"]
  end
  subgraph msgmod["platform/message"]
    imsg["IIPBaseMessage / MsgHdr_t: 14 byte, thêm mSeq u16, getSeq / setSeq"]
  end
  subgraph trans["platform/transport"]
    udp["UdpEndpoint: không đổi"]
    fifo["FifoEndpoint: không đổi"]
    fe["IFrameEndpoint (mới): open(FrameRxCallback), sendFrame(FrameType, buf, len, addr)"]
    ad["Adapter của platform (mới, phương án g): thread nhận riêng + hàng đợi có giới hạn; callback driver chỉ copy khung vào hàng đợi"]
  end
  subgraph fpga["Phía FPGA hoặc driver (ngoài platform)"]
    drv["Driver: thêm hoặc bỏ SOF, PACKET_LENGTH, HEADER_CHECKSUM, CRC-8; parse header GFP"]
  end
  cmd --> router
  chan --> asm
  chan --> split
  router --> imsg
  router --> chan
  chan --> fe
  fe --- ad
  router --> udp
  router --> fifo
  drv -->|"callback: FRAME_TYPE, payload (chỉ copy rồi trả về)"| ad
  fe -->|"sendFrame (không gọi từ trong callback driver)"| drv
```

Quy tắc layering giữ nguyên: `transport` không include `message`, `command`, `worker`, `messaging` (`AGENTS.md` §3). `IFrameEndpoint` chỉ biết `FrameType` và byte; việc đọc TID/SEQ nằm ở `messaging`, nơi đã được include `message`.

### 1.4 Hình 3 — Luồng nhận có ghép mảnh

```mermaid
sequenceDiagram
  participant D as Driver FPGA
  participant FE as Adapter IFrameEndpoint (thread nhận + hàng đợi)
  participant C as FrameChannel
  participant A as FrameAssembler
  participant R as MessageRouter::onReceive
  participant T as TidTable
  participant W as Worker của command
  D->>FE: parse GFP xong, callback(FIRST, payload, from): chỉ copy vào hàng đợi rồi trả về
  FE->>C: (thread nhận của adapter) onFrame(FIRST, buf, len, from)
  C->>A: begin(mảnh): len == 14 + Length của mảnh, SEQ == 0, ghi hạn = bây giờ + 3 s
  D->>FE: callback(MIDDLE, payload)
  FE->>C: onFrame(MIDDLE)
  C->>A: append(mảnh): len == 14 + Length, MsgID và TID giống FIRST, SEQ == 1, tổng VALUE ≤ trần
  D->>FE: callback(LAST, payload)
  FE->>C: onFrame(LAST)
  C->>A: finish(mảnh): như append, SEQ == 2
  A-->>C: bản tin ghép: header của FIRST, Length đóng lại = tổng VALUE, SEQ = 0, rồi các VALUE nối nhau
  C->>R: onReceive(channel, bản tin ghép, from): một đường kiểm tra duy nhất (len == 14 + Length, MsgID, decode)
  R->>T: TidTable::find(TID): worker sở hữu và kênh đã gửi request
  T-->>R: worker sở hữu, kênh gửi
  R->>W: deliverReply(tid, msg, from) nếu from.channel == kênh gửi (sai kênh: bỏ, đếm)
  Note over A: len != 14 + Length, SEQ nhảy, MsgID hoặc TID đổi, quá trần, quá số mảnh, quá hạn 3 s: bỏ phần đang ghép, đếm thống kê
```

Khung SINGLE bỏ qua `FrameAssembler`: `FrameChannel` gọi thẳng `MessageRouter::onReceive` như hôm nay (SEQ không được dùng). Bản tin ghép xong cũng đi qua đúng `onReceive`, nên kiểm `len`, `Length`, MsgID, `decode` chỉ có một nơi (phương án (h), mục 3). Vì mỗi mảnh mang Length của chính nó, `FrameAssembler` **đóng lại Length** của bản tin ghép bằng tổng VALUE (và SEQ = 0) trước khi đưa vào `onReceive`, để bản tin ghép qua đúng kiểm `len == 14 + Length` như SINGLE (mục 4.1, "Bản tin sau khi ghép").

## 2. Vì sao đây là thay đổi kiến trúc mức hệ thống
- [ ] Ranh giới module/lớp hoặc phụ thuộc giữa các module `platform/*` (layering) — không đổi quy tắc; thêm lớp `FrameAssembler`/`FrameChannel` trong `messaging` và `IFrameEndpoint` trong `transport`, giữ đúng chiều phụ thuộc (phải chốt ở phương án (c)).
- [x] Mô hình luồng/đồng thời — **có chạm** (khuyến nghị phương án (g)): adapter của `IFrameEndpoint` có thread nhận riêng và hàng đợi có giới hạn do platform sở hữu; thêm khóa gửi theo kênh (`FrameChannel`) giữ suốt một bản tin nhiều mảnh; hợp đồng luồng của callback driver (mục 4.2). Không đổi worker/pool/timer.
- [ ] Mô hình tiến trình — không đổi.
- [x] Cơ chế transport/IPC/messaging — thêm kiểu kênh có FRAME_TYPE (callback do FPGA gọi), thêm chia/ghép mảnh ở `messaging`.
- [x] Định dạng bản tin trên dây và giao thức — header 12 → 14 byte, **không tương thích ngược**, kể cả UDP; thêm khung theo FRAME_TYPE; thêm dải MsgID lệnh thiết bị.
- [x] Thêm/bỏ/tách thành phần hoặc thư viện — thêm `FrameAssembler`, `FrameChannel`, `IFrameEndpoint`.
- [ ] Cấu trúc build — không đổi (Makefile của từng module gom `*.cpp`; kiểm lại khi viết LLD).
- [x] Quyết định thiết kế đã ghi trong `docs/ARCHITECTURE.md` / `docs/DESIGN-*.md` — `ARCHITECTURE.md` §3 (hình, dòng 57) và §4.5 (dòng 132, đoạn "Transport" dòng 140: header 12 byte, 1024 byte/gói), `DESIGN-worker-event.md` §4.6 dòng 292 (header 12 byte; "Reply **không** kiểm tra peer" — đổi theo QĐ-032 điểm 4), §4.7 dòng 303, 309-310 (gói ngắn hơn 12 / dài hơn 1024, khung FIFO payload ≤ 1024).
- [ ] Chưa chắc — (không áp dụng).

Cũng chạm **G2b** (API công khai không tương thích): `kMsgHeaderSize`, `MsgHdr_t`, `MessageRouter::kMaxMsgSize` đổi. Hai đầu UDP phải cùng bản build.

## 3. Các phương án

Phương án cho **chỗ đặt chia/ghép mảnh và dạng endpoint callback** (header 14 byte đã chốt, không nằm trong phương án).

| Phương án | Mô tả | Ưu | Nhược / rủi ro |
|---|---|---|---|
| (a) Giữ nguyên | Header 12 byte, không kênh FPGA, giữ UART văn bản. | Không đổi gì. | Không đáp ứng yêu cầu của Lang; không có đường nối tới FPGA. Chỉ để đối chiếu. |
| (b) Ghép trong `transport` | `FpgaEndpoint : IEndpoint` nhận từng mảnh từ driver, tự ghép rồi gọi `RxCallback` với bản tin đầy đủ. Muốn ghép phải biết TID và SEQ nên **coi 14 byte đầu là tiền tố mờ ở offset cố định** (MsgID 0..1, Length 2..3, TID 4..11, SEQ 12..13) và tự hard-code các offset đó. Router gần như không đổi. | Router không đổi; mọi thứ về kênh nằm một chỗ; `IEndpoint` dùng được nguyên. | `transport` biết cấu trúc bản tin (không include `message` nhưng trùng offset bằng hằng số riêng): hai chỗ cùng giữ định dạng, đổi header là phải sửa hai nơi và dễ lệch; vi phạm tinh thần layering. `RxCallback` không mang FRAME_TYPE nên không dùng lại được nếu sau này cần biết kiểu khung. Bản tin ghép lớn hơn `kMaxPayload` (1024) phải sửa transport. |
| (c) Ghép trong `messaging` (**khuyến nghị**) | `transport` thêm `IFrameEndpoint` (callback mang `FrameType`, payload, địa chỉ). `messaging` có `FrameAssembler` (ghép) và `FrameSplitter` (chia), đọc header bằng chính `IIPBaseMessage`/`MsgHdr_t`. `MessageRouter` thêm `openFrameEndpoint()` và `onFrame()`. `UdpEndpoint`, `FifoEndpoint`, `IEndpoint` không đổi. | Định dạng bản tin chỉ nằm ở `message`; `transport` chỉ biết `FrameType` và byte (đúng layering); nhiều kênh dùng chung; dễ test (hàm thuần, không cần thiết bị). | Thêm một interface và hai lớp mới; `MessageRouter.cpp` dài thêm (nên để ghép/chia ở file riêng). |
| (d) Ghép trong `message` (hàm thuần), router gọi | Như (c) nhưng đặt `FrameAssembler` trong `platform/message`. | Gần định dạng nhất. | `message` hiện chỉ có khung, không có trạng thái theo peer và thời gian; kéo trạng thái vào module "dữ liệu" làm mờ ranh giới. Không có lợi so với (c). |
| (g) Adapter có thread nhận + hàng đợi (**khuyến nghị, đi cùng (c)**) | Callback của driver chỉ copy khung (FRAME_TYPE, payload, from) vào hàng đợi có giới hạn do platform sở hữu rồi trả về; một thread nhận của adapter lấy khung ra và gọi `FrameChannel`/`onReceive`. Hàng đợi đầy thì bỏ khung và đếm. (Nhãn (f) không dùng, giữ nguyên nhãn theo review.) | Driver không bị chặn bởi xử lý platform; `sendFrame` được gọi từ thread của platform (heartbeat, worker), không từ trong callback driver, nên không gọi lồng vào driver (F3); một thread nhận nên `FrameAssembler` chỉ một thread chạm; hàng đợi cho giới hạn bộ nhớ rõ ràng. | Thêm thread và hàng đợi: **chạm "mô hình luồng"** (mục 2); khung có thể bị bỏ khi đầy. Nếu không chọn (g): `FrameAssembler` phải có `ILock`, driver phải gọi callback tuần tự (không đồng thời), và `sendFrame` phải gọi lồng được trong callback. |
| (h) Ghép xong gọi lại `MessageRouter::onReceive` (**khuyến nghị, đi cùng (c)**) | `FrameChannel` ghép xong thì đưa bản tin đầy đủ vào đúng `onReceive` hiện có (SINGLE cũng vậy). | Một đường kiểm tra duy nhất (len, Length, MsgID, decode, TidTable, thống kê); không nhân đôi logic. | `onReceive` nhận bản tin có thể tới 16 KB: kích thước `kMaxMsgSize` của đường nhận phải tách khỏi trần mỗi khung (LLD bước 1/3b). |
| (i) Ghép theo (peer, TID) cho phép xen kẽ | Nhiều phần ghép đồng thời, khóa bằng (peer, TID). | Nhiều worker gửi cùng lúc không cần khóa gửi. | Bộ nhớ tối đa nhân số phần ghép; bề mặt DoS lớn hơn; TID là dữ liệu không tin cậy; test khó hơn; FPGA phải hỗ trợ xen kẽ. **Loại**: chọn khóa gửi theo kênh và luật "một bản tin nhiều mảnh mỗi kênh mỗi chiều tại một thời điểm" (mục 4.3). |
| (e) (c) làm hai nấc | Nấc 1: `IFrameEndpoint` + chỉ nhận SINGLE (mảnh khác SINGLE bị bỏ và đếm). Nấc 2: thêm ghép/chia mảnh khi có bản tin vượt 2 KB. | Mọi lệnh trong `UART_COMMANDS.doc` đều ≤ ~510 byte VALUE (READ_GPIO trả tối đa `1 + 1 + 100×5 = 502`), chưa cần ghép. Giảm rủi ro ở nấc đầu, tách phần khó (bộ nhớ, thời gian chờ). | Phải làm hai lần; FRAME_TYPE đã có sẵn trên dây nên nấc 1 phải xử lý "mảnh không phải SINGLE" rõ ràng. |

## 4. Khuyến nghị

**Phương án (c) + (g) + (h), làm theo kế hoạch hai nấc của (e)** (mục 6: bước 3a callback + SINGLE, bước 3b chia/ghép) — **Lang đã duyệt, QĐ-032** — vì:

1. Giữ đúng layering mà `AGENTS.md` §3 đã chốt: `transport` không đọc cấu trúc bản tin. (b) buộc `transport` biết offset TID/SEQ.
2. Định dạng bản tin có **một** nơi định nghĩa (`message/IMessage.h`); đổi header sau này không kéo theo sửa transport.
3. Không đổi `UdpEndpoint`, `FifoEndpoint`, `IEndpoint`, nên không động tới các test và app đang chạy (ngoài kích thước header).
4. Ghép mảnh là logic thuần, kiểm thử được hoàn toàn bằng mảnh giả lập, không cần phần cứng.
5. (g) tách thread của driver khỏi đường xử lý của platform, loại vòng gọi lại vào driver (heartbeat trả lời ngay trên thread nhận gọi `sendFrame`, `PeerMonitor.cpp:54-59`); (h) giữ một đường kiểm tra.

Lưu ý G2a: (g) **có chạm mô hình luồng** (thêm thread nhận và hàng đợi cho kênh FPGA); Lang đã duyệt tường minh (QĐ-032 điểm 3).

### 4.1 Đặc tả bản tin (phần Lan đề xuất cụ thể hóa)

Thứ tự trên dây, big-endian, mọi transport:

```
offset  0   1   2   3   4 ..... 11   12  13   14 ...
        MsgID   Length   TID (8)     SEQ      VALUE ...
```

`MsgHdr_t` thêm `uint16_t mSeq` sau `mTidRnd`; `kMsgHeaderSize == 14`; getter `getSeq()`/`setSeq()`. SEQ **không** nằm trong TID.

**Length** [ĐÃ CHỐT QĐ-032, phương án (B)]: `Length` = **số byte VALUE của chính gói đang nằm trên dây**, không tính 14 byte header. Dùng một nghĩa cho mọi transport và mọi kiểu khung:
- bản tin SINGLE, UDP, FIFO tên: `Length` = tổng VALUE của bản tin; gói hợp lệ khi **`len == 14 + Length`**;
- **mỗi mảnh** FIRST/MIDDLE/LAST: `Length` = số byte VALUE **của mảnh đó** (không phải tổng cả bản tin); mảnh hợp lệ khi `len == 14 + Length` của chính nó;
- bản tin không có VALUE (heartbeat `0x1001/0x2001`) có `Length = 0`. `HeartbeatMsg.cpp:6` hôm nay đặt `setMsgLen(kMsgHeaderSize)` (nghĩa "cả bản tin"): bỏ dòng này ở bước 1; dù không bỏ thì router cũng ghi đè khi gửi (dưới đây).

Hệ quả: trên khung tối đa 2048 byte, `Length` của một gói hay một mảnh tối đa `2048 − 14 = 2034`.

**Ai đặt và ai kiểm Length** (sửa mô tả hiện trạng, mục 1.2): hôm nay app không đặt Length và router không kiểm. Theo nguyên tắc "encode trước khi gửi, nhận thì decode" (QĐ-032 điểm 6), **router đóng dấu**: trong `MessageRouter::send`, sau `n = msg.encode(buf, ...)` (`MessageRouter.cpp:217-220`), router ghi `Length = n − 14` (byte 2..3) và `SEQ = 0` (byte 12..13) thẳng vào buffer rồi mới gửi; app không phải tự gọi `setMsgLen`, giá trị app tự đặt (nếu có) bị ghi đè. Router không có đường gửi byte thô bỏ qua `encode`. Với chia mảnh, `FrameSplitter` đặt `Length` và `SEQ` cho **từng mảnh**. Phía nhận, `onReceive` kiểm **`len == kMsgHeaderSize + Length`** với **mọi transport** (UDP, FIFO, kênh FPGA, bản tin ghép); sai thì bỏ và đếm (`droppedBadLength`, tên ở LLD). Đóng dấu và kiểm Length làm **cùng một bước** (bước 1, mục 6) để không có trạng thái nửa vời (app mẫu `SampleMsg` hôm nay gửi Length = 0 sẽ bị bỏ nếu chỉ kiểm mà chưa đóng dấu).

**Quy tắc khung** (áp dụng cho kênh có FRAME_TYPE; UDP và FIFO tên luôn xử lý như SINGLE):

| FRAME_TYPE | SEQ gửi | SEQ nhận | Ý nghĩa |
|---|---|---|---|
| 0 SINGLE | 0 | bỏ qua | Một bản tin trọn trong một khung. `len == 14 + Length`. |
| 1 FIRST | 0 | phải = 0 | Mảnh đầu. Mang `MsgID, Length (của mảnh), TID, SEQ`, rồi một phần VALUE. `len == 14 + Length`, `Length ≥ 1`. |
| 2 MIDDLE | 1, 2, … (tăng 1) | phải = mảnh trước + 1 | Mảnh giữa. `MsgID, TID` y hệt FIRST; `Length` là của mảnh này. `len == 14 + Length`, `Length ≥ 1`. |
| 3 LAST | tăng 1 | phải = mảnh trước + 1 | Mảnh cuối, như MIDDLE. Sau LAST: dựng bản tin ghép (dưới đây) và đưa vào `onReceive`. |

`Length` **được phép khác nhau giữa các mảnh** (mảnh cuối thường ngắn hơn). Bên ghép **không biết trước tổng** VALUE, nên không còn các luật "Length không đổi giữa các mảnh", "đã ghép + mảnh ≤ Length", "tổng phải khớp Length tại LAST", "FIRST có Length vừa một khung thì bỏ" của bản 2. Thay vào đó phần ghép bị giới hạn bằng:
- **trần kích thước** `kMaxAssembledSize` (mặc định 16 KB, [ĐÃ CHỐT QĐ-032] giữ giả định) tính trên **bản tin ghép gồm header**: mỗi mảnh kiểm `14 + tổng VALUE đã ghép + Length của mảnh ≤ kMaxAssembledSize`, vượt thì bỏ cả phần ghép;
- **số mảnh tối đa** `kMaxFragments` [GIẢ ĐỊNH Dũng, mặc định 64, cấu hình được]: SEQ của mảnh tới phải `< kMaxFragments`. Lý do: không có tổng khai trước, kẻ gửi có thể kéo một phần ghép bằng hàng nghìn mảnh 1 byte trong 3 s (16 370 mảnh tới trần); giới hạn số mảnh chặn chi phí CPU và chiếm hàng đợi của (g). Với khung 2 KB, 16 KB cần khoảng 9 mảnh đầy, nên 64 rộng rãi;
- **hạn ghép 3 s** [ĐÃ CHỐT QĐ-032] tính từ FIRST (mục 5.3).

SEQ 16 bit, **không quay vòng**; với `kMaxFragments ≤ 65536` thì không bao giờ chạm quay vòng. Luật "trần theo Length u16" của bản 2 (F11) nay đọc là: **`kMaxAssembledSize ≤ 14 + 65535`**, để Length đóng lại của bản tin ghép (tổng VALUE) vừa u16; mặc định 16 KB thỏa. `kMaxAssembledSize ≥` khung tối đa.

**Bản tin sau khi ghép** (phương án (h)): `FrameAssembler` dựng trên heap một bản tin `14 byte header + các VALUE nối theo SEQ`: MsgID và TID lấy của FIRST, **`Length` đóng lại = tổng VALUE đã ghép** (≤ `kMaxAssembledSize − 14` = 16 370 với mặc định, vừa u16), `SEQ = 0`. Bản tin này đưa vào `MessageRouter::onReceive` nên qua đúng kiểm `len == 14 + Length` như mọi gói SINGLE, không cần nhánh kiểm riêng. Trần `len` của `onReceive` vì thế là `kMaxAssembledSize`, không phải khung tối đa; gói thô từ UDP/FIFO/khung FPGA đã bị endpoint/adapter giới hạn ở khung tối đa trước khi tới router (LLD bước 1 và 3b tách hai trần này, xem (h) ở mục 3).

**Kiểm toàn vẹn đầu-cuối**: vì không còn tổng khai trước, `FrameAssembler` chỉ bảo đảm các mảnh liên tục theo SEQ, cùng MsgID/TID, mỗi mảnh đúng độ dài của nó. Kiểm "bản tin đủ, không thiếu không thừa" chuyển cho `decode` của lớp bản tin theo MsgID: VALUE cố định theo MsgID (mục 1.1 điểm 5) nên `decode` **phải** kiểm `Length` đúng kích thước VALUE của MsgID (hoặc khớp `COUNT` với READ_GPIO); sai thì `decode` trả lỗi và router đếm `droppedBadMessage`. LLD bước 2 ghi đây là yêu cầu bắt buộc của mọi lớp bản tin thiết bị.

**Luật giao thức mảnh** (báo bên FPGA, mục 7): mỗi kênh, mỗi chiều, **tại một thời điểm chỉ một bản tin nhiều mảnh**: các mảnh FIRST..LAST của một bản tin liên tục, không xen mảnh của bản tin khác (SINGLE của bản tin khác cũng không xen vào giữa, xem mục 4.3 về khóa gửi). **Mọi mảnh, kể cả LAST, có ít nhất 1 byte VALUE** (`Length ≥ 1`; `FrameSplitter` không bao giờ sinh mảnh rỗng; mảnh rỗng bị bỏ cùng phần ghép). Bên gửi chỉ chia khi bản tin không vừa một khung; bên nhận không kiểm điều này (không biết tổng), một bản tin nhỏ đi dạng FIRST+LAST vẫn được nhận.

**Dải MsgID lệnh thiết bị** [ĐÃ CHỐT QĐ-032: giữ đề xuất của Quân]: nibble cao giữ nguyên (`0x1` request, `0x2` reply, `0x3` notify). Request `0x1100 + tag UART`, reply `0x2100 + tag UART`, notify từ thiết bị dải `0x31xx` (chưa định nghĩa). Heartbeat `0x1001/0x2001`, sample `0x1002/0x2002` giữ nguyên. Đã grep `platform server client m2m tests`: chưa có MsgID nào trong `0x11xx`, `0x21xx`, `0x31xx`. Phương án khác: tách dải `0x4xxx` cho thiết bị. Không khuyến nghị, vì `msgKindOf` (`IMessage.h:26`) chỉ nhận ba nibble `1,2,3`; thêm nibble là đổi luật phân loại.

**Reply** [ĐÃ CHỐT QĐ-032: giữ giả định]: VALUE đầu là `STATUS` 1 byte (`0` OK, `1` FAIL, `2` sai định dạng). Lệnh đọc kèm dữ liệu nhị phân sau STATUS.

**Bảng 17 lệnh** (VALUE theo `UART_COMMANDS.doc`; mọi số nhiều byte big-endian):

| Tag | Lệnh | MsgID req / reply | VALUE request | VALUE reply (sau STATUS) | Ghi chú |
|---|---|---|---|---|---|
| 0x01 | SET_GPIO | 0x1101 / 0x2101 | `index(1)` (0..99), `word(4)` = 5 | — | FAIL khi index ≥ 100 |
| 0x02 | SAVE_GPIO | 0x1102 / 0x2102 | 0 | — | **chậm** (xóa/ghi flash) |
| 0x03 | READ_GPIO | 0x1103 / 0x2103 | 0 | `COUNT(1)`, `COUNT × [index(1), word(4)]` | **chậm** (vài giây); tối đa `1+1+500` = 502 byte VALUE |
| 0x04 | CLEAR_GPIO | 0x1104 / 0x2104 | 0 | — | chậm (xóa flash) |
| 0x05 | GPIO_RELOAD | 0x1105 / 0x2105 | 0 | — | xung ~100 ms |
| 0x06 | MANUAL_TEST_GPIO | 0x1106 / 0x2106 | `flag(1)` (0 hoặc 1) | — | giá trị bị bỏ qua ở bản RFU |
| 0x07 | MANUAL_GPIO_MASK | 0x1107 / 0x2107 | `mask18(4)`, `mask1C(4)`, `mask20(4)` = 12 | — | |
| 0x08 | (REPORT) | dự trữ | — | — | không đăng ký; không có hành động |
| 0x09 | RESET_SYSTEM | 0x1109 / 0x2109 | 0 | — | trả lời trước, rồi link rớt đến khi nạp lại thiết kế |
| 0x0A | SET_GPIO_CMD | 0x110A / 0x210A | `index(1)`, `value(4)` = 5 | — | thanh ghi `0x2C + index*4` |
| 0x0B | READ_S25FL064L_ID | 0x110B / 0x210B | 0 | `MfgId(2)`, `MemType(2)`, `MemCapacity(2)` | FAIL khi ID đọc ra `0x00`/`0xFF` |
| 0x0C | READ_AD5270_RDAC | 0x110C / 0x210C | 0 | `RDAC(2)` | FAIL khi `0x0000`/`0xFFFF` |
| 0x0D | READ_MAX2871_DIE_ID | 0x110D / 0x210D | 0 | `REG6(4)`, `status(1)`, `DIE(1)`, `ADC(1)`, `ADCV(1)`, `VCO(1)` | UART cũ không có dòng OK/FAIL; dạng mới có STATUS |
| 0x0E | DAC_SET_FREQ | 0x110E / 0x210E | `freqMHz(4)` | — | 434 MHz = `0x000001B2` |
| 0x0F | DAC61416_SET | 0x110F / 0x210F | `device(1)` (0..1), `channel(1)` (0..15), `range(1)` (0..7), `code(2)` (0..4095) = 5 | — | FAIL khi ngoài miền |
| 0x10 | (xADC_READ) | dự trữ | — | — | không đăng ký; không có hành động |
| 0x11 | ADL4355_SET | 0x1111 / 0x2111 | `channel(1)` (0..1), `gainDb(1)` (int8, kẹp -9..+26), `fastAttack(1)` (0..3) = 3 | — | tên tag `ADL4355` trong UART doc, mô tả là ADL5205: [CẦN XÁC NHẬN] tên đúng |

Cột "reply": VALUE đầy đủ = `STATUS(1)` + phần ghi trong cột. Mọi reply chỉ-STATUS dài `14 + 1 = 15` byte, `Length = 1`. Request không VALUE (vd `SAVE_GPIO`) dài 14 byte, `Length = 0`.

**Timeout theo lệnh**: `Context::sendRequest(req, to, timeoutMs)` đã nhận timeout theo từng lần gọi, nên không phải đổi platform. Command của lệnh chậm truyền timeout dài hơn (`SAVE_GPIO`, `CLEAR_GPIO`, `READ_GPIO`: vài giây; `RESET_SYSTEM`: tính cả thời gian link rớt rồi nối lại). Giá trị cụ thể là [CẦN XÁC NHẬN] từ FPGA (thời gian ghi flash, nạp lại thiết kế).

**Chiều gửi xuống FPGA** [GIẢ ĐỊNH, đối xứng]: platform đưa `(FRAME_TYPE, payload)` cho `IFrameEndpoint::sendFrame`; driver/FPGA tự thêm `SOF`, `PACKET_LENGTH`, `HEADER_CHECKSUM`, CRC-8.

**Kích thước khung tối đa** [ĐÃ CHỐT 2 KB, cấu hình được]: giới hạn của payload mỗi khung do platform nhận/gửi. Hôm nay `MessageRouter::kMaxMsgSize` và `CCTransport::kMaxPayload` là hằng `constexpr` 1024 và `static_assert` bằng nhau (`MessageRouter.h:38-39`, `IEndpoint.h:10`), và `kMaxPayload` đang dùng cho mảng trên stack (`UdpEndpoint.cpp:75`, `FifoEndpoint.cpp:276`) và `static_assert` với `PIPE_BUF` (`FifoEndpoint.cpp:19-20`). Cách "cấu hình được" an toàn:
- **Trần cứng compile-time** (vd `kMaxPayloadCeiling`, giá trị ở LLD; mặc định chạy 2048). Mảng stack và `static_assert PIPE_BUF` dùng trần, không dùng giá trị chạy.
- Giá trị chạy chỉ **đặt một lần trước `openEndpoint`**, sau đó chỉ đọc (không đổi khi đang chạy, không cần khóa). Đặt vượt trần thì **kẹp về trần và ghi log**.
- Bộ đệm chia mảnh và bộ đệm ghép nằm trên **heap** (do `FrameChannel` giữ), không đặt 16 KB trên stack worker.
- `kMaxAssembledSize` (mặc định 16 KB, tính cả 14 byte header) **≤ 14 + 65535** (Length đóng lại của bản tin ghép vừa u16), và ≥ một khung.
- FIFO tên: `static_assert(2 + kMaxFrameLen <= PIPE_BUF)` với `kMaxFrameLen = 2 + kMaxPathLen (255) + kMaxPayload` (`FifoEndpoint.cpp:19-20`, `FifoEndpoint.h:26`): trần 2048 cho `2 + 2 + 255 + 2048 = 2307 ≤ 4096`, vẫn qua; trần compile-time không được vượt `4096 − 259 = 3837` nếu giữ `kMaxPathLen = 255`.

### 4.2 Hình dạng API (chỉ phác thảo, chờ bên FPGA xác nhận)

```cpp
// platform/transport/IFrameEndpoint.h  (mới)
namespace CCTransport {
	enum class FrameType : uint8_t { Single = 0, First = 1, Middle = 2, Last = 3 };

	// Called on the endpoint's thread after the driver has parsed the GFP header.
	// payload is valid only during the call; len = PACKET_LENGTH minus header and CRC.
	using FrameRxCallback = std::function<void(FrameType type, const uint8_t* payload,
	                                           int len, uint64_t fromAddr)>;

	class IFrameEndpoint {
		public:
			virtual ~IFrameEndpoint() = default;
			virtual bool open(FrameRxCallback onFrame) = 0;
			virtual int  sendFrame(FrameType type, const uint8_t* payload, int len, uint64_t addr) = 0;
			virtual void close() = 0;
			virtual const char* kind() const = 0;      // "fpga"
	};
}
// MessageRouter (mới): uint32_t openFrameEndpoint(std::unique_ptr<CCTransport::IFrameEndpoint>);
//                      static void onFrame(uint32_t channel, FrameType, const uint8_t*, int, uint64_t);
```

**Hợp đồng của `IFrameEndpoint`** (chép từ `IEndpoint.h:18-22`, áp dụng cho kênh FPGA; ghi vào header ở LLD):
- `close()` idempotent, gọi được từ thread nào cũng được. Khi `close()` trả về trên thread khác thread nhận thì callback không còn chạy và sẽ không chạy nữa. Gọi `close()` từ trong callback chỉ đánh dấu dừng (ghi log ERROR); vòng nhận kết thúc khi callback trả về; `close()` hoặc destructor sau đó mới join.
- `open()` tối đa một lần; `open()` sau `open()` hoặc `close()` trả `false`.
- `payload` chỉ hợp lệ trong lúc callback; callback **ngắn, không chặn, không gọi `sendFrame`**.
- **Vòng gọi lại**: `PeerMonitor::answerHeartbeat` (`PeerMonitor.cpp:54-59`) gọi `MessageRouter::send` ngay trên thread nhận, tức `sendFrame` sẽ bị gọi từ trong đường callback. Với (g) việc đó xảy ra trên thread nhận của adapter, không phải trong callback driver, nên driver không thấy lời gọi lồng. Nếu không chọn (g) thì phải xác nhận driver cho gọi `sendFrame` lồng trong callback (câu hỏi FPGA 11, mục 7).
- Phía platform, `tOnReceiveThread` (`MessageRouter.cpp:75, 170`) hiện được đặt thành `true` trong lambda mà **không có RAII** và không bao giờ đặt lại: đường FPGA phải bọc bằng RAII (đặt lại về giá trị cũ khi thoát, kể cả có ngoại lệ) để `Reset()`/`Close()` từ thread khác không bị nhầm. LLD bước 3a nêu rõ.
- `FrameAssembler` **thuộc `FrameChannel`**; `Close`/`Reset`/`Stop` xóa phần ghép dở (không để bộ nhớ treo, không ghép tiếp sau khi kênh đóng và mở lại).

**[CẦN XÁC NHẬN] với bên FPGA** (không giả định): callback chạy trên thread nào, một hay nhiều thread, có tuần tự không; `payload` hợp lệ đến khi nào; `len` có kèm CRC không; khung hỏng CRC/checksum thì FPGA bỏ hay báo lỗi qua kênh nào; `sendFrame` có chặn không, có hàng đợi và trả lỗi khi đầy không, gọi lồng trong callback được không; ai tạo `fromAddr` (một thiết bị duy nhất, có thể cố định bằng một hằng).

### 4.3 Việc gửi: chia mảnh

`MessageRouter::send` (hôm nay encode vào `uint8_t buf[kMaxMsgSize]` trên stack rồi `IChannel::sendBytes`, `MessageRouter.cpp:217-220`) giữ nguyên với kênh UDP/FIFO, thêm bước đóng dấu `Length = n − 14`, `SEQ = 0` (mục 4.1). Với kênh có FRAME_TYPE (`FrameChannel`), bản tin ≤ khung tối đa gửi SINGLE; lớn hơn thì `FrameSplitter` chia: mảnh nào cũng copy MsgID và TID của bản tin, **đặt `Length` = số byte VALUE của mảnh đó** và SEQ tăng từ 0, FIRST/MIDDLE/LAST theo vị trí; mỗi mảnh có ít nhất 1 byte VALUE; số mảnh không vượt `kMaxFragments` (bản tin vượt `kMaxAssembledSize` thì `send` trả -1, không gửi mảnh nào). Lưu ý LLD 3b: bản tin tới 16 KB không encode được vào `buf[kMaxMsgSize]` trên stack hiện có; đường `FrameChannel` cần bộ đệm encode cỡ `kMaxAssembledSize` trên heap (mục 4.1, "Bộ đệm chia mảnh"). Đoạn mã đặc tả hơn nằm ở LLD (bước 3b).

**Khóa gửi theo kênh** (tránh mảnh xen kẽ khi nhiều worker cùng gửi): `FrameChannel` có một `ILock` gửi. `sendBytes` lấy khóa; **SINGLE cũng lấy khóa** (để không chen vào giữa FIRST và LAST của bản tin khác); với bản tin nhiều mảnh, khóa **giữ suốt từ FIRST đến LAST** rồi mới nhả. Luật giao thức tương ứng (báo FPGA): mỗi kênh, mỗi chiều, một bản tin nhiều mảnh tại một thời điểm. `sendFrame` lỗi giữa chừng thì **cả bản tin coi là lỗi** (trả -1, không gửi tiếp các mảnh còn lại, đếm thống kê); phía nhận sẽ bỏ phần ghép dở do hết hạn hoặc do FIRST kế tiếp. Khóa này là khóa lá (không giữ khi gọi vào router/command). Test: hai thread cùng gửi bản tin 5 KB trên một kênh, kiểm các mảnh trên dây không xen kẽ (bước 3b).

## 5. Ảnh hưởng

### 5.1 File và module

| Chỗ | Việc |
|---|---|
| `platform/message/IMessage.h`, `IMessage.cpp` | `MsgHdr_t` thêm `mSeq`; `kMsgHeaderSize = 14` và `static_assert` (`IMessage.h:11-22`); `getSeq/setSeq`; `decode/encode` dùng `kMsgHeaderSize` (đã dùng hằng, ít sửa). |
| `platform/message/HeartbeatMsg.{h,cpp}`, `sample_msg.{h,cpp}` | Comment "12-byte header" (`HeartbeatMsg.h:11`); **bỏ** `setMsgLen(kMsgHeaderSize)` ở `HeartbeatMsg.cpp:6` (heartbeat không có VALUE nên `Length = 0`, router đóng dấu); SampleMsg không đặt Length (router đóng dấu); kiểm tra payload. |
| `platform/messaging/MessageRouter.{h,cpp}` | `kMaxMsgSize` (`MessageRouter.h:38-39`) thành giá trị cấu hình trong trần; ngưỡng `len < kMsgHeaderSize` (`MessageRouter.cpp:234`); **`send` đóng dấu `Length = n − 14` và `SEQ = 0`** sau `encode` (`:217-220`); **`onReceive` kiểm `len == 14 + Length`** (`:223-285`, đếm mới); kiểm reply đúng kênh trước `deliverReply` (`:267-274`, bước 3a); thêm `openFrameEndpoint`, thống kê mảnh; `tOnReceiveThread` bọc RAII (`:75, 170`). Nên để `FrameAssembler`/`FrameSplitter`/`FrameChannel` ở file riêng. |
| `platform/worker/TidTable.{h,cpp}`, `TxLedger.cpp` | Kiểm reply đúng kênh (QĐ-032 điểm 4, bước 3a): `TidTable` lưu kèm kênh đã gửi request (`uint32_t` lấy từ `CCCommand::Peer::channel`, `command/CommandTypes.h:15`; `worker` đã include `command`, không chạm layering); `allocAndInsert` (gọi từ `TxLedger.cpp:19`) nhận thêm kênh; `find` trả cả kênh. Router so `from.channel`. API nội bộ, tương thích trong repo. |
| `platform/transport/IEndpoint.h`, `UdpEndpoint.cpp`, `FifoEndpoint.cpp` | `kMaxPayload` (`IEndpoint.h:10`, hiện 1024) thành trần compile-time (mục 4.1); mảng stack `UdpEndpoint.cpp:75`, `FifoEndpoint.cpp:276` và `static_assert PIPE_BUF` (`FifoEndpoint.cpp:19-20`) dùng trần; thêm `IFrameEndpoint.h`. Hành vi giao thức của `UdpEndpoint`, `FifoEndpoint` không đổi. |
| Comment/tài liệu nhắc 1024 | `FifoEndpoint.h:11-17` (khung, "payload ≤ kMaxPayload"), `UdpEndpoint.h:11`; `docs/DESIGN-worker-event.md` §4.7 dòng 303, 309-310 (gói ngắn hơn 12 / dài hơn 1024, khung FIFO). Sửa theo giá trị mới ở bước 1. |
| Test | `tests/message_test.cpp:9, 12-35` (`== 12`, setMsgLen(12), mảng 12 byte), `:57-62` (header khởi tạo 0, `getMsgLen() == 0`), `tests/transport_test.cpp:82-85` (gói 12 byte), `:366, 381` (dùng `kMaxPayload`), `tests/router_test.cpp:263`, `tests/test_helpers.h:196` và `tests/ledger_oom_main.cpp:634` (`setMsgLen(kMsgHeaderSize)`: nghĩa cũ, router sẽ ghi đè; nên bỏ cho khỏi lẫn), các test dựng gói bằng số byte cố định; thêm test header/SEQ/Length, ghép mảnh, lệnh thiết bị. Cần grep lại khi viết LLD. |
| App mẫu | `server/`, `client/`, `m2m/` đổi theo (header 14; cổng UDP mẫu). Đội code cả hai đầu (QĐ-032 điểm 6), cùng một bản build. |
| Tài liệu (Dũng sửa theo từng bước, sau QĐ-032) | Bước 1: `docs/ARCHITECTURE.md` §3 (hình, dòng 57), §4.5 (dòng 132 bảng header, dòng 140 đoạn "Transport": 1024 → trần khung); `docs/DESIGN-worker-event.md` §4.6 dòng 292 (header 14 byte, nghĩa Length), §4.7 dòng 303, 309-310 (ngưỡng ngắn/dài, kiểm `len == 14 + Length`, khung FIFO). Bước 2: dải MsgID. Bước 3a: thêm mục kênh FPGA (thread nhận + hàng đợi, hợp đồng callback) vào ARCHITECTURE §4.5 và DESIGN §4.7; DESIGN §4.6 dòng 292 "Reply không kiểm tra peer" đổi thành "reply phải về đúng kênh". Bước 3b: chia/ghép mảnh. Các LLD/báo cáo cũ ghi "12 byte" là lịch sử, không sửa. |

### 5.2 Tương thích

- **Không tương thích ngược** (G2b): header 12 → 14 byte, kể cả UDP. Hai đầu của một kênh phải cùng bản build; gói 12 byte cũ bị bỏ ở `len < 14` (`droppedShort`), không crash.
- Không có thiết bị thật nào đang chạy giao thức 12 byte ngoài app mẫu (cần xác nhận với Lang: [CẦN XÁC NHẬN] còn máy nào đang chạy build cũ không).
- `FifoEndpoint` (FIFO tên) **không đổi** cả định dạng khung (`u16 frameLen, u16 pathLen, path, payload`); chỉ payload của nó dài hơn 2 byte header. Kiểm lại giới hạn `PIPE_BUF` khi khung tối đa là 2 KB (một `write()` ≤ `PIPE_BUF`, Linux 4096, nên vẫn nằm trong giới hạn, nhưng phải kiểm ở LLD).
- Kênh `IFrameEndpoint` mới; hôm nay chưa có thiết bị, dùng một `IFrameEndpoint` giả trong test.

### 5.3 Rủi ro bảo mật và độ bền

Dữ liệu từ kênh FPGA tuy qua CRC nhưng **CRC chỉ chống nhiễu, không chống giả mạo**, nên coi bản tin vẫn là dữ liệu không tin cậy.

| Rủi ro | Biện pháp đề xuất |
|---|---|
| Bộ nhớ ghép phình | Bên ghép **không biết trước tổng** (QĐ-032: Length là của từng mảnh), nên **không cấp phát theo `Length`**; chỉ nối dần và so với trần `kMaxAssembledSize` (cấu hình, mặc định 16 KB [ĐÃ CHỐT QĐ-032], tính cả header, ≤ 14 + 65535). **Mỗi mảnh** kiểm: `14 + tổng VALUE đã ghép + Length của mảnh ≤ kMaxAssembledSize`, vượt thì bỏ cả phần ghép; số mảnh `< kMaxFragments` (mục 4.1). |
| Mảnh treo (FIRST rồi im) | **Tối đa 1 phần ghép đồng thời mỗi kênh FPGA** (không ghép chồng; bộ nhớ treo tối đa 1 × trần mỗi kênh); hạn chờ (mặc định **3 s** [ĐÃ CHỐT QĐ-032]) **tính từ FIRST** (không gia hạn theo mảnh sau, nên không kéo dài vô hạn bằng mảnh nhỏ), kiểm khi có khung kế tiếp tới và khi `begin` (không thêm thread/timer). Mọi mảnh, kể cả LAST, có ≥ 1 byte VALUE (mục 4.1). |
| Mảnh xen kẽ / giả mạo | Chỉ nhận MIDDLE/LAST khi đang có phần ghép của kênh, **MsgID, TID phải giống FIRST** (`Length` được phép khác giữa các mảnh), SEQ = trước + 1, **SEQ không quay vòng**; FIRST mới khi đang ghép thì **bỏ phần cũ** và đếm; MIDDLE/LAST không có FIRST thì bỏ. Mảnh có `len != 14 + Length` hoặc `Length = 0` thì bỏ cùng phần ghép. |
| Độ dài khai sai | Mỗi gói và mỗi mảnh phải `len == 14 + Length` (Length = số byte VALUE của chính gói/mảnh đó, QĐ-032); sai thì bỏ. Kiểm Length áp dụng mọi transport. Bên ghép không có tổng để khớp tại LAST; kiểm đủ/thiếu VALUE của bản tin ghép thuộc `decode` theo MsgID (mục 4.1, "Kiểm toàn vẹn đầu-cuối"). |
| TID bị đoán | TID 8 byte (4 đếm + 4 ngẫu nhiên) như hôm nay; reply vẫn đi qua `TidTable`, không kiểm peer (F17 đã ghi nhận). Kênh thiết bị chỉ một đầu phần cứng nên rủi ro thấp hơn UDP. **Nhưng xem dòng G5 dưới đây:** thêm kênh FPGA làm rộng F17. |
| **[G5] F17 mở rộng sang kênh FPGA** | `TidTable` dùng chung cho mọi kênh và `deliverReply` không kiểm kênh/peer (`DESIGN-worker-event.md` §292). Khi có kênh FPGA, một reply tới từ UDP có thể hoàn tất request đang chờ FPGA, và ngược lại (chỉ cần đoán/nghe TID 8 byte). **Lang chọn**: (1) chấp nhận như F17 hiện nay; hoặc (2) kiểm `from.channel == kênh đã gửi request` khi `deliverReply` (cần `TidTable` lưu kênh; sửa nhỏ nhưng chạm `worker`/`messaging`). Khuyến nghị: (2), vì rẻ và chặn đúng đường chéo kênh. |
| Heartbeat trên kênh FPGA | Không áp dụng trừ khi firmware hỗ trợ `0x1001/0x2001` (câu hỏi FPGA 13). `PeerMonitor::noteReceived` chỉ được gọi khi có **bản tin trọn** (sau ghép), không gọi cho từng mảnh (`onReceive` gọi nó sau `decode`, `MessageRouter.cpp:265`, nên (h) bảo đảm điều này). |
| Phát hiện mất mảnh | Nhờ SEQ liên tục; không có ACK từng mảnh (không chạy lại), mất mảnh = bỏ cả bản tin, command chờ reply sẽ hết timeout. |
| Thống kê | Thêm `RouterStats`: `droppedFragment*` (nhảy SEQ, TID đổi, quá trần, hết hạn, mồ côi), `fragmentsAssembled`. |
| Đồng thời | Với (g): ghép chạy trên **thread nhận riêng của adapter** (một thread; thread này thêm mới, xem mục 2), nên `FrameAssembler` chỉ một thread chạm. Callback driver chỉ copy vào hàng đợi có giới hạn (đầy thì bỏ và đếm `droppedQueueFull`). Phía gửi: khóa gửi theo kênh (mục 4.3), khóa lá. `onReceive` dùng các khóa của router (không giữ khóa quanh callback). Nếu không chọn (g): `FrameAssembler` có `ILock` và driver phải gọi callback tuần tự. Test: `close()` khi callback đang chạy; hai thread gửi 5 KB. Tú review ở LLD. |

### 5.4 Hiệu năng

Mỗi lệnh thành một request/reply riêng (không còn "nhiều lệnh một bản tin" như UART cũ): nạp 100 từ GPIO là 100 vòng request/reply thay vì một bản tin nối nhau; chấp nhận được trên kênh nội bộ nhưng nên có thể sau này thêm MsgID "SET_GPIO nhiều mục" (ngoài phạm vi đề xuất này).

### 5.5 Điểm Lan không đồng ý hoặc cần Lang/Quân xem lại

| # | Điểm | Mức | Lý do và căn cứ | Đề xuất |
|---|---|---|---|---|
| 1 | "Length = tổng VALUE" (đề xuất Quân). **Đã chốt QĐ-032: (B)** Length = số byte VALUE của gói/mảnh đang trên dây; dòng này giữ làm lịch sử | TB | Nơi duy nhất đặt Length hôm nay (`HeartbeatMsg.cpp:6`) dùng nghĩa **cả bản tin** gồm header; các nơi khác để 0 và không ai kiểm (mục 1.2). Đổi nghĩa dễ lẫn hai nghĩa trong một repo. | Khuyến nghị `Length = 14 + tổng VALUE`; phương án "tổng VALUE" ghi là phương án kia, **Lang chốt** (mục 5.6). |
| 2 | Khung 2 KB trên UDP | Thấp | 2048 > MTU 1500: IP phân mảnh (chấp nhận được trên loopback/mạng nội bộ nhưng dễ mất gói trên mạng thật). | Ghi chú; không thêm ghép mảnh UDP. Nếu UDP chạy mạng thật thì đặt trần riêng cho UDP. |
| 3 | Làm ngay ghép mảnh | Thấp | Mọi lệnh trong `UART_COMMANDS.doc` có VALUE ≤ ~510 byte, chưa lệnh nào cần FIRST/MIDDLE/LAST. | Phương án (e): ghép mảnh ở bước sau (3b), sau khi `IFrameEndpoint` + SINGLE chạy. |
| 4 | Mất "nhiều lệnh trong một bản tin" | TB | Giao thức UART cho nối nhiều lệnh một message, chạy trái sang phải, mỗi lệnh có reply riêng; nay mỗi lệnh = một MsgID/TID. Chương trình hiện chạy "nạp khối GPIO rồi RELOAD một lần" sẽ thành nhiều request; thứ tự và nguyên tử không còn do firmware bảo đảm. | Command thiết bị gửi tuần tự (một command điều phối cả chuỗi, đợi từng reply). Báo bên FPGA. |
| 5 | Reply có thể là văn bản ở firmware hiện tại | TB | UART doc trả lời bằng chữ. Nếu firmware không đổi sang STATUS nhị phân thì kế hoạch phải thêm bộ đổi văn bản ↔ nhị phân ở driver. | [CẦN XÁC NHẬN] FPGA sẽ trả đúng bảng mục 4.1 (nhị phân, **lặp lại MsgID reply và TID của request**). Điều kiện chạy: FPGA phải sao chép TID 8 byte từ request sang reply. |

### 5.6 Điểm Lang phải chốt

(Lịch sử. Tất cả đã chốt ở QĐ-032, 19/12/2026; nội dung dưới đây giữ nguyên câu hỏi lúc trình, kèm kết quả.)

1. **Nghĩa của Length**: (A, khuyến nghị) `14 + tổng VALUE`; (B) chỉ tổng VALUE. Router đóng dấu và kiểm theo nghĩa được chọn. **Đã chốt QĐ-032: (B)**, mỗi mảnh mang Length của chính nó.
2. **F17 trên kênh FPGA (G5)**: chấp nhận, hoặc kiểm `from.channel` khi `deliverReply` (khuyến nghị kiểm). **Đã chốt QĐ-032 điểm 4: kiểm** (reply sai kênh bị bỏ và đếm).
3. **Thread nhận + hàng đợi của kênh FPGA (G2a, chạm mô hình luồng)**: duyệt phương án (g) hay không (nếu không: `ILock` trong `FrameAssembler` và driver gọi tuần tự, cho gọi `sendFrame` lồng). **Đã chốt QĐ-032 điểm 3: duyệt (g).**
4. Các [GIẢ ĐỊNH] đã nêu (dải MsgID `0x11xx/0x21xx`, STATUS 1 byte, `kMaxAssembledSize` 16 KB, hạn ghép) chờ Lang xác nhận hoặc sửa. **Đã chốt QĐ-032 điểm 5:** giữ dải MsgID, STATUS 1 byte, trần ghép 16 KB; **hạn ghép 3 s** (thay 2 s).

## 6. Kế hoạch chuyển đổi

Mỗi bước: LLD riêng (Lan, Dũng duyệt) → test trước (Vân) → code (Hưng/Long) → kiểm thử → review (Tú). Làm thẳng trên `main` (QĐ-030). Test: khoảng 10 ca cơ bản cho từng bước, chỉ chạy các ca đó (Lang). **Sau khi Lang duyệt đề xuất này mới được viết LLD và code.**

| Bước | Nội dung | Test cơ bản (khoảng 10 ca) | Quay lui |
|---|---|---|---|
| **1. Header 14 byte** | `MsgHdr_t` + `mSeq`, `kMsgHeaderSize = 14`, `getSeq/setSeq`; `MessageRouter` ngưỡng; HeartbeatMsg, SampleMsg; app mẫu server/client; tài liệu `ARCHITECTURE`/`DESIGN` (Dũng). Kích thước tối đa 2048 (trần compile-time, giá trị chạy kẹp vào trần). **Router đóng dấu Length và SEQ trong `send`, đồng thời kiểm Length trong `onReceive` với mọi transport** (cùng một bước, không tách). `Length` = số byte VALUE, không tính header (QĐ-032, (B)); heartbeat Length = 0. | round-trip header có SEQ (byte trên dây); gói 13 byte bị `droppedShort`; **SEQ không ảnh hưởng trên UDP** (gói SEQ khác 0 vẫn vào handler); heartbeat 14 byte; sample request/reply (Length do router đóng dấu, đúng); gói có `len != 14 + Length` bị bỏ; cấu hình kích thước và kẹp vào trần; gói 2049 byte gọi thẳng `onReceive` bị `droppedTooLong` (qua UDP/FIFO thật thì endpoint bỏ trước, LLD bước 1); UDP gửi/nhận 14 byte; FIFO tên không đổi hành vi. | `git revert` các commit của bước 1; hai đầu cùng bản build. |
| **2. Bản tin lệnh thiết bị + command** | MsgID `0x11xx/0x21xx`, các lớp bản tin theo bảng 17 lệnh, `registerMessage`, **chỉ 1-2 lệnh mẫu** (vd `SET_GPIO`, `READ_S25FL064L_ID`) cho tới khi FPGA trả lời các câu hỏi mục 7 (nhất là 6, 8, 11-13); các lệnh còn lại làm sau. Command mẫu, timeout theo lệnh. Dùng kênh UDP giả lập thiết bị trong test (chưa cần FPGA). | encode/decode từng nhóm lệnh (SET, READ_GPIO nhiều mục, ID, RDAC, MAX2871); STATUS 0/1/2; VALUE sai độ dài bị bỏ; MsgID dự trữ không có handler; reply khớp TID; timeout dài cho lệnh chậm. | `git revert`. Bước 1 vẫn chạy. |
| **3a. Endpoint callback (SINGLE)** | `IFrameEndpoint`, `FrameChannel`, `MessageRouter::openFrameEndpoint/onFrame`; chỉ xử lý SINGLE (FIRST/MIDDLE/LAST bị bỏ và đếm). Adapter có thread nhận + hàng đợi (g), khóa gửi theo kênh, RAII cho `tOnReceiveThread`. **LLD bước 3a phải có hợp đồng thread và vòng đời** (mục 4.2) và Tú review phần này. Test bằng `IFrameEndpoint` giả. | SINGLE vào đúng handler; reply qua `TidTable`; gửi SINGLE ra; mảnh không SINGLE bị đếm; `len != 14 + Length` bị bỏ; kênh đóng; `Stop()` bỏ khung; hai kênh; **`close()` khi callback đang chạy**; hàng đợi đầy thì bỏ và đếm. | `git revert`. |
| **3b. Chia/ghép mảnh** | `FrameAssembler` (thuộc `FrameChannel`), `FrameSplitter`, khóa gửi giữ suốt FIRST..LAST, thống kê, giới hạn, hạn chờ. | ghép 3 mảnh có Length khác nhau đúng, bản ghép có Length = tổng VALUE; nhảy SEQ bị bỏ; SEQ không quay vòng; TID/MsgID đổi giữa chừng; quá `kMaxAssembledSize` (`14 + đã ghép + Length mảnh`); quá `kMaxFragments`; quá hạn 3 s (tính từ FIRST); FIRST giữa chừng thay phần cũ; MIDDLE mồ côi; mảnh rỗng (kể cả LAST) bị bỏ; mảnh `len != 14 + Length` bị bỏ; chia một bản tin 5 KB thành đúng số mảnh và ghép lại ra bản gốc; `sendFrame` lỗi giữa chừng làm hỏng cả bản tin; **hai thread cùng gửi 5 KB, mảnh không xen kẽ trên dây**; `close()` xóa phần ghép dở. | `git revert`. |

Giữa các bước hệ thống vẫn build được và chạy test của bước đó; chỉ bước 1 không tương thích ngược.

## 7. Còn phải hỏi bên FPGA (không giả định)

| # | Câu hỏi | Vì sao cần |
|---|---|---|
| 1 | Thuật toán `HEADER_CHECKSUM` (tổng modulo 256? XOR? bù hai?) và nó phủ các byte nào của 4 byte đầu | Chỉ ảnh hưởng driver, nhưng test giả lập khung GFP cần biết. |
| 2 | `PACKET_LENGTH` có tính header 5 byte và CRC 1 byte không (tài liệu nói "total length of the GFP frame") | Xác định `len` payload callback đưa lên. |
| 3 | CRC-8 phủ những byte nào: tài liệu ghi "toàn bộ DATA FIELD"; có gồm header không | Test và kiểm lỗi. |
| 4 | Bảng §4.3 bỏ sót **byte 3** (đánh số nhảy 0,1,2,4) và mô tả `TAG xxxyyyyy` (3 bit loại khung cũ: LUT config, LUT report, System config, System report, Update FW, Status, ACK). Nay không dùng TLV: bỏ hẳn các giá trị `FRAME_TYPE` kiểu cũ này, chỉ còn 0..3? | Tránh hai nghĩa của `FRAME_TYPE`. |
| 5 | 2 KB tính từ SOF tới CRC hay chỉ payload | Quyết `kMaxMsgSize` thực (2048 payload + 6 byte GFP?). |
| 6 | FPGA có sao chép MsgID reply và **TID 8 byte** từ request sang reply không | Điều kiện để `TidTable` khớp reply. |
| 7 | Thời gian thật của `SAVE_GPIO`, `CLEAR_GPIO`, `READ_GPIO`, và thời gian link rớt sau `RESET_SYSTEM` | Timeout theo lệnh. |
| 8 | Reply nhị phân đúng bảng mục 4.1 (STATUS đầu); `READ_MAX2871_DIE_ID` có STATUS không | Định dạng reply. |
| 9 | Hành vi khi CRC hỏng; hàng đợi gửi xuống; callback chạy trên thread nào | API mục 4.2. |
| 10 | Tên đúng `ADL4355` hay `ADL5205` | Tên MsgID và lớp. |
| 11 | `sendFrame` có gọi lồng được từ trong callback nhận không (nếu không chọn adapter (g)) | Heartbeat trả lời ngay trên thread nhận (`PeerMonitor.cpp:54-59`). |
| 12 | FPGA có tuân luật "mỗi kênh, mỗi chiều, một bản tin nhiều mảnh tại một thời điểm, không xen kẽ" ở cả hai chiều không | Khóa gửi và ghép tối đa một phần mỗi kênh dựa vào luật này. |
| 13 | Firmware có hỗ trợ heartbeat `0x1001/0x2001` trên kênh FPGA không | Quyết bật `PeerMonitor` cho kênh FPGA hay không. |

## 8. Review của Tú
(Tú chỉ đọc, trả báo cáo; Quân chép vào đây.) Kết luận: **Tú, 18/12/2026: Đạt có điều kiện; F1–F11; đã sửa vào bản này: F1 (mục 1.2, 4.1: router đóng dấu Length/SEQ, kiểm Length mọi transport, chọn nghĩa `14 + VALUE`, phương án kia ghi rõ), F2 (khóa gửi theo kênh, luật không xen kẽ, mục 4.3), F3 (hợp đồng và vòng gọi lại, mục 4.2), F4 (phương án (g), khuyến nghị (c)+(g)+(h), ghi chạm mô hình luồng), F5 (hợp đồng `close()`, RAII `tOnReceiveThread`, `FrameAssembler` thuộc `FrameChannel`), F6 (luật ghép, mục 4.1, 5.3, test 3b), F7 (trần compile-time, heap, mục 4.1), F8 (dòng G5, mục 5.3 và 5.6), F9 (bảng ảnh hưởng, trích dẫn), F10 (heartbeat, mục 5.3 và câu hỏi 13), F11 (SEQ không quay vòng, trần theo Length u16); phương án (h) và (i); kế hoạch bước 1, 2, 3a, 3b; câu hỏi FPGA 11-13. Còn mở cho Lang: nghĩa của Length (mục 5.6 điểm 1), F8/F17 (G5, điểm 2), thread nhận + hàng đợi (G2a, điểm 3).**

## 9. Quyết định của Lang (PO)
_(Lang điền, hoặc Quân ghi lại từ `/po-chot`: Duyệt phương án … / Sửa: … / Từ chối) — ghi ở `00_quan-ly/quyet-dinh.md` QĐ-xxx._
