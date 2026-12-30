# Đề xuất kiến trúc hệ thống: luồng nâng cấp firmware (bản đầu: thông luồng bản tin)

| | |
|---|---|
| Mã | KT-20261224-01 |
| Người viết | Dũng |
| Ngày | 24/12/2026 |
| Liên quan | QĐ-041 (Lang trả lời Q-008); phiếu `00_quan-ly/giao-viec/20261224-01-fw-update.md`; code nền `main` tại `8e3cbcb`; làm thẳng trên `main` (QĐ-030) |
| Trạng thái | **Đã duyệt** — Lang (PO), 24/12/2026, **QĐ-045** (Q-009): bản 5, điểm 7 theo phương án B, giả lập một máy. Câu 3 tạm theo khuyến nghị, câu 4 để mở (mục 8). Chưa có code |

Quy ước: **[QĐ-041]** = Lang đã chốt. **[GIẢ ĐỊNH]** = đội tạm chọn, Lang lật lại được. **[CẦN XÁC NHẬN: …]** = sự thật còn thiếu. Số đo nào không ghi nguồn đo là ước tính, chưa chạy.

## 1. Bối cảnh

### 1.1 Phạm vi

Lang cần client đẩy được một file lớn sang server, server kiểm file rồi áp dụng, và client biết kết quả. Bản đầu chỉ **thông luồng trao đổi bản tin** [QĐ-041].

| Trong phạm vi | Ngoài phạm vi bản đầu |
|---|---|
| Bản tin `FW_*`, phiên truyền, gửi lại, nối lại khi server còn sống | Ghi eMMC, chia slot, U-Boot: là stub sau `IFirmwareStore` |
| Kiểm cả file bằng một checksum | Chữ ký, xác thực người gửi (mục 5.4) |
| Không cho hạ cấp | `min_version` lưu bền, chống thay ảnh ngoài đường truyền |
| Client tự hỏi để biết đã nâng cấp chưa (mục 4.6) | Báo nguyên nhân hỏng sau khi khởi động lại |
| Chạy trên UDP | Endpoint SPI (đề xuất KT riêng) |
| Server vẫn phục vụ lệnh thiết bị | Nối tiếp phiên sau khi server khởi động lại |

### 1.2 Hiện trạng

```mermaid
flowchart LR
  subgraph CL["Client, 127.0.0.1:3399"]
    C1["Command lệnh thiết bị<br/>SetGpioCommand"]
  end
  subgraph SV["Server, 127.0.0.1:3388"]
    R["MessageRouter<br/>handler theo MsgID"]
    D["Responder lệnh thiết bị<br/>mỗi request một command"]
    HB["PeerMonitor<br/>trả lời heartbeat"]
    P["BlockingPool 4 thread<br/>chưa ai dùng cho lệnh thiết bị"]
  end
  C1 -- "0x11xx" --> R
  R --> D
  R --> HB
  D -- "0x21xx" --> C1
```

Hôm nay mỗi request tạo một command ngắn (`MessageRouter.h:77-89`), trả lời rồi dừng. Chưa có gì cho việc kéo dài nhiều phút, chưa có CRC-32 và chưa có hàm khởi động lại trong `platform/`, `server/`, `client/`, `m2m/`.

Những thứ dùng lại được, đã đọc trong code:

| Có sẵn | Chỗ | Dùng cho |
|---|---|---|
| `registerHandler`: handler nhận bản tin trên thread nhận | `MessageRouter.cpp:147`, `:299-303` | chuyển `FW_*` vào command phiên |
| `WorkerManagement::sendMessage(ref, msg, from)` | `worker.cpp:767-775` | như trên |
| `runBlocking`: chạy ở pool, đúng một trong hai kết quả hoặc quá hạn | `Context.h:44-65`, `worker.cpp:495-533` | ghi file, kiểm CRC, áp dụng |
| `sendReply(rsp, to, tid)`: trả lời sau, không cần ngay trong `onMessage` | `Context.h:39-42` | ACK sau khi job ghi xong |
| Reply đến muộn, TID đã hết hạn thì bị bỏ | `MessageRouter.cpp:290-292` | reply cũ không gây nhầm |
| Trần bản tin 2048 byte, chỉnh thấp hơn được lúc chạy | `MessageRouter.h:40-49`, `IEndpoint.h:12` | tính kích thước khối |

Ba ràng buộc rút ra từ code:

1. `Shutdown()` dừng pool và **chờ job đang chạy** (`worker.cpp:689`) rồi mới gọi `onShutdown` (`:691`). Command không kịp tự hủy job trong `onShutdown`, nên cờ hủy phải do app đặt trước `Shutdown()`.
2. Job quá hạn **không bị hủy**, vẫn chạy tới cùng (`Context.h:48`). Phiên mới không được đụng vào file khi job cũ còn chạy.
3. `Shutdown()` cấm gọi từ thread worker (`worker.cpp:668-673`). Command chỉ được **xin** khởi động lại; `main` mới là nơi dừng và khởi động lại.

### 1.3 Hình đích

```mermaid
flowchart LR
  subgraph CL["Board client"]
    CA["client.cpp"] --> CC["FwUpdateCommand<br/>đọc file, lái luồng, hỏi STATUS"]
  end
  subgraph NET["Transport thay được"]
    T["UDP bây giờ<br/>SPI sau này"]
  end
  subgraph SV["Board server"]
    R["MessageRouter"]
    G["Handler FW_*<br/>platform/messaging"]
    S["FwSessionCommand<br/>một phiên, sống suốt<br/>platform/command"]
    J["BlockingPool<br/>tối đa 1 job FW"]
    I["IFirmwareStore<br/>giao diện, platform/command"]
    F["FileFirmwareStore<br/>stub, server/"]
    M["main<br/>cờ khởi động lại"]
    D["Responder lệnh thiết bị<br/>không đổi"]
  end
  CC <--> T
  T <--> R
  R --> G
  G -- "sendMessage" --> S
  S -- "runBlocking" --> J
  J --> I
  I -.-> F
  S -- "xin khởi động lại" --> M
  R --> D
```

`FwSessionCommand` giữ toàn bộ trạng thái phiên và chỉ chạy trên worker của nó, nên không cần lock. Việc chạm file nằm sau `IFirmwareStore` và chỉ chạy ở pool. Khi có eMMC và U-Boot, chỉ thay lớp `FileFirmwareStore`; bản tin và command phiên giữ nguyên.

## 2. Vì sao đây là thay đổi kiến trúc mức hệ thống

- [ ] Ranh giới module/lớp: không đổi; `platform/command` vẫn không include `transport`/`messaging`
- [ ] Mô hình luồng/đồng thời: không đổi; không thêm thread, dùng worker và pool sẵn có
- [x] Mô hình tiến trình: tiến trình server tự khởi động lại theo lệnh từ client (bản đầu là stub)
- [ ] Cơ chế transport: không đổi. SPI sau này là đề xuất riêng
- [x] Định dạng bản tin và giao thức: thêm dải `0x12xx`/`0x22xx` và giao thức phiên
- [x] Thêm thành phần: `IFirmwareStore`, command phiên, command client, CRC-32 tự viết
- [ ] Cấu trúc build: không chạm `SUBDIRS`; các Makefile liên quan dùng `wildcard *.cpp` nên tự nhận file mới
- [x] Quyết định đã ghi trong tài liệu kiến trúc: **thứ tự dừng hệ thống** (`DESIGN-worker-event.md` §5.5, `ARCHITECTURE.md` §4.7) thêm một việc của app: đặt cờ hủy firmware giữa `MessageRouter::Stop()` và `WorkerManagement::Shutdown()`. Các quyết định ở DESIGN §11 không đổi

Các cổng khác:

| Cổng | Mục | Tình trạng |
|---|---|---|
| G1 | Tính năng mới, phạm vi bản đầu | Lang đã chốt phạm vi ở QĐ-041; các chọn lựa còn lại ở mục 8 |
| G2 a | Bốn ô đánh dấu ở trên | cần Lang duyệt đề xuất này |
| G4 | Thư viện ngoài | không chạm: CRC-32 tự viết, không cần thư viện mật mã |
| G5 | Không chữ ký, không xác thực người gửi | hoãn theo QĐ-041, rủi ro còn mở (mục 5.4) |

## 3. Các phương án

### 3.1 Cách truyền và đặt chỗ

| Phương án | Mô tả | Ưu | Nhược / rủi ro |
|---|---|---|---|
| (a) Không làm | Chép file bằng công cụ ngoài (scp, thẻ nhớ) | Không tốn công | Không dùng được khi hai board chỉ nối SPI; không đạt yêu cầu |
| (b) Giao thức `FW_*` trên khung bản tin sẵn có, một phiên sống suốt | Mục 4 | Chạy trên mọi transport; không đổi mô hình thread; server vẫn phục vụ lệnh | Một khối mỗi vòng nên tốc độ phụ thuộc độ trễ (mục 4.4) |
| (c) Như (b) nhưng mỗi `FW_DATA` tạo một command | Theo khuôn responder hiện có | Ít code khung | Trạng thái phiên phải để ở biến toàn cục có lock; hai khối có thể chạy ở hai worker và ghi đảo thứ tự. Loại |
| (d) Kênh riêng kiểu luồng byte (TCP) | Tách khỏi bản tin | Nhanh, có sẵn gửi lại | Không chuyển được sang SPI, trái QĐ-041 (4). Loại |
| (e) Dùng chia/ghép mảnh theo SEQ của header | Gửi bản tin lớn hơn 2 KB | Ít bản tin hơn | Phần chia/ghép chưa có (SEQ luôn 0, `MessageRouter.cpp:240`); mất một mảnh là mất cả bản tin. Loại |

### 3.2 Vị trí code

| Phương án | Ưu | Nhược |
|---|---|---|
| (p1) Bản tin, command, giao diện nằm trong module `platform` sẵn có; stub nằm trong `server/` | Client và server dùng chung bản tin; đúng khuôn lệnh thiết bị; không đổi build | `platform` có thêm một nghiệp vụ |
| (p2) Tất cả trong app | `platform` không đổi | Bản tin bị chép ở hai app; bộ test hiện chỉ gom `platform/*` |
| (p3) Module mới `platform/fwupdate` | Tách gọn | Đổi `SUBDIRS`; chưa đáng với khoảng mười file |

## 4. Khuyến nghị

**Phương án (b) + (p1)**, CRC-32 cho cả file, gửi từng khối và chờ ACK, và **phương án B ở mục 4.6** (version kèm `boot_id`) cho điểm 7 của Lang.

### 4.1 Luồng chính

```mermaid
sequenceDiagram
  participant C as Client
  participant S as Server (phiên)
  participant J as Pool + IFirmwareStore

  C->>S: FW_START ver v1, size, crc32
  Note over S: v1 phải lớn hơn v0, size trong giới hạn, không có phiên khác
  S->>J: begin(size)
  J-->>S: xong
  S-->>C: OK, session, chunk_max, next_offset = 0
  loop tới khi next_offset = size
    C->>S: FW_DATA session, offset, data
    S->>J: write(offset, bản sao data)
    J-->>S: xong
    S-->>C: OK, next_offset
    Note over C: Hết hạn thì gửi lại cùng offset
  end
  C->>S: FW_END session
  S-->>C: OK, state VERIFYING
  S->>J: đọc lại file, tính CRC-32
  J-->>S: khớp
  loop tới khi hết VERIFYING
    C->>S: FW_STATUS
    S-->>C: VERIFIED, hoặc FAILED + mã lỗi, kèm ver, boot_id, bản đang giữ
  end
  Note over C: Ghi lại v0, b0 từ reply VERIFIED
  C->>S: FW_APPLY ver v1, crc32
  Note over S: Chỉ áp dụng khi khớp file đang giữ
  S->>J: apply() (stub)
  J-->>S: xong
  S-->>C: OK, state APPLYING
  Note over S: Chờ 500 ms rồi xin main khởi động lại (stub)
  loop tới khi có kết luận hoặc quá hạn
    C->>S: FW_STATUS
    S-->>C: ver, boot_id, state
  end
```

So với luồng tham khảo của Lang: giữ nguyên khung START, DATA, END, APPLY, STATUS. Các chỗ khác:

- **Bỏ cờ `last`**: `offset + len == size` đã nói đủ; hai nguồn cho một sự thật có thể mâu thuẫn.
- **END trả `VERIFYING` ngay**, client hỏi STATUS: kiểm một file lớn có thể lâu hơn thời hạn của một request.
- **`sha256`, `sig` thay bằng `crc32`**; bỏ `target_slot` vì chưa chia slot.
- **Phiên bị hủy khi đang kiểm**: đang chờ VERIFIED mà STATUS trả CLOSING hoặc IDLE thì client kết luận "phiên đã bị hủy" và dừng.
- **Lấy mốc so sánh từ reply `VERIFIED`** ngay trước APPLY: `ver` và `boot_id` lúc đó là `v0`, `b0` (mục 4.6).
- **Không có CONFIRM** từ client (mục 4.6).

### 4.2 Trạng thái phiên phía server

```mermaid
stateDiagram-v2
  [*] --> IDLE
  IDLE --> OPENING: START hợp lệ
  OPENING --> RECEIVING: begin xong
  OPENING --> FAILED: begin lỗi hoặc quá hạn
  RECEIVING --> VERIFYING: END và next = size
  RECEIVING --> FAILED: ghi lỗi hoặc quá hạn
  OPENING --> CLOSING: ABORT
  RECEIVING --> CLOSING: ABORT, hoặc im lặng 60 s
  VERIFYING --> VERIFIED: CRC khớp
  VERIFYING --> FAILED: CRC sai, đọc lỗi, quá hạn
  VERIFIED --> APPLYING: APPLY
  VERIFYING --> CLOSING: ABORT
  VERIFIED --> CLOSING: ABORT, hoặc 2 phút không có APPLY
  CLOSING --> IDLE: job cũ đã trả về, discard xong hoặc lỗi
  APPLYING --> FAILED: apply lỗi hoặc quá hạn
  APPLYING --> [*]: khởi động lại
  FAILED --> OPENING: START mới, job cũ đã trả về
  FAILED --> CLOSING: ABORT
```

Mọi trạng thái nằm trong RAM; server khởi động lại thì về IDLE. Quy tắc:

| Bản tin | Xử lý |
|---|---|
| START | Theo bảng bên dưới |
| DATA `offset == next` | Ghi. Đang ghi dở đúng khối này thì không ghi lần hai, chỉ **thay TID chờ trả lời bằng TID mới nhất** |
| DATA `offset < next` | Không ghi, trả OK kèm `next_offset` |
| DATA `offset > next` | Không ghi, trả BAD_OFFSET kèm `next_offset` |
| END lặp lại | Trả trạng thái hiện tại, không kiểm lần hai |
| END khi `next < size` | INCOMPLETE kèm `next_offset` |
| APPLY `ver`, `crc32` | Ở VERIFIED: khớp file đang giữ thì áp dụng, không khớp thì APPLY_MISMATCH. Đang APPLYING: khớp thì trả OK, không áp dụng lần hai; không khớp thì APPLY_MISMATCH. Trạng thái khác: WRONG_STATE |
| ABORT (không tham số) | Hủy phiên hiện có, ai gửi cũng được. IDLE: trả OK. Ở OPENING, RECEIVING, VERIFYING, VERIFIED, FAILED: sang CLOSING và trả lời ngay. Đang CLOSING: trả OK. Đang APPLYING: WRONG_STATE |
| DATA, END sai `session` | NO_SESSION |

START ở từng trạng thái ("cùng file" là cùng `ver`, `size`, `crc32`):

| Trạng thái | Cùng file | File khác |
|---|---|---|
| IDLE | mở phiên mới | mở phiên mới |
| OPENING | không mở lần hai; thay TID và địa chỉ chờ trả lời bằng của request mới nhất | BUSY |
| RECEIVING | trả lại phiên, `next_offset`; nhận địa chỉ người gửi mới | BUSY |
| VERIFYING | trả lại phiên kèm `state`; client đi tiếp từ STATUS | BUSY |
| VERIFIED (đang đợi APPLY) | từ chối với WAIT_APPLY, kèm `state`, version và CRC-32 của file đang giữ | như bên trái |
| APPLYING, CLOSING | BUSY | BUSY |
| FAILED | mở phiên mới; job cũ chưa trả về thì BUSY | như bên trái |

**CLOSING** tồn tại vì job đang chạy không hủy được: `discard()` chạy ngay sẽ thành job thứ hai chạm cùng file. Phiên chờ job trả về rồi mới `discard`. Nếu job đó đã quá hạn thì không còn sự kiện nào báo về, nên phiên xem lại `jobRunning` mỗi 1 s bằng timer. `discard` lỗi, quá hạn hoặc không xếp được vào pool thì ghi log và vẫn về IDLE khi `jobRunning` đã hạ; file tạm còn sót không sao vì `begin` ghi đè.

**Đang đợi APPLY** (QĐ-042, QĐ-043): server giữ file đã kiểm trong 2 phút kể từ lúc vào VERIFIED. Hết 2 phút không có APPLY thì xóa file và về IDLE; START hay STATUS không kéo dài hạn này. Trong lúc đợi, mọi START bị từ chối với WAIT_APPLY, không kèm `session`. Client so version và CRC với file của mình:

- trùng: hỏi STATUS một lần để lấy mốc `v0`, `b0` (mục 4.6), rồi gửi APPLY;
- khác: báo người vận hành chọn APPLY bản đang giữ, hoặc ABORT rồi START lại từ đầu. Client không tự ABORT.

APPLY mang version và CRC để client định nâng bản khác không áp dụng nhầm file đang giữ. ABORT không cần tham số, vì đã quyết hủy thì hủy luôn. Sau ABORT, client chỉ gửi START khi đã nhận reply ABORT hoặc thấy STATUS báo IDLE, để chính gói ABORT gửi lại của nó không hủy phiên mới.

Mỗi lần **mở phiên mới** cách lần trước ít nhất 5 s [GIẢ ĐỊNH], sớm hơn thì BUSY. Client gặp BUSY thì thử lại mỗi 2 s, bỏ cuộc sau 3 phút, đủ để chờ một phiên bỏ dở hết hạn. WAIT_APPLY không phải BUSY: client không thử lại mà xử lý như trên. START bị BUSY không làm mới hạn im lặng của phiên đang có. START trả lại phiên cũ không bị giới hạn 5 s.

**Client nhận NO_SESSION khi đang truyền:** sau START thành công client hỏi STATUS một lần để nhớ `boot_id`; gặp NO_SESSION thì hỏi lại. `boot_id` đổi là server đã khởi động lại: START lại. `boot_id` không đổi là phiên bị hủy hoặc hết hạn: chỉ tự START lại **một lần**, lần sau thì dừng và báo người vận hành. Nếu không, client vừa bị ABORT sẽ giành lại phiên mãi.

Vì sao phải thay TID: mỗi lần client gửi lại là một TID mới, TID cũ đã hết hạn ở client. Trả lời theo TID cũ thì router phía client bỏ gói (`MessageRouter.cpp:292`) và client mất thêm một vòng chờ.

Kiểm biên trước khi dùng dữ liệu mạng, viết theo cách không tràn số: `len > 0 && len <= chunk_max && offset <= size && len <= size - offset`.

### 4.3 Bản tin (mức HLD; bố trí byte để LLD)

Dùng header 14 byte sẵn có, big-endian. Dải `0x12xx`/`0x22xx` chưa ai dùng trong code.

| Request | MsgID | Trường | Reply | Trường sau `status u8, err u8` |
|---|---|---|---|---|
| FW_START | `0x1201` | ver u32, size u32, crc32 u32 | `0x2201` | session u64, chunk_max u16, next_offset u32, state u8, held_ver u32, held_crc u32 |
| FW_DATA | `0x1202` | session u64, offset u32, data | `0x2202` | next_offset u32 |
| FW_END | `0x1203` | session u64 | `0x2203` | next_offset u32, state u8 |
| FW_APPLY | `0x1204` | ver u32, crc32 u32 | `0x2204` | state u8 |
| FW_STATUS | `0x1205` | không có | `0x2205` | ver u32, boot_id u32, state u8, next_offset u32, size u32, held_ver u32, held_crc u32 |
| FW_ABORT | `0x1206` | không có | `0x2206` | state u8 |

- **Reply lỗi vẫn mang đủ các trường.** `DeviceReply` không cho điều này: STATUS khác 0 thì Length phải bằng 1 (`DeviceReply.cpp:19-20`). Vì vậy có lớp cơ sở `FwReply` riêng.
- **`held_ver`, `held_crc`** là version và CRC-32 của file trong phiên hiện có, bằng 0 khi IDLE. `session` trong reply START chỉ có giá trị khi trả OK; STATUS và mọi reply từ chối không tiết lộ nó.
- **Mã lỗi:** NONE, BAD_VALUE, BUSY, WAIT_APPLY, APPLY_MISMATCH, NO_SESSION, WRONG_STATE, BAD_OFFSET, BAD_LENGTH, INCOMPLETE, TOO_LARGE, NO_SPACE, OLD_VERSION, SAME_VERSION, CRC_MISMATCH, STORE_FAIL, STORE_TIMEOUT.
- **Version** là u32, so sánh như số nguyên không dấu, đóng gói `major(8).minor(8).patch(16)` [GIẢ ĐỊNH].
- **session** là u64 ngẫu nhiên từ `secureRandom32()` (`platform/worker/SecureRandom.h:8`), chỉ có trong DATA và END, dùng để loại gói của phiên cũ. Nó không thay cho xác thực.
- SEQ của header không mượn làm số khối: router luôn ghi 0 khi gửi.

**Checksum: chốt CRC-32 (đa thức IEEE 802.3), tính trên cả file.** Lý do: phát hiện tốt lỗi truyền và lỗi ghi; tự viết khoảng 40 dòng, không cần thư viện (không chạm G4); `crc32` có sẵn trong zlib, Python và lệnh `crc32` của U-Boot nên đối chiếu được bằng công cụ ngoài. Cộng dồn byte thì không thấy khối bị đổi chỗ; CRC-8 bỏ sót khoảng 1/256 lỗi; SHA-256 chỉ cần khi có chữ ký. CRC-32 chỉ chứng minh file server nhận giống file client gửi. Nó **không** chống sửa đổi cố ý, không chứng minh file đúng sản phẩm, cũng không chứng minh file đúng là `ver` đã khai.

**Version bằng bản đang chạy:** khuyến nghị **từ chối với mã riêng SAME_VERSION** [GIẢ ĐỊNH Q-009]. Client coi đó là "đã ở bản này rồi", nên chạy lại client sau khi nâng cấp xong là vô hại. Cho phép ghi đè cùng version thì về sau không thể biết đã nâng cấp hay chưa nếu chỉ nhìn version. Khi cần cài lại để sửa bản hỏng, thêm một cờ `force` ở đợt sau.

### 4.4 Kích thước khối, tốc độ, không phụ thuộc UDP

**Chỗ duy nhất phụ thuộc transport là trần khung.** `chunk_max = min(cấu hình, trần bản tin − 14 − 12)`, trong đó 14 là header và 12 là `session + offset`. App lấy `MessageRouter::maxMsgSize()` rồi truyền vào command phiên, vì `platform/command` không được include `messaging`. Client dùng số nhỏ hơn giữa `chunk_max` và trần của chính nó.

| Khối | Khi nào |
|---|---|
| 1024 byte | mặc định |
| 1446 byte | tối đa không bị phân mảnh IP với MTU 1500 (1500 − 20 − 8 − 14 − 12) |
| 2022 byte | tối đa với trần 2048 hiện tại (2048 − 14 − 12) |
| nhỏ hơn | SPI có khung ngắn: hạ `setMaxMsgSize`. Khi một tiến trình có hai kênh với trần khác nhau thì cần trần theo từng endpoint; để đề xuất SPI |

Giao thức chỉ đòi transport một điều: **một khung hoặc tới nguyên vẹn, hoặc mất**. Mất, lặp và đảo thứ tự đều đã được xử lý. UDP có checksum riêng; SPI không có, nên endpoint SPI sau này phải tự kiểm khung (có CRC khung). Nếu không, một bit sai chỉ lộ ra ở bước CRC cuối và phải truyền lại cả file. Phương án khác là thêm CRC cho từng `FW_DATA`; chưa chọn, vì khung hỏng ảnh hưởng mọi bản tin chứ không riêng firmware.

**Kiểm lại phép tính.** 32 MiB / 1024 = 32 768 khối; 300 s / 32 768 = 9,2 ms mỗi vòng, đúng với số của Long. Nhưng 5 phút là cho cả quá trình, nên tôi dành 240 s để truyền, 60 s cho kiểm, áp dụng và khởi động lại [GIẢ ĐỊNH]. Ngân sách thật là **7,3 ms mỗi vòng**. Kích thước file tối đa truyền được trong 240 s, khi không mất gói:

| Một vòng (gửi, ghi, ACK) | khối 1024 | khối 1446 | khối 2022 |
|---|---|---|---|
| 1 ms | 234 MiB | 331 MiB | 463 MiB |
| 2 ms | 117 MiB | 166 MiB | 231 MiB |
| 5 ms | 47 MiB | 66 MiB | 93 MiB |
| 10 ms | 23 MiB | 33 MiB | 46 MiB |

Mất gói tốn hơn nhiều so với độ trễ, vì mỗi lần mất phải chờ hết hạn. File 32 MiB, vòng 2 ms:

| Tỷ lệ vòng bị mất | hạn chờ ACK 500 ms | hạn chờ ACK 3 s |
|---|---|---|
| 0,1 % | 82 s | 164 s |
| 1 % | 229 s | 1049 s |

Vì vậy hạn chờ ACK của `FW_DATA` là **500 ms**, không dùng chung 3 s.

**Kết luận: bản đầu không cần cửa sổ.** Stop-and-wait đủ cho file cỡ vài chục MiB nếu một vòng dưới khoảng 5 ms. Phải đo một vòng thật ở bước 4. Nếu thiếu, tăng khối trước, rồi mới thêm cửa sổ; `next_offset` vốn là ACK cộng dồn nên thêm cửa sổ không phải đổi định dạng bản tin.

[CẦN XÁC NHẬN: kích thước file firmware lớn nhất dự kiến; tốc độ clock SPI, khung SPI tối đa, và board nào là master. Nếu server là slave thì ACK phải chờ master tới đọc, độ trễ này cộng vào từng vòng.]

### 4.5 Luật thực thi phía server

- Một `FwSessionCommand` tạo lúc khởi động, không bao giờ trả `CMD_STOP`, và tự bắt mọi exception. Nếu nó dừng, bản tin `FW_*` bị bỏ im lặng: `sendMessage` trả `true` không có nghĩa command còn sống (`worker.h:205-206`).
- Mỗi lúc tối đa **một job**. Lambda giữ bản sao dữ liệu, `shared_ptr` tới store và tới khối điều khiển; không giữ `this`. `next_offset` chỉ tăng trong `onJobResult`.
- Token `jobRunning` nằm trong lambda. **Hàm job tự hạ cờ khi đã xong việc với file, ngay trước khi trả kết quả**; destructor của token chỉ lo trường hợp job bị bỏ khỏi hàng đợi hoặc ném exception. Không dựa vào destructor cho đường thường: kết quả được gửi về worker (`worker.cpp:523`) trước khi pool hủy lambda (`BlockingPool.cpp:102`), nên worker có thể nhận khối kế khi cờ còn bật. `BlockingFn` là `std::function` (`JobResult.h:24`) nên token phải là `shared_ptr`.
- Job quá hạn: phiên sang FAILED với STORE_TIMEOUT; START trả BUSY tới khi `jobRunning` hạ.
- Cờ hủy là atomic. Thứ tự dừng của app thành: `MessageRouter::Stop()`, **đặt cờ hủy**, `WorkerManagement::Shutdown()`, `MessageRouter::Close()`. Job kiểm CRC đọc từng đoạn 64 KiB và xem cờ giữa các đoạn.
- Lệnh thiết bị chạy bình thường: firmware chiếm nhiều nhất 1 trong 4 thread pool, callback của phiên chỉ kiểm trường và chép tối đa 2 KB.
- Không ghi log từng khối; chỉ ghi khi đổi trạng thái và mỗi 10 %. Log do bản tin từ ngoài kích ra phải giới hạn tần suất (DESIGN §7).

| Thời hạn [GIẢ ĐỊNH] | Giá trị |
|---|---|
| Client chờ ACK `FW_DATA` | 500 ms, gửi lại tối đa 10 lần rồi START lại; bỏ cuộc khi 60 s không tiến thêm |
| Client chờ START / END / APPLY / STATUS | 3 s / 3 s / 5 s / 1 s |
| Job begin / write / verify / apply / discard ở server | 10 s / 5 s / 60 s / 10 s / 5 s |
| Phiên im lặng khi đang nhận / đợi APPLY sau VERIFIED | 60 s / 2 phút |

### 4.6 Điểm 7 của Lang: client biết đã nâng cấp chưa bằng cách nào

> "Sau khi nâng cấp thì client tự hỏi để biết nâng cấp chưa nhé, chứ thiết bị cũng chỉ biết nó đang ở version nào thôi, bạn hãy thảo luận vấn đề này."

Hướng của Lang đúng và đủ làm nền: **client giữ đích `v1`, hỏi thiết bị đang chạy gì, rồi tự kết luận.** Thiết bị không cần nhớ là nó vừa được nâng cấp. Câu hỏi còn lại là chỉ với version thì client nhầm ở đâu.

#### Client nhìn thấy gì

`v0`, `b0` là version và `boot_id` trong reply STATUS báo VERIFIED ngay trước APPLY; `v1` là version của file. Không lấy `b0` từ trước START: server có thể khởi động lại giữa lúc truyền, khi đó `b0` đã cũ và client sẽ báo sai là không lên được bản mới.

| Tình huống | Chỉ có version | Thêm `boot_id` |
|---|---|---|
| (a) Đã chạy bản mới | `v1`: rõ | `v1`, `boot_id` khác `b0`: rõ |
| (b) Chưa khởi động lại xong, tiến trình cũ còn trả lời | `v0`: **lẫn với (c)** | `v0`, `b0`: rõ là chưa khởi động lại |
| (b') Đang khởi động lại | im lặng: lẫn với (d) | im lặng: lẫn với (d) |
| (c) Đã khởi động lại nhưng vẫn bản cũ | `v0`: **lẫn với (b), (e)** | `v0`, `boot_id` khác `b0`: rõ là không lên được bản mới |
| (d) Không bao giờ trở lại | im lặng tới quá hạn | im lặng tới quá hạn |
| (e1) Reply APPLY mất, server đã áp dụng | tự thành (a), (b) hoặc (c) | như bên trái |
| (e2) Request APPLY mất, server chưa làm gì | `v0`: **lẫn với (b), (c)** | `v0`, `b0`, state VERIFIED: gửi lại APPLY |

Hai điều rút ra:

- **(b') và (d) không phân biệt được bằng bất kỳ trường nào**, vì thiết bị không trả lời. Chỉ có thời hạn. Quá hạn thì kết luận là "không liên lạc được", không phải "nâng cấp thất bại".
- **Mất reply APPLY không phải là thất bại.** Client gửi lại APPLY vài lần, sau đó hỏi STATUS. STATUS mới là câu trả lời cuối.

#### Thông tin thêm tối thiểu

| Ứng viên | Cần lưu bền? | Nhận xét |
|---|---|---|
| `state` trong RAM | không | Đã có trong luồng của Lang. Sau khởi động lại về IDLE, nhưng phiên hết hạn cũng về IDLE nên không chứng minh được đã khởi động lại |
| Thời gian chạy (uptime) | không | Nhỏ hơn thời gian từ lúc gửi APPLY thì đã khởi động lại. Phải so hai đồng hồ, dễ sai ở biên |
| **`boot_id`: số u32 ngẫu nhiên, sinh một lần khi tiến trình khởi động** | **không** | So bằng hoặc khác, không cần đồng hồ. Xác suất trùng 1/2^32 |
| Bộ đếm số lần khởi động | có | Biết thêm số lần thử, nhưng phải ghi flash mỗi lần khởi động |
| Kết quả nâng cấp gần nhất | có | Cách duy nhất để biết **vì sao** không lên được bản mới |

#### Các phương án

**Phương án A: chỉ so version (đúng nguyên ý Lang).** Client hỏi tới khi thấy `v1` hoặc hết hạn.
- Đúng ở kết cục cuối: thấy `v1` là đã nâng cấp; hết hạn mà vẫn `v0` là chưa.
- Kịch bản kém: thiết bị quay lui về `v0` sau 20 s, client vẫn phải chờ đủ 120 s mới dám báo hỏng, và không nói được là "chưa khởi động lại" hay "đã khởi động lại nhưng vẫn bản cũ". Người vận hành phải tự dò.

**Phương án B: version + `boot_id` (khuyến nghị).** Như A, thêm một trường 4 byte trong reply STATUS.
- Thiết bị không thêm logic: sinh một số khi khởi động, trả nguyên số đó.
- Biết hỏng ngay khi thiết bị trở lại, và nói đúng tình huống.
- Kịch bản còn hở: không biết nguyên nhân hỏng; client khởi động lại giữa chừng thì mất `b0`. Khi đó client đọc STATUS: `v1` là xong, `v0` thì chạy lại từ START. Không cần lưu gì ở client.

**Phương án C: B + lưu bền kết quả gần nhất và trạng thái TESTING/CONFIRMED.**
- Biết cả nguyên nhân và biết bản mới đã được chốt chưa.
- Cần chỗ lưu bền và cần biến môi trường của U-Boot, cả hai chưa có. Thêm khả năng lưu hỏng, phải xử lý riêng.

**Khuyến nghị B.** C là phần mở rộng khi có U-Boot thật: thêm trường vào STATUS, cách client hỏi không đổi. Nếu Lang muốn đúng A thì bỏ trường `boot_id`; phần còn lại của thiết kế không đổi.

#### Cách client hỏi

```mermaid
flowchart TD
  A["APPLY: có reply khác MISMATCH,<br/>hoặc hết 3 lần gửi"] --> Q["Hỏi FW_STATUS mỗi 2 s,<br/>chờ reply 1 s"]
  Q --> D{"Quá 120 s?"}
  D -- "chưa, không có reply" --> Q
  D -- "chưa, có reply" --> V{"boot_id = b0?"}
  V -- "có" --> W{"state?"}
  A -- "APPLY_MISMATCH" --> MM["SERVER GIỮ BẢN KHÁC"]
  W -- "VERIFIED, APPLYING:<br/>held_ver, held_crc khác file mình" --> MM
  W -- "APPLYING, đúng file" --> Q
  W -- "VERIFIED, đúng file,<br/>còn lượt" --> A2["Gửi lại APPLY"]
  A2 --> Q
  W -- "FAILED" --> E1["ÁP DỤNG LỖI + mã lỗi"]
  W -- "còn lại" --> E2["CHƯA ÁP DỤNG"]
  V -- "không" --> H{"Giữ nguyên ver và<br/>boot_id suốt 10 s?"}
  H -- "chưa" --> Q
  H -- "có, ver = v1" --> OK["ĐÃ NÂNG CẤP"]
  H -- "có, ver khác v1" --> NG["KHÔNG LÊN ĐƯỢC BẢN MỚI,<br/>đang chạy ver"]
  D -- "rồi" --> L{"Reply trong<br/>10 s cuối?"}
  L -- "không có" --> LOST["KHÔNG LIÊN LẠC ĐƯỢC"]
  L -- "có, boot_id = b0" --> NR["CHƯA KHỞI ĐỘNG LẠI"]
  L -- "có, boot_id khác b0" --> K{"Đã thấy mấy<br/>boot_id mới?"}
  K -- "một" --> X["Hỏi tiếp cho đủ 10 s<br/>rồi kết luận theo ver"]
  K -- "từ hai" --> UN["KHÔNG ỔN ĐỊNH,<br/>khởi động lặp"]
```

- Hỏi mỗi 2 s, thời hạn chung 120 s tính từ APPLY [GIẢ ĐỊNH]. Thời hạn phải dài hơn trường hợp xấu nhất: bootloader thử bản mới đủ số lần rồi quay về bản cũ. [CẦN XÁC NHẬN: board khởi động mất bao lâu.] Với 120 s, trường hợp xấu nhất vượt mốc 5 phút; mốc 5 phút tính cho lần nâng cấp trơn tru.
- Khi hết hạn chỉ xét reply trong 10 s cuối: server có thể trả lời STATUS trong 500 ms trước khi khởi động lại rồi không trở lại nữa, reply đó không nói lên hiện tại.
- Bản mới lên sát hạn (ví dụ giây 115) thì chờ nốt cho đủ 10 s, tức tối đa khoảng 130 s, rồi mới kết luận. Trong lúc chờ mà mất reply thì là không liên lạc được; `boot_id` lại đổi thì là khởi động lặp.
- APPLY_MISMATCH thì kết luận ngay, không hỏi tiếp: client khác có thể áp dụng một file cùng version nhưng khác CRC, lúc đó thấy `v1` với `boot_id` mới không có nghĩa là file của mình đã được cài.
- `b0` kèm FAILED hoặc IDLE thì kết luận ngay, không chờ hết hạn.
- Chờ thêm 10 s rồi mới kết luận theo `boot_id` mới, vì bản mới có thể chạy được vài giây rồi chết và quay lui.
- Reply STATUS cũ đến trễ không gây nhầm: mỗi lần hỏi có TID riêng, TID hết hạn thì reply bị bỏ.
- Không dùng `PeerMonitor` để kết luận: mặc định phải hụt 3 nhịp, mỗi nhịp cách nhau 5 s (`PeerMonitor.h:20-24`), nên một lần khởi động nhanh có thể không bị thấy. Nó hợp để hiển thị online/offline.

#### Ai chốt bản mới khi không có CONFIRM

Mục này là hướng cho **giai đoạn có U-Boot**; bản đầu không có code nào cho nó. Với kiểu "boot thử, hỏng thì quay lui", phải có ai đó nói "bản này chạy tốt". Khuyến nghị: **thiết bị tự chốt khi đủ cả hai điều kiện**:

1. bản mới đã chạy liên tục ít nhất N giây (N không quá 10 s, khoảng client chờ ở trên);
2. sau đó nhận được một `FW_STATUS` mang đúng `boot_id` hiện tại, tức là client đã nhận được reply của chính lần khởi động này.

- Chốt ngay ở STATUS đầu tiên là quá sớm: bản mới có thể chết sau vài giây, lúc đó đã hết đường quay lui. Chốt chỉ theo thời gian cũng không đủ: bản mới hỏng SPI vẫn tự chốt và thiết bị mất liên lạc.
- Client không thêm bước: lần hỏi ngay sau 10 s, vốn dùng để kết luận, cũng là lần làm thiết bị chốt. Khi đó `FW_STATUS` request có thêm trường `boot_id`; bản đầu chưa có trường này.
- Đánh đổi: không ai hỏi mà thiết bị khởi động lại quá số lần cho phép thì bootloader quay về bản cũ, dù bản mới tốt.

### 4.7 `IFirmwareStore` và stub trên PC

| Hàm | Gọi từ | Stub `FileFirmwareStore` |
|---|---|---|
| `begin(size)` | pool | tạo file tạm trong thư mục cấu hình, ghi đè file cũ nếu còn; báo NO_SPACE khi thiếu chỗ |
| `write(offset, data)` | pool | ghi tại `offset` |
| `verify(size, crc32, cancel)` | pool | `fsync`, đọc lại từ đĩa, tính CRC-32 |
| `apply(ver)` | pool | đổi tên file tạm thành `current.img`, ghi `ver` vào `running.version` |
| `discard()` | pool | xóa file tạm |
| `runningVersion()` | `main`, trước khi có worker | đọc `running.version`, chưa có thì lấy số trong cấu hình |

Mỗi hàm trả một mã kết quả, không ném exception. File tạm có tên cố định, quyền 0600, trong thư mục chỉ root ghi được.

**Khởi động lại (stub):** command gọi một hook do app truyền vào; hook chỉ đặt cờ atomic. `main` thấy cờ thì dừng theo đúng thứ tự ở mục 4.5 rồi `execv` lại chính nó. Tiến trình mới có `boot_id` mới và đọc `running.version`, nên client thấy đúng như sau một lần khởi động thật. Vòng lặp `main` hiện ngủ 1 s mỗi lần (`server.cpp:55-57`), nên khởi động lại trễ tối đa thêm 1 s, chấp nhận được.

**Giả lập lỗi** qua mục `[fwupdate]` của file ini, để thử mục 4.6 trên PC: `stub_apply = ok | keep_old | no_restart | exit`, lần lượt ứng với (a), (c), chưa khởi động lại, và (d).

## 5. Ảnh hưởng

### 5.1 File dự kiến

| Chỗ | File | Chủ |
|---|---|---|
| `platform/utils` | `crc32.{h,cpp}` | Hưng |
| `platform/message` | `FwMsgIds.h`, `FwRequests.{h,cpp}`, `FwReplies.{h,cpp}` | Long |
| `platform/command` | `IFirmwareStore.h`, `FwSessionCommand.{h,cpp}` | Hưng |
| `platform/command` | `FwUpdateCommand.{h,cpp}` (client) | Long |
| `platform/messaging` | `FwUpdateMessages.{h,cpp}`: đăng ký bản tin và handler | Long |
| `server/` | `FileFirmwareStore.{h,cpp}`, sửa `server.cpp`, ini mẫu | Long |
| `client/` | sửa `client.cpp`: nhận đường dẫn file và version | Long |
| `tests/` | `fw_*_test.cpp`; `tests/Makefile` thêm một nguồn ngoài `platform` là `server/FileFirmwareStore.cpp` | Vân |

### 5.2 Tương thích và build

Chỉ thêm, không đổi API công khai hay bản tin cũ. Server cũ nhận `FW_*` thì bỏ gói (`droppedNoHandler`) và client thấy quá hạn. Không chạm `SUBDIRS`, không thêm thư viện.

### 5.3 Tài liệu sửa sau khi Lang duyệt

`ARCHITECTURE.md` §4.5 (dải MsgID), §4.7 (cờ hủy trong thứ tự dừng), §6 (app); `DESIGN-worker-event.md` §5.5 (cùng việc). Đã sửa ngày 24/12/2026 theo QĐ-045; phần mô tả thành phần nằm ở `ARCHITECTURE.md` §4.9 (mới).

### 5.4 Rủi ro bảo mật còn mở (G5), hoãn theo QĐ-041

| Rủi ro | Hậu quả |
|---|---|
| Không chữ ký; CRC-32 không chống sửa cố ý | Ai gửi được gói tới server thì cài được phần mềm tùy ý, chạy bằng root (QĐ-038) |
| Không xác thực người gửi | Người lạ chiếm phiên, hủy phiên, hoặc xin khởi động lại |
| Reply không kiểm nguồn: `TidTable::find` chỉ tra theo TID (`TidTable.h:22`) | Reply giả, nếu đoán được TID, làm client kết luận sai |
| Version và CRC không bí mật, ABORT không cần tham số | Ai gửi được gói cũng APPLY hoặc ABORT được file của client khác |
| Gói ABORT lặp hoặc đến trễ (Lang chấp nhận, QĐ-043) | Có thể hủy nhầm phiên mới. Nếu đang truyền: client nhận NO_SESSION, tự START lại một lần (mục 4.2), mất phần đã truyền. Nếu đang kiểm hoặc đợi APPLY: client dừng và báo phiên đã bị hủy |
| Lặp START/ABORT | Mỗi vòng là một lần `begin()`, sau này là một lần xóa eMMC (mòn flash); log bị kích từ ngoài. Bản đầu giảm bằng cách giới hạn 5 s một lần mở phiên và giới hạn log, không chặn hẳn |
| Về sau, ai gửi được `FW_STATUS` đúng `boot_id` cũng làm thiết bị chốt bản mới | `boot_id` lấy được bằng cách hỏi, nên chỉ chứng minh kênh hai chiều còn sống, không chứng minh người hỏi là client thật |
| Chống hạ cấp chỉ dựa vào version do client khai | Khai version cao cho một ảnh cũ là qua được |

**Phải làm lại phần này trước khi** xảy ra một trong hai việc: (1) server mở cổng ngoài `127.0.0.1`, hiện đang ghi cứng ở `server.cpp:45`; (2) chạy trên thiết bị thật với `IFirmwareStore` ghi flash thật. Lưu ý (1) xảy ra ngay khi giả lập trên **hai máy** qua mạng, nên cần Lang quyết trước lúc đó. Kênh SPI nối thẳng hai board thì rủi ro thấp hơn, nhưng vẫn cần chữ ký nếu file firmware đi qua tay bên khác.

Bản đầu vẫn có: kiểm biên, giới hạn `size` tối đa (cấu hình, mặc định 128 MiB [GIẢ ĐỊNH]), một phiên toàn thiết bị, hủy phiên im lặng.

### 5.5 Việc để LLD xử lý

- `size = 0` bị từ chối với BAD_VALUE.
- `chunk_max` có sàn: `setMaxMsgSize` cho hạ tới đúng 14 byte (`MessageRouter.cpp:211`), khi đó không còn chỗ cho dữ liệu. Dưới sàn thì không bật tính năng và ghi lỗi lúc khởi động.
- `runBlocking` trả 0 (pool đầy hoặc đã dừng) thì phiên sang FAILED ngay, không kẹt ở OPENING, VERIFYING hay APPLYING. Ở CLOSING thì theo mục 4.2: về IDLE.
- APPLYING có hạn ở server, phòng khi khởi động lại không xảy ra; hết hạn thì FAILED.
- Client xét `ver = v1` trước khi xét `boot_id`.

## 6. Kế hoạch chuyển đổi

Làm trên `main`, mỗi bước build được và app cũ vẫn chạy. Mỗi bước 10 hoặc 11 ca test, chỉ chạy các ca đó.

**Bước 1: CRC-32 và bản tin.** Chưa đăng ký vào app.
1. CRC-32 của "123456789" là `0xCBF43926`. 2. CRC tính từng đoạn bằng tính một lần. 3. CRC của dữ liệu rỗng. 4. START mã hóa rồi giải mã khớp. 5. DATA khối 1 byte. 6. DATA khối 2022 byte. 7. DATA thiếu trường bị từ chối. 8. Reply lỗi vẫn mang `next_offset`. 9. STATUS khớp mọi trường. 10. Bản tin thừa byte bị từ chối.

**Bước 2: phiên phía server với store giả trong RAM.**
1. Trọn luồng tới VERIFIED. 2. Khối lặp không ghi lần hai. 3. Khối vượt trước trả BAD_OFFSET kèm `next_offset`. 4. Biên: `len` 0, vượt `size`, offset gần 2^32. 5. Version nhỏ hơn và bằng bị từ chối, đúng mã. 6. START theo bảng ở mục 4.2: cùng file ở OPENING, RECEIVING, VERIFYING; khác file trả BUSY; ở VERIFIED trả WAIT_APPLY kèm version, CRC và không có `session`. 7. CRC sai thì FAILED, APPLY bị từ chối. 8. Job ghi quá hạn: BUSY tới khi job trả về. 9. ABORT không tham số hủy được ở mọi trạng thái trừ APPLYING, ở IDLE trả OK; khi đang ghi: `discard` chỉ chạy sau khi ghi xong; phiên im lặng, hoặc VERIFIED quá 2 phút không có APPLY, cũng đi đường này. 10. APPLY sai version hoặc sai CRC bị từ chối, file vẫn giữ; APPLY đúng gửi hai lần chỉ áp dụng một lần, reply đi trước hook. 11. Dừng hệ thống khi đang kiểm CRC thì thoát nhanh nhờ cờ hủy.

**Bước 3: command phía client, chạy với kênh giả bỏ gói được.**
1. Trọn luồng. 2. Mất request DATA. 3. Mất ACK. 4. NO_SESSION giữa chừng: `boot_id` không đổi thì chỉ START lại một lần rồi dừng; STATUS báo IDLE khi đang kiểm thì báo phiên bị hủy. 5. OLD_VERSION dừng ngay; SAME_VERSION báo đã ở bản này; WAIT_APPLY trùng file thì đi tiếp APPLY, khác file thì báo người vận hành. 6. Mất reply APPLY vẫn kết luận đúng; APPLY_MISMATCH thì báo server giữ bản khác. 7. `v1` với `boot_id` mới: đã nâng cấp. 8. `v0` với `boot_id` mới: không lên được. 9. `boot_id` cũ: APPLYING tới quá hạn là chưa khởi động lại, FAILED thì báo ngay. 10. Reply `b0` rồi im lặng tới quá hạn: không liên lạc được. 11. Server khởi động lại giữa lúc truyền rồi APPLY bị mất: gửi lại APPLY, không báo hỏng.

**Bước 4: stub file, nối vào `server`/`client`, chạy thử trên PC.**
1. Store ghi rồi đọc lại khớp. 2. Thư mục không ghi được trả lỗi. 3. `verify` thấy file bị sửa. 4. `apply` đổi `running.version`. 5. `discard` xóa file tạm. 6. Truyền 32 MiB qua UDP loopback, so CRC, ghi lại thời gian một vòng. 7. SET_GPIO vẫn được trả lời trong lúc truyền. 8. `keep_old`. 9. `exit`. 10. Tắt server giữa lúc truyền rồi bật lại, client truyền lại từ đầu và xong.

Bước 1 xong thì bước 2 và 3 làm song song được (khác file). **Quay lui:** gỡ phần đăng ký ở `server.cpp` là tắt tính năng; từng bước `git revert` được. Endpoint SPI, eMMC/U-Boot và chữ ký là các đề xuất sau.

## 7. Review của Tú

Tú, 24/12/2026, hai vòng, chỉ đọc. Kết luận: **Đạt có điều kiện**, trình Lang được sau khi sửa N1, N2. Không có phát hiện mức Cao. Vòng 1 (T1–T9) đã đóng ở bản 2; vòng 2 (N1–N4) sửa ở bản 3.

| Mã | Mức | Nội dung | Xử lý |
|---|---|---|---|
| T1 | TB | Cờ `jobRunning` còn bật khi kết quả đã về worker | Sửa, mục 4.5 |
| T2 | TB | ABORT làm `discard` chạy song song `write` | Sửa, mục 4.2: thêm CLOSING |
| T3 | TB | START lặp chưa định nghĩa ở mọi trạng thái | Sửa, mục 4.2: bảng START |
| T4 | TB | `b0` cũ gây báo sai | Sửa, mục 4.1 và 4.6: lấy từ reply VERIFIED |
| T5 | TB | Sơ đồ hỏi kết luận sai hoặc chậm | Sửa, mục 4.6 |
| T6 | TB | Tự chốt quá sớm, ai cũng chốt được | Sửa, mục 4.6 (chỉ cho giai đoạn sau) và 5.4 |
| T7 | TB | Khai thiếu G2 a về thứ tự dừng | Sửa, mục 2 và 5.3 |
| T8 | TB | Lặp START/ABORT | Sửa, mục 4.2, 4.5 và 5.4 |
| T9 | Thấp | Năm điểm chi tiết | Ghi tài liệu, mục 5.5 |
| N1 | TB | CLOSING bị kẹt khi `discard` lỗi | Sửa, mục 4.2 và 4.5 |
| N2 | TB | Bản mới lên sát hạn bị báo khởi động lặp | Sửa, mục 4.6 |
| N3 | Thấp | Client mới bỏ cuộc cùng lúc phiên cũ hết hạn | Sửa, mục 4.2 |
| N4 | Thấp | ABORT ở FAILED: bảng và sơ đồ lệch nhau | Sửa, mục 4.2 |

Vòng 3 (Tú, 24/12/2026, đọc diff bản 4 theo QĐ-042, QĐ-043): trình Lang được. Bảng START/APPLY/ABORT khớp sơ đồ trạng thái và bảng 4.3, không còn chỗ nào nói APPLY/ABORT dùng `session`, 5.4 ghi đủ hai rủi ro mới. M1, M2 (TB), M3, M4 (Thấp) là luật phía client — đã sửa ở bản 5.

Tú đã kiểm và xác nhận:
- Thay TID khi khối lặp là đúng (`TxLedger.cpp:112-116`, `MessageRouter.cpp:292`).
- Phiên chỉ chạy trên worker sở hữu, job không giữ `this`; không thấy deadlock. Cờ hủy đặt trước `Shutdown()` là đúng (`worker.cpp:689-691`).
- Công thức biên offset/len không tràn số. Các số ước tính 117 MiB, 82 s, 229 s khớp khi tính lại.
- `0x12xx`/`0x22xx` chưa ai dùng. CRC-32 đủ cho bản đầu với giới hạn đã ghi. Giới hạn 5 s không chặn nối phiên.
- Rủi ro G5 hoãn theo QĐ-041 đã ghi đủ; đủ hình theo §3.6.

## 8. Quyết định của Lang (PO)

**Duyệt** bản 5, Lang (PO), 24/12/2026, QĐ-045 (Q-009): "duyệt kiến trúc, chọn version + boot_id, giả lập một máy".

| # | Câu hỏi | Quyết định của Lang |
|---|---|---|
| 1 | Kiến trúc (b) + (p1): bản tin `0x12xx`/`0x22xx`, một phiên, `IFirmwareStore` với phần cứng là stub, server tự khởi động lại theo lệnh, thêm bước "đặt cờ hủy" vào thứ tự dừng hệ thống | **Duyệt** (QĐ-045) |
| 2 | Điểm 7: A (chỉ version), B (version + `boot_id`), C (lưu bền kết quả) | **B** (QĐ-045) |
| 3 | Version bằng bản đang chạy: từ chối với SAME_VERSION, hay cho cài lại | Chưa trả lời. Tạm theo khuyến nghị: từ chối `[GIẢ ĐỊNH Q-009]` |
| 4 | Ai chốt bản mới khi có U-Boot (khuyến nghị: thiết bị tự chốt, không có bản tin CONFIRM) | Chưa trả lời, để mở. Không ảnh hưởng code bản đầu |
| 5 | Giả lập trên một máy hay hai máy | **Một máy**, `127.0.0.1` (QĐ-045). Không mở cổng ra mạng |
| 6 | Kích thước file lớn nhất; thời gian board khởi động; thông số SPI (master, clock, khung tối đa); dạng version thật | Chưa có, không chặn bản đầu |

Các quyết định trước đó đã nằm trong bản 5:

- **QĐ-041:** phạm vi bản đầu (mục 1.1).
- **QĐ-042:** đang đợi APPLY thì không nhận file mới; client khác được ABORT.
- **QĐ-043:** APPLY mang version và CRC-32, ABORT không tham số, reply đợi APPLY không kèm số phiên.
- **QĐ-044:** đã APPLY thì không ABORT được nữa.
