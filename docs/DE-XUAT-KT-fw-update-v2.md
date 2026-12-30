# Đề xuất kiến trúc hệ thống: nâng cấp firmware version 2

| Mục | Giá trị |
|---|---|
| Mã | KT-20261226-01 |
| Người viết | Dũng, 28/12/2026, viết lại từ bản nháp Quân ghi trong các buổi thảo luận với Lang ngày 25–28/12/2026 |
| Vai trò của tài liệu | Đề xuất kiến trúc, đồng thời là HLD của chức năng. Hai LLD đi cùng: `docs/LLD-fw-update-v2-client.md` (bản tin, client, app) và `docs/LLD-fw-update-v2-server.md` (module, command phía server) |
| Liên quan | `docs/DE-XUAT-KT-peermgmt.md` (KT-20261226-02), phải code xong trước; `docs/DE-XUAT-KT-module-load.md` (QĐ-066, mỗi chức năng một hàm load) |
| Thay cho | Nâng cấp firmware version 1 (`docs/DE-XUAT-KT-fw-update.md`, `docs/DE-XUAT-KT-firmwaremgmt.md`), đã xóa khỏi code ở commit `a3c0382` |
| Mức | M4 |
| Trạng thái | Tú đã review HLD và hai LLD (mục 15), xác nhận F1 đã xử lý đủ; HLD đã sửa theo review và theo các chốt của Lang ngày 28/12/2026. **Lang đã duyệt 28/12/2026 (Q-013, QĐ-071).** Được code, sau PeerMgmt |

Cách đọc: mỗi điểm thiết kế thuộc một trong ba loại. **Lang chốt**: đã quyết, liệt kê đủ ở mục 13. **[GIẢ ĐỊNH]**: đội chọn, chờ Lang xác nhận, liệt kê đủ ở mục 14. **[CẦN XÁC NHẬN]**: sự thật mà đội chưa biết. Chỗ Dũng không đồng ý với một điểm đã chốt nằm riêng ở mục 12; phần thiết kế vẫn viết theo điểm đã chốt.

## 1. Bối cảnh

### 1.1 Vì sao làm

Lang (25/12/2026): "tôi muốn làm một firmwaremgmt version 2 vì version hiện tại code nhiều, dài quá".

Version 1 dài khoảng 4400 dòng code và khoảng 4700 dòng test (đo trên `main` tại `49309a9`). Bốn file lớn nhất:

| File của version 1 | Dòng | Việc |
|---|---|---|
| `platform/firmwaremgmt/FirmwareMgmt.cpp` | 936 | Trạng thái, luật, quản lý việc chặn, thread dọn |
| `platform/command/FwUpdateCommand.cpp` | 705 | Phía client: lái cả luồng |
| `platform/command/FwSessionCommand.cpp` | 393 | Phía server: chạy việc chặn, bốn timer |
| `platform/firmwaremgmt/FileFirmwareStore.cpp` | 318 | Kho file |

Độ dài đến chủ yếu từ giao thức: sáu cặp bản tin, 17 mã lỗi, 8 trạng thái phiên, một command sống suốt phiên, client phải tự suy ra kết quả từ `version` và `boot_id`. Vì vậy version 2 định nghĩa lại giao thức cho gọn, thay vì chỉ sắp xếp lại code.

### 1.2 Hiện trạng

Hiện nay `server` và `client` **không có** chức năng nâng cấp firmware: Lang quyết xóa version 1 sớm, ngày 28/12/2026. Hình dưới là những gì còn lại trên `main` và version 2 sẽ dựa vào.

```mermaid
flowchart TB
  subgraph APP["App"]
    S["server"]
    C["client"]
  end
  subgraph MSGING["messaging"]
    R["MessageRouter<br/>định tuyến theo MsgID và TID"]
    PM["PeerMonitor<br/>chỉ client theo dõi server"]
    PF["PerformanceFeature<br/>mẫu hàm load"]
  end
  subgraph CMD["command, worker"]
    W["Worker, Context<br/>sendRequest, sendReply, runBlocking"]
  end
  subgraph MOD["Module quản lý"]
    P["performancemgmt"]
    X["firmwaremgmt: đã xóa"]
  end
  S --> R
  C --> R
  C --> PM
  S --> PF
  R --> W
  PF --> P
  style X stroke-dasharray: 5 5
```

Ba điều trong hiện trạng ảnh hưởng tới thiết kế, đã kiểm trong code ngày 28/12/2026:

- **Server không biết client nào đang online.** `PeerMonitor` trả lời heartbeat mà không ghi lại bên gửi. PeerMgmt giải quyết việc này.
- **Command chưa có cách gửi notify.** `Context` chỉ có `sendRequest` (từ chối bản tin không phải request) và `sendReply` (từ chối bản tin không phải reply), kiểm ở `platform/worker/worker.cpp`. Lượt PeerMgmt thêm `Context::sendNotify` (mục 11).
- **Lỗi "`IS_MSG_REQ` coi `0x3xxx` là request" không còn.** Bản nháp ghi đây là lỗi phải xử lý. Code hiện tại đã đúng: `IS_MSG_REQ` so cả nibble cao (`platform/message/IMessage.h`), ca `message_test.cpp` có kiểm `!IS_MSG_REQ(0x3005)`, và mục lỗi số 7 của `docs/ARCHITECTURE.md` ghi đã sửa ở bước 3. `MessageRouter` cũng đã chuyển notify tới handler đăng ký theo MsgID. Không cần làm gì thêm ở chiều nhận.

### 1.3 Hình đích

Mỗi layer làm một việc: bản tin được giải mã ở `message`, định tuyến ở `messaging`, thực thi ở `command`; mọi trạng thái và luật nằm trong `firmwaremgmt`; chỉ kho lưu chạm vào đĩa.

```mermaid
flowchart TB
  subgraph APP["App: server, client"]
    A["Đọc tham số, gọi hàm load, in kết quả"]
  end
  subgraph L1["Layer messaging"]
    R["MessageRouter<br/>định tuyến"]
    FF["FirmwareFeature, FirmwareIni<br/>lắp ráp và đọc cấu hình, file riêng"]
  end
  subgraph L0["Layer message"]
    M["FwMessages<br/>mã hóa, giải mã, kiểm độ dài gói"]
  end
  subgraph L2["Layer command"]
    SC["Phía server: năm command ngắn<br/>một request, một command"]
    CC["Phía client: FwUpdateCommand<br/>lái cả luồng"]
  end
  subgraph L3["Module firmwaremgmt"]
    F["FirmwareMgmt<br/>cửa vào duy nhất, thread dọn,<br/>chỗ chờ khởi động lại"]
    SS["FirmwareUpdateSession<br/>singleton: trạng thái và luật"]
    I["IFirmwareStore"]
    FS["FileFirmwareStore<br/>chỉ ghi file, không cài đặt gì"]
  end
  subgraph PEER["Module peermgmt"]
    LP["LocalPeerMgmt<br/>version của chính mình"]
    RP["RemotePeerMgmt<br/>danh sách peer online"]
  end
  A --> FF
  A --> CC
  R --> M
  R --> SC
  R --> CC
  FF --> F
  SC --> F
  SC -->|"lấy danh sách để gửi notify"| RP
  F --> SS
  F --> I
  FS -.->|"hiện thực"| I
  F -->|"cập nhật version sau khi apply xong"| LP
```

### 1.4 Luồng chính

```mermaid
sequenceDiagram
  participant C as Client
  participant S as Server
  participant P as Các peer đang online
  C->>S: FwUpdateRequest 0x1201 (version, length, crc)
  S-->>C: FwUpdateReply 0x2201 (OK, session)
  loop block = 1, 2, 3, ... tới hết ảnh
    C->>S: FwDataRequest 0x1202 (session, block, dataLength, data)
    S-->>C: FwDataReply 0x2202 (OK, block)
  end
  C->>S: FwDataRequest (session, block = 0, dataLength = 0)
  Note over S: đọc lại cả ảnh, tính CRC, xong mới trả lời
  S-->>C: FwDataReply (OK, block = 0)
  C->>S: FwUpdateApply 0x1204 (session)
  S-->>C: FwUpdateApplyReply 0x2204 (OK), trả ngay
  par server áp dụng ảnh
    Note over S: áp dụng xong, cập nhật version, phiên về Idle
    S-)P: FwUpdateApplyNotify 0x3204 (OK, version), mỗi peer một lần
    Note over S: gọi khởi động lại (bản này chỉ ghi log)
  and client hỏi định kỳ
    C->>S: FwUpdateStatus 0x1205 (session)
    S-->>C: FwUpdateStatusReply 0x2205 (Ongoing, rồi Idle)
  end
  C->>S: getdeviceinfo 0x1401
  S-->>C: 0x2401 (fwVersion)
  Note over C: version đúng bản vừa gửi thì kết luận thành công
```

Server bận thì `FwUpdateReply` là `Busy` với `session` bằng 0; client thử lại vài lần rồi dừng. Version không mới hơn bản đang chạy thì là `VersionInvalid`, client dừng ngay. CRC sai thì reply của khối 0 là `CrcMismatch`, luồng dừng và ảnh bị xóa. Hủy bằng `FwUpdateAbort` `0x1206`, bất cứ lúc nào trước khi áp dụng.

## 2. Vì sao đây là thay đổi kiến trúc mức hệ thống

- [x] **Ranh giới module và phụ thuộc:** module `platform/firmwaremgmt` mới; `firmwaremgmt` phụ thuộc `peermgmt` (cập nhật version, so địa chỉ peer).
- [x] **Mô hình luồng:** thêm một thread dọn trong `firmwaremgmt`.
- [ ] Mô hình tiến trình: không đổi (khởi động lại chỉ là code giả).
- [x] **Cơ chế messaging:** lần đầu platform gửi notify, bằng `Context::sendNotify` do lượt PeerMgmt thêm.
- [x] **Định dạng bản tin và giao thức:** nhóm `0x12xx` định nghĩa lại, không tương thích version 1.
- [x] **Thêm thành phần:** module và kho lưu.
- [x] **Cấu trúc build:** `firmwaremgmt` vào `SUBDIRS` của `platform/Makefile` và `PLATFORM_DIRS` của `tests/Makefile`.
- [x] **Quyết định đã ghi trong tài liệu:** `docs/ARCHITECTURE.md` §4.9 phải viết lại.

## 3. Giao thức

### 3.1 Bản tin

Header chung 14 byte giữ nguyên. Số nguyên theo thứ tự byte mạng, bằng `putU16`, `putU32`, `putU64` đang có.

| MsgID | Bản tin | VALUE |
|---|---|---|
| `0x1201` | `FwUpdateRequest` | `version` u32, `length` u32, `crc` u32 (12 byte) |
| `0x2201` | `FwUpdateReply` | `status` u8, `session` u64 (9 byte) |
| `0x1202` | `FwDataRequest` | `session` u64, `block` u32, `dataLength` u16, `data` (14 byte + dữ liệu) |
| `0x2202` | `FwDataReply` | `status` u8, `block` u32 (5 byte) |
| `0x1204` | `FwUpdateApply` | `session` u64 (8 byte) |
| `0x2204` | `FwUpdateApplyReply` | `status` u8 (1 byte) |
| `0x1205` | `FwUpdateStatus` | `session` u64 (8 byte) |
| `0x2205` | `FwUpdateStatusReply` | `status` u8 (1 byte) |
| `0x1206` | `FwUpdateAbort` | `session` u64 (8 byte) |
| `0x2206` | `FwUpdateAbortReply` | `status` u8 (1 byte) |
| `0x3204` | `FwUpdateApplyNotify` | `status` u8, `version` u32 (5 byte); không có reply |
| `0x1401`, `0x2401` | `getdeviceinfo` | Thuộc PeerMgmt: request rỗng, reply JSON `{"fwVersion":"1.2.3"}` |

- `0x1203` (kết thúc file của version 1) bỏ trống, vì khối 0 đã thay nó.
- `version` gồm major 8 bit, minor 8 bit, patch 16 bit, nên so sánh được như một số u32. `crc` là CRC-32 của cả ảnh.
- Reply mang đúng transaction id của request. Notify mang transaction id bằng 0 (Quân chốt, `Context::sendNotify` của PeerMgmt làm sẵn).
- Tên `block` khác với trường `SEQ` của header chung; `SEQ` không dùng cho việc này.
- Một khối chứa **tối đa 2020 byte** dữ liệu: trần bản tin 2048, trừ header 14, trừ 14 byte cố định. Client mặc định dùng **1024 byte** [GIẢ ĐỊNH], như version 1, để gói UDP không vượt 1500 byte và không bị cắt thành nhiều mảnh IP; cấu hình được.
- `version` trong notify luôn là version của ảnh vừa được yêu cầu áp dụng, cả khi `OK` lẫn khi `ApplyFail` [GIẢ ĐỊNH].
- Client và server phải cùng version giao thức. Bản đầu không có cách nhận biết version giao thức của bên kia.

### 3.2 Mã kết quả

Một kiểu chung cho mọi reply và notify. Tên kiểu là `FwResult` [GIẢ ĐỊNH].

| Mã | Giá trị | Ý nghĩa | Xuất hiện trong |
|---|---|---|---|
| `OK` | 0 | Request được chấp nhận; trong notify: áp dụng thành công | mọi reply trừ `FwUpdateStatusReply`; notify |
| `Busy` | 1 | Server đang bận thật: đang có phiên, hoặc kho còn bận. Thử lại sau thì có thể được | `FwUpdateReply` |
| `WrongBlock` | 2 | Không phải khối server đang chờ | `FwDataReply` |
| `WriteFail` | 3 | Kho lưu bị lỗi: không ghi được khối, không đọc lại được ảnh, hoặc không mở được kho (hết chỗ) [GIẢ ĐỊNH cho hai trường hợp sau] | `FwDataReply`, `FwUpdateReply` |
| `DataInvalid` | 4 | Độ dài sai. Trong `FwUpdateReply`: `length` bằng 0 hoặc ảnh lớn hơn giới hạn của server [GIẢ ĐỊNH] | `FwDataReply`, `FwUpdateReply` |
| `UnknownSession` | 5 | Không có phiên này | `FwDataReply`, `FwUpdateApplyReply`, `FwUpdateAbortReply` |
| `CrcMismatch` | 6 | CRC của ảnh nhận được khác `crc` đã khai | `FwDataReply` của khối 0 |
| `ApplyFail` | 7 | Kho không áp dụng được ảnh | notify |
| `UnfinishImage` | 8 | Ảnh chưa nhận đủ hoặc chưa được kiểm đúng | `FwUpdateApplyReply` |
| `Ongoing` | 9 | Server đang áp dụng | `FwUpdateStatusReply`, `FwUpdateApplyReply`, `FwUpdateAbortReply` |
| `Idle` | 10 | Không có việc đang chạy: chưa có phiên, hoặc đã xong | `FwUpdateStatusReply` |
| `Receiving` | 11 | Đang nhận ảnh, hoặc đã nhận đủ và chờ lệnh áp dụng | `FwUpdateStatusReply` |
| `VersionInvalid` | 12 [GIẢ ĐỊNH giá trị số] | Version không mới hơn bản đang chạy (Lang chốt) | `FwUpdateReply` |

Bên nhận gặp giá trị lạ thì coi là thất bại [GIẢ ĐỊNH].

### 3.3 Trạng thái phiên

Với bên ngoài, `FirmwareUpdateSession` chỉ có ba trạng thái Lang đã chốt. Kiểm CRC và xóa ảnh không thành trạng thái riêng.

```mermaid
stateDiagram-v2
    [*] --> Idle
    Idle --> DangMo: FwUpdateRequest hợp lệ, bắt đầu mở kho
    DangMo --> Receiving: mở kho xong, trả session
    DangMo --> Idle: không mở được kho
    Receiving --> Receiving: khối đúng thứ tự, hoặc khối 0 có CRC đúng (ảnh đã đủ)
    Receiving --> Idle: CRC sai, kho lỗi, hủy, hoặc hết 5 phút từ lúc mở phiên
    Receiving --> Applying: FwUpdateApply khi ảnh đã đủ
    Applying --> Idle: áp dụng xong (thành công hoặc lỗi), version mới đã đặt xong
    state "Đang mở (nội bộ, bên ngoài thấy là Idle)" as DangMo
```

**"Đang mở"** là một dấu hiệu nội bộ, không phải trạng thái thứ tư trong giao thức: phiên đã giữ chỗ nhưng kho chưa mở xong nên chưa client nào biết `session`. Mở kho phải giữ chỗ trên đĩa cho cả ảnh, có thể mất nhiều giây, nên bảng 3.4 phải có cột riêng cho khoảng này.

### 3.4 Bảng trả lời theo trạng thái và bản tin

"Đúng phiên" nghĩa là số phiên khớp **và** gói đến từ đúng địa chỉ đã mở phiên. Ở Idle và "đang mở" không phiên nào là đúng. Số sau dấu phẩy là `block` trong reply (hoặc `session` với `FwUpdateReply`); "chờ" là khối server đang chờ.

| Bản tin | Idle | Đang mở (nội bộ) | Receiving, chưa đủ byte | Receiving, đủ byte, chưa kiểm CRC | Receiving, ảnh đã đủ (CRC đúng) | Applying |
|---|---|---|---|---|---|---|
| `FwUpdateRequest` **lặp** của chính phiên đang có (xem dưới) | không có | **bỏ, không trả lời** | chưa nhận khối nào: **`OK`, cùng `session`**; đã nhận ít nhất một khối: `Busy`, 0 | `Busy`, 0 | `Busy`, 0 | `Busy`, 0 |
| `FwUpdateRequest` khác, nhận được | mở kho, xong thì `OK`, `session` mới | `Busy`, 0 | `Busy`, 0 | `Busy`, 0 | `Busy`, 0 | `Busy`, 0 |
| `FwUpdateRequest` khác, không nhận được (xem dưới) | `DataInvalid`, `VersionInvalid` hoặc `WriteFail`; `session` 0 | `Busy`, 0 | `Busy`, 0 | `Busy`, 0 | `Busy`, 0 | `Busy`, 0 |
| `FwDataRequest`, sai phiên | `UnknownSession`, 0 | `UnknownSession`, 0 | `UnknownSession`, 0 | `UnknownSession`, 0 | `UnknownSession`, 0 | `UnknownSession`, 0 |
| `FwDataRequest`, độ dài sai (xem dưới) | `UnknownSession`, 0 | `UnknownSession`, 0 | `DataInvalid`, chờ | `DataInvalid`, 0 | `DataInvalid`, 0 | `DataInvalid`, 0 |
| Khối dữ liệu đang chờ | `UnknownSession`, 0 | `UnknownSession`, 0 | ghi rồi `OK`, khối vừa nhận | không có | không có | không có |
| Khối dữ liệu khác (gửi lại hoặc nhảy cóc) | `UnknownSession`, 0 | `UnknownSession`, 0 | `WrongBlock`, chờ; không ghi | **`WrongBlock`, 0**; không ghi | `WrongBlock`, 0 | `WrongBlock`, 0 |
| Khối 0 | `UnknownSession`, 0 | `UnknownSession`, 0 | `WrongBlock`, chờ | kiểm CRC rồi `OK`, 0 hoặc `CrcMismatch`, 0 | `OK`, 0 lại, không kiểm lần hai | `OK`, 0 lại |
| `FwUpdateApply`, đúng phiên | `UnknownSession` | `UnknownSession` | `UnfinishImage` | `UnfinishImage` | `OK`, sang Applying | `Ongoing`, không áp dụng lần hai |
| `FwUpdateApply`, sai phiên | `UnknownSession` | `UnknownSession` | `UnknownSession` | `UnknownSession` | `UnknownSession` | `UnknownSession` |
| `FwUpdateStatus`, đúng phiên | `Idle` | `Idle` | `Receiving` | `Receiving` | `Receiving` | `Ongoing` |
| `FwUpdateStatus`, sai phiên | `Idle` | `Idle` | `Idle` | `Idle` | `Idle` | `Idle` |
| `FwUpdateAbort`, đúng phiên | `UnknownSession` | `UnknownSession` | `OK`, về Idle | `OK`, về Idle | `OK`, về Idle | `Ongoing`: từ chối hủy, việc áp dụng không bị ảnh hưởng |
| `FwUpdateAbort`, sai phiên | `UnknownSession` | `UnknownSession` | `UnknownSession` | `UnknownSession` | `UnknownSession` | `UnknownSession` |

Các trường hợp lệch, nói rõ hơn:

- **`FwUpdateRequest` lặp của chính phiên đang có** (Lang chốt 28/12/2026) là gói đến từ **cùng địa chỉ** đã mở phiên và có **cả ba** trường `version`, `length`, `crc` giống hệt. Chỉ cần một thứ khác là "`FwUpdateRequest` khác". Transaction id không dùng để nhận ra gói lặp, vì mỗi lần gửi lại có transaction id mới. Luật:
  1. Đang mở kho: bỏ gói, không trả lời. Lần mở đang chạy không bị ảnh hưởng, không mở kho lần hai.
  2. Đã mở xong, chưa nhận khối nào: trả lại `OK` với **đúng `session` đã cấp**, mang transaction id của gói mới. Không mở kho lại, không cấp phiên mới, không làm mới hạn 5 phút của phiên. Khối 1 còn đang được ghi thì vẫn tính là chưa nhận khối nào; vô hại, vì cùng phiên, cùng ảnh, và client gửi lại khối 1 sẽ được chỉ sang khối 2.
  3. Đã nhận ít nhất một khối: `Busy`. Client đã có `session` thì không gửi lại request này; gói tới lúc này là của một lần chạy khác, và Lang đã chốt không có luật thay phiên cũ.
- **`FwUpdateRequest` không nhận được** khi server đang rảnh, kiểm theo thứ tự: `length` bằng 0 hoặc lớn hơn giới hạn cấu hình thì `DataInvalid` [GIẢ ĐỊNH của Quân]; version bằng hoặc thấp hơn bản đang chạy thì `VersionInvalid` (Lang chốt); kho hết chỗ hoặc không mở được thì `WriteFail` [GIẢ ĐỊNH]. Cả ba đều là lý do mà thử lại ngay cũng vô ích, nên không dùng `Busy`. Lý do thật được ghi vào log phía server, có giới hạn tần suất. Luật "version phải mới hơn" giữ theo version 1 (QĐ-046) và có lý do riêng ở version 2: client kết luận bằng cách so version, nên nâng cấp lên đúng version đang chạy thì không phân biệt được thành công với thất bại.
- **Độ dài sai** gồm: khối dữ liệu có `dataLength` bằng 0 (Lang chốt); `dataLength` khác số byte thật trong gói; khối 0 có `dataLength` khác 0; khối đúng thứ tự nhưng làm tổng số byte vượt `length` đã khai [GIẢ ĐỊNH cho ba trường hợp sau]. Không byte nào được ghi. Phiên không bị đóng, để một gói hỏng không phá được lần truyền đang chạy.
- **Đã đủ byte thì "khối đang chờ" luôn là 0**, kể cả khi chưa kiểm CRC; server không bao giờ trả N+1 (N là số khối của ảnh). Trường hợp hay gặp: khối cuối đã ghi nhưng reply bị mất, client gửi lại khối cuối, nhận `WrongBlock` với `block` 0 và gửi khối 0.
- **Thứ tự kiểm:** phiên, rồi kho có đang bận không, rồi độ dài, rồi số khối, rồi tổng số byte.
- **Gói quá ngắn hoặc quá dài** (VALUE không đúng kích thước cố định, `FwDataRequest` ngắn hơn 14 byte hoặc có hơn 2020 byte dữ liệu) bị layer bản tin bỏ, đếm vào `droppedBadMessage`, không trả lời.
- **Đang có một việc chạm kho của chính phiên đó** (đang ghi khối hoặc đang kiểm CRC): `FwDataRequest` và `FwUpdateApply` đúng phiên bị **bỏ, không trả lời** [GIẢ ĐỊNH]. Client hết hạn chờ thì gửi lại và lúc đó nhận câu trả lời đúng theo bảng.
- **Kho lỗi khi đọc lại ảnh để kiểm CRC:** `WriteFail`, đóng phiên, xóa ảnh [GIẢ ĐỊNH].
- **Vừa hủy phiên mà việc ghi cũ chưa dừng hẳn, hoặc thread dọn đang xóa ảnh:** trạng thái đã là Idle nhưng kho còn bận, `FwUpdateRequest` nhận `Busy` trong khoảng ngắn đó.

### 3.5 Client làm gì với từng câu trả lời

N là số khối của ảnh. `block` trong reply là dữ liệu từ mạng, client phải kiểm trước khi dùng.

| Đang ở bước | Nhận được | Client |
|---|---|---|
| Mở phiên | `OK` có `session` khác 0 | Gửi khối 1. `OK` cho lần gửi lại xử lý như `OK` lần đầu |
| Mở phiên | `Busy` | Thử lại tối đa 3 lần, cách nhau 2 giây [GIẢ ĐỊNH], rồi dừng, báo "server bận" |
| Mở phiên | `VersionInvalid` | Dừng, **không thử lại**, báo "server đang chạy version này hoặc mới hơn" |
| Mở phiên | `DataInvalid`, `WriteFail`, mã khác, hoặc `OK` với `session` 0 | Dừng, **không thử lại**, báo "server không nhận ảnh này" kèm mã |
| Mở phiên | không có reply trong **15 giây** (`open_timeout_ms`) | Gửi lại đúng request cũ, tối đa 3 lần, rồi báo lỗi |
| Truyền | `OK` với đúng khối vừa gửi | Gửi khối kế; hết ảnh thì gửi khối 0 |
| Truyền | `WrongBlock`, `block` 0 | Server đã đủ byte: gửi khối 0 |
| Truyền | `WrongBlock`, `block` từ 1 tới N và không vượt khối dữ liệu xa nhất vừa gửi cộng 1 | Gửi khối server đang chờ. Quá 3 lần không tiến trong một phiên thì dừng (Lang chốt, Q-015, QĐ-075) |
| Truyền | `WrongBlock`, `block` ngoài miền trên; hoặc `OK` với khối khác | Dừng, báo thất bại, không gửi khối nào theo giá trị đó |
| Truyền | `WriteFail`, `DataInvalid`, `CrcMismatch` | Dừng, báo thất bại |
| Truyền | `UnknownSession`, kể cả khi reply `CrcMismatch` hoặc `WriteFail` trước đó bị mất | Bắt đầu lại từ `FwUpdateRequest`, truyền lại từ khối 1; tối đa 3 lần trong một lần chạy [GIẢ ĐỊNH] |
| Áp dụng | `OK`, `Ongoing` | Hỏi `FwUpdateStatus` định kỳ |
| Áp dụng | `UnfinishImage`, mã khác | Dừng, báo thất bại |
| Áp dụng | `UnknownSession` | Có thể reply trước bị mất và server đã làm xong: sang bước kiểm version |
| Áp dụng | không có reply sau đủ số lần gửi lại | Server có thể đang áp dụng: **không dừng**, sang hỏi `FwUpdateStatus` [GIẢ ĐỊNH, Quân đồng ý] |
| Chờ kết quả | `Ongoing` | Hỏi tiếp sau 2 giây, tối đa 5 phút [GIẢ ĐỊNH] |
| Chờ kết quả | `Idle` | Sang bước kiểm version |
| Chờ kết quả | `Receiving` | Lệnh áp dụng chưa tới, hoặc server chưa xếp được việc: gửi lại `FwUpdateApply`, tối đa 3 lần, rồi báo thất bại [GIẢ ĐỊNH] |
| Chờ kết quả | không có reply | Hỏi tiếp tới hết 5 phút, vì server có thể đang khởi động lại |
| Chờ kết quả | hết 5 phút | Gửi hủy một lần rồi dừng, báo "chưa biết kết quả, quá hạn chờ". Lệnh hủy vô hại nếu server đang áp dụng (server trả `Ongoing`, không đổi gì) và giải phóng phiên nếu server còn Receiving [GIẢ ĐỊNH] |
| Kiểm version | `getdeviceinfo` trả đúng version vừa gửi | Báo thành công |
| Kiểm version | version khác | Báo thất bại |
| Kiểm version | reply `{}`, hoặc không có reply sau đủ số lần gửi lại | Báo **"không xác nhận được"**, tách khỏi thất bại [GIẢ ĐỊNH] |
| Truyền khối dữ liệu | không có reply trong 2 giây | Gửi lại, tối đa 3 lần (tổng 4 lần gửi), rồi báo lỗi. Khối 0 cũng vậy nhưng chờ 60 giây mỗi lần [GIẢ ĐỊNH] |
| Bất kỳ | người dùng ngắt client | Hủy phiên như dưới đây, báo "đã ngắt" [GIẢ ĐỊNH] |

Khi client dừng ở bước truyền hoặc áp dụng mà phiên có thể còn mở, nó gửi `FwUpdateAbort` một lần, không chờ kết quả [GIẢ ĐỊNH], để server không phải giữ phiên hết 5 phút. Vị trí khối trong ảnh tính bằng số 64 bit, để phép nhân số khối với cỡ khối không tràn và không đọc ra ngoài vùng ảnh.

Notify **không** lái luồng của `FwUpdateCommand`: hai đường độc lập, đúng như Lang chốt. Notify tới một hàm của app (mục 4.4), kể cả ở client không gửi firmware. Phiên về Idle trước khi notify được gửi (mục 5.5), nên client có thể kết luận trước khi notify tới; app `client` chờ thêm tối đa 2 giây để in được notify [GIẢ ĐỊNH], hết 2 giây thì thôi, kết luận không đổi.

### 3.6 Mở phiên khi kho chậm hoặc mất reply (F1)

**Lỗi của bản trước.** Client chờ mọi reply 2 giây, còn server được tới 10 giây để mở kho. Đĩa chậm hơn 2 giây là client gửi lại, nhận `Busy` do chính phiên của nó rồi dừng; reply `OK` tới sau bị bỏ vì transaction id đã xóa; phiên khóa 5 phút; lần chạy sau lặp lại y hệt. Trên máy đó không bao giờ nâng cấp được, dù không mất gói nào.

**Cách sửa** gồm hai phần, thiếu một phần thì chưa đủ: server nhận ra gói lặp của chính phiên đang có (mục 3.4), và client chờ reply mở phiên lâu hơn hạn mở kho của server (mặc định 15 giây so với 10 giây).

```mermaid
sequenceDiagram
  participant C as Client
  participant S as Server
  participant K as Kho lưu
  C->>S: FwUpdateRequest (V, L, CRC), transaction id a
  Note over S: Idle sang "đang mở", sinh session X
  S->>K: mở kho, giữ chỗ cả ảnh
  C->>S: gói trùng trên đường truyền, hoặc client gửi lại (cùng V, L, CRC)
  Note over S: đang mở: bỏ, không trả lời
  K-->>S: xong
  Note over S: sang Receiving, chưa nhận khối nào
  S--xC: FwUpdateReply (OK, X), transaction id a, bị mất
  Note over C: hết 15 giây, gửi lại
  C->>S: FwUpdateRequest (V, L, CRC), transaction id b
  Note over S: đúng phiên đang có, chưa nhận khối nào: không mở kho lại
  S-->>C: FwUpdateReply (OK, X), transaction id b
  C->>S: FwDataRequest (X, khối 1)
  Note over S: từ đây FwUpdateRequest lặp nhận Busy
```

| Tình huống | Kết quả |
|---|---|
| Mở kho dưới 10 giây, không mất gói | Reply đầu tới trong hạn 15 giây, chỉ một request |
| Mất reply `OK`, hoặc mất request | Client gửi lại sau 15 giây và nhận `OK`, cùng `session` nếu phiên đã mở |
| Gói `FwUpdateRequest` bị nhân đôi trên đường truyền | Bản thứ hai bị bỏ (đang mở) hoặc nhận lại `OK` cùng `session` (đã mở); reply thừa bị client bỏ theo transaction id |
| Mở kho lâu hơn 10 giây | Command hết hạn chờ nên không trả lời, nhưng việc mở vẫn chạy tới hết. Client gửi lại: còn đang mở thì bị bỏ, mở xong thì nhận `OK` cùng `session` |
| Mở kho lâu hơn cả bốn lần gửi (khoảng 60 giây) | Client báo không có trả lời. Phiên vẫn mở được; chạy lại client với cùng ảnh trong vòng 5 phút thì nhận `OK`, với phần thời gian còn lại của phiên. Hết hạn giữa chừng thì client nhận `UnknownSession` và tự mở phiên mới |
| Không xếp được việc mở kho vào blocking pool | Phiên trở lại Idle, không trả lời; client gửi lại là một lần mở mới |
| Client khác, hoặc ảnh khác, trong lúc đó | `Busy` như Lang đã chốt |

Ràng buộc cấu hình: `open_timeout_ms` của client phải lớn hơn hạn mở kho của server. Đặt thấp hơn thì vẫn chạy được nhờ luật gói lặp, nhưng client phải gửi lại nhiều lần và có thể hết số lần gửi.

Giới hạn còn lại, chấp nhận: một bản sao `FwUpdateRequest` đi lạc tới server **sau khi** phiên đã bị hủy sẽ mở một phiên không ai dùng, tự đóng sau 5 phút. Client đó chạy lại với cùng ảnh thì nhận được chính phiên này.

## 4. Cấu trúc code

### 4.1 Lớp

Command chỉ thấy `FirmwareMgmt`. `FirmwareUpdateSession` là phần bên trong của module `firmwaremgmt`: nó giữ trạng thái và luật nhưng không chạm đĩa; `FirmwareMgmt` nối nó với kho.

```mermaid
classDiagram
  class FirmwareMgmt {
    <<static>>
    +Init(cfg) bool
    +Stop()
    +Reset()
    +initialised() bool
    +runningVersion() u32
    +restartRequests() u32
    +acceptOpen(info, from) FwAnswer
    +acceptBlock(session, from, block, declaredLen, len) FwAnswer
    +acceptApply(session, from) FwAnswer
    +status(session, from) FwResult
    +abort(session, from) FwResult
    +open(job) FwAnswer
    +storeBlock(job, data) FwAnswer
    +apply(job) FwResult
    +applyResult(job, out) bool
    +finishApply(job)
    -restartDevice(version)
  }
  class FirmwareUpdateSession {
    <<singleton>>
    +instance()
    -state: Idle, Receiving, Applying
    -session u64
    -version, length, crc
    -expectedBlock, receivedBytes
    -imageComplete
    -openedAt
    -owner: IPeer
    -storeBusy, opening
    -runningVersion
    -discardSession
  }
  class FwStoreJob {
    quyền dùng kho, tự trả khi hủy
    -stage: chưa chạy, đang chạy, đã xong
    -result của việc áp dụng
    -cancel: cờ ngắt riêng
  }
  class IFirmwareStore {
    <<interface>>
    +begin(length)
    +write(offset, data, len)
    +verify(length, crc, cancel)
    +apply(version)
    +discard()
    +runningVersion()
  }
  class FileFirmwareStore
  class FwUpdateOpenCommand
  class FwDataCommand
  class FwApplyCommand
  class FwStatusCommand
  class FwAbortCommand
  FirmwareMgmt --> FirmwareUpdateSession
  FirmwareMgmt --> IFirmwareStore
  FirmwareUpdateSession ..> FwStoreJob : cấp
  IFirmwareStore <|.. FileFirmwareStore
  FwUpdateOpenCommand ..> FirmwareMgmt
  FwDataCommand ..> FirmwareMgmt
  FwApplyCommand ..> FirmwareMgmt
  FwStatusCommand ..> FirmwareMgmt
  FwAbortCommand ..> FirmwareMgmt
```

Sáu nhóm thông tin đầu của `FirmwareUpdateSession` là danh sách Lang đã đồng ý, cộng địa chỉ bên mở phiên (Lang chốt server phải nhớ). Bốn nhóm cuối (`storeBusy` và `opening`, `runningVersion`, `discardSession`, `openedAt`) là phần thêm để giữ đúng các luật ở mục 3.4 và 5.

### 4.2 Chữ ký công khai mức HLD

LLD được sửa chi tiết, nhưng giữ cách chia: hàm `accept...` là hàm ngắn gọi trên worker, các hàm nhận `job` là hàm chặn gọi trên blocking pool.

```cpp
namespace CCFirmware {
	enum class FwAction : uint8_t {
		Reply,    // answer now with status (and block, session)
		Run,      // job is set: run the blocking part, then answer with its result
		Drop      // answer nothing, the peer sends again
	};

	struct FwAnswer {
		FwAction action = FwAction::Drop;
		CCMessage::FwResult status = CCMessage::FwResult::Busy;
		uint32_t block = 0;
		uint64_t session = 0;
		std::shared_ptr<FwStoreJob> job;     // the right to use the store, given back when destroyed
	};

	class FirmwareMgmt {
		public:
			// ---- life cycle: main thread only ----
			static bool Init(FwMgmtConfig cfg);  // store, random32, maxImageSize, sessionTimeoutMs
			static void Stop();                  // refuses new work, cancels verify, joins the cleaner
			static void Reset();                 // after WorkerManagement::Shutdown()
			static bool initialised();
			static uint32_t runningVersion();
			static uint32_t restartRequests();   // how often restartDevice() ran, for tests

			// ---- short calls: any thread, never touch the store ----
			static FwAnswer acceptOpen (const FwImageInfo& info, const PeerPtr& from);
			static FwAnswer acceptBlock(uint64_t session, const PeerPtr& from, uint32_t block,
			                            uint16_t declaredLen, size_t len);
			static FwAnswer acceptApply(uint64_t session, const PeerPtr& from);
			static CCMessage::FwResult status(uint64_t session, const PeerPtr& from);
			static CCMessage::FwResult abort (uint64_t session, const PeerPtr& from);
			// true once apply() is over: out is OK or ApplyFail. Lets the command ask by itself (F3).
			static bool applyResult(const std::shared_ptr<FwStoreJob>& job, CCMessage::FwResult& out);
			// After the notify was attempted: restartDevice() if the result is OK. Once per job.
			static void finishApply(const std::shared_ptr<FwStoreJob>& job);

			// ---- blocking calls: blocking-pool threads only ----
			static FwAnswer open(FwStoreJob& job);
			static FwAnswer storeBlock(FwStoreJob& job, const std::vector<uint8_t>& data);  // block 0: verify
			static CCMessage::FwResult apply(FwStoreJob& job);   // version, Idle and result are set on return
		private:
			static void restartDevice(uint32_t version);   // placeholder: logs only
	};
}
```

`restartDevice()` là chỗ chờ Lang yêu cầu. Bản này chỉ có một dòng log ("cần khởi động lại để chạy version ..."), không khởi động lại tiến trình.

### 4.3 File và ước lượng số dòng

| Thư mục | File | Nội dung | Ước lượng |
|---|---|---|---|
| `platform/message` | `FwMsgIds.h` | MsgID, `FwResult`, hằng kích thước | 55 |
| | `FwMessages.h`, `.cpp` | Mười một lớp bản tin trong một cặp file; ba request chỉ có `session` và ba reply chỉ có `status` dùng chung lớp cha | 300 |
| `platform/firmwaremgmt` | `FirmwareTypes.h`, `FwMgmtConfig.h` | Kiểu dùng chung, cấu hình | 95 |
| | `FirmwareUpdateSession.h`, `.cpp` | Trạng thái và luật | 430 |
| | `FirmwareMgmt.h`, `.cpp` | Cửa vào, nối kho, thread dọn, chỗ chờ khởi động lại | 300 |
| | `IFirmwareStore.h` | Giao diện kho | 35 |
| | `FileFirmwareStore.h`, `.cpp` | Kho mẫu ghi file | 340 |
| | `Makefile` | Build | 60 |
| `platform/command` | `FwResponderCommands.h`, `.cpp` | Năm command phía server | 360 |
| | `FwUpdateCommand.h`, `.cpp` | Phía client | 440 |
| `platform/messaging` | `FwUpdateMessages.h`, `.cpp` | Đăng ký bản tin, `registerFwUpdateClient`; client chỉ cần file này | 75 |
| | `FirmwareFeature.h`, `.cpp` | Load, stop, unload phía server | 130 |
| | `FirmwareIni.h`, `.cpp` | Đọc mục `[fwupdate]` phía server; phía client đọc ở file riêng `FwClientIni.h`, `.cpp` để không kéo theo module server | 105 |
| `server`, `client` | `server.cpp`, `client.cpp` | Gọi load; tham số `--fw` | 115 |
| **Cộng** | | | **khoảng 2840** |

`FwVersion.h`, `Context::sendNotify` và `LocalPeerMgmt::setFwVersion` thuộc lượt PeerMgmt (Quân chốt), không tính ở đây.

Đây là ước lượng theo hai LLD, chưa phải số đo. Bản trước của tài liệu này ghi khoảng 2400; con số tăng vì hai LLD tính kỹ hơn và vì các luật thêm sau review. So với khoảng 4400 dòng của version 1 là giảm khoảng một phần ba. Khoảng 375 dòng trong số đó (kho file, giao diện kho) lấy lại từ version 1. Phần giảm nhiều nhất là `FwUpdateCommand` (khoảng 850 dòng còn khoảng 440) và `FirmwareMgmt` cùng `FwSessionCommand` (khoảng 1490 dòng còn khoảng 1090, tính cả `FirmwareUpdateSession`).

**Lấy lại từ version 1** (đọc bằng `git show a3c0382^:<đường dẫn>`, chép phần cần, không khôi phục nguyên commit):

- `FileFirmwareStore`: giữ phần kiểm thư mục, tạo file an toàn, giữ chỗ trước trên đĩa, đọc lại để tính CRC, đổi tên file để áp dụng. Bỏ hạn thời gian của việc apply. **Giới hạn của kho mẫu (F14):** áp dụng là đổi tên hai file (ảnh rồi version); lần thứ hai lỗi thì ảnh đã là bản mới mà server báo `ApplyFail`. Kho thật phải có một bước chốt duy nhất.
- `IFirmwareStore`, cách đọc ini của `FirmwareIni`, khung load, stop, unload của `FirmwareFeature`.
- `platform/utils/crc32` vẫn còn trong code, dùng tiếp.

**Bỏ hẳn:** `boot_id`, `FwOwner` và việc chuyển gói tới command chủ phiên, `FwTicket`, bốn timer của command phía server, năm trong tám trạng thái, việc hỏi trạng thái để chờ kiểm file, việc truyền tiếp theo `offset`, `IFwImageSource`.

### 4.4 Command và hàm load

**Phía server:** mỗi request tạo một command, command trả lời bằng `ctx.reply(rsp)` rồi kết thúc.

| Command | Làm |
|---|---|
| `FwUpdateOpenCommand` | `acceptOpen`; cần chạm kho thì `runBlocking(open)`, rồi trả lời |
| `FwDataCommand` | `acceptBlock`; cần chạm kho thì `runBlocking(storeBlock)`, rồi trả lời |
| `FwApplyCommand` | `acceptApply`; xếp việc `apply` rồi trả lời `OK` ngay; có kết quả (được báo, hoặc tự hỏi lại mỗi 2 giây) thì gửi notify rồi `finishApply` |
| `FwStatusCommand`, `FwAbortCommand` | Một lời gọi ngắn rồi trả lời |

**Phía client:** `FwUpdateCommand(server, image, version, options, done)` lái cả luồng ở mục 3.5. `done` được gọi tối đa một lần, và đúng một lần khi command đã được dựng trên worker; không gọi khi `create` trả ref không hợp lệ, khi hệ thống dừng trước lúc command bắt đầu, hoặc khi dựng command ném exception. Lúc bắt đầu, nó đọc cả file ảnh vào bộ nhớ và tính CRC bằng một việc trên blocking pool, sau đó không đọc đĩa nữa [GIẢ ĐỊNH]. Cách này bỏ được cả phần đọc từng khối của version 1; đổi lại client cần RAM bằng cỡ ảnh. [CẦN XÁC NHẬN: cỡ ảnh thật và RAM của máy chạy client.] Nếu không đủ RAM, phương án thay là đọc từng đoạn trên blocking pool, thêm khoảng 60 dòng.

**Hàm load trong `messaging`:**

```cpp
namespace CCMessaging {
	LoadResult loadFirmware(FirmwareConfig cfg);   // server: store, Init, messages, commands
	void stopFirmware();                           // between MessageRouter::Stop() and Shutdown()
	void unloadFirmware();                         // after MessageRouter::Close()

	// FwUpdateMessages.h, apart from FirmwareFeature.h: the client must not pull in firmwaremgmt.
	// client: reply messages, and an optional handler for FwUpdateApplyNotify.
	// The handler runs on a receive thread: short, never blocks.
	using FwNotifyHandler = std::function<void(CCMessage::FwResult, uint32_t version)>;
	void registerFwUpdateClient(FwNotifyHandler onNotify);
}
```

`loadFirmware` **nạp module trước, đăng ký handler sau cùng** (P4 của Tú): mở kho, `FirmwareMgmt::Init`, `LocalPeerMgmt::setFwVersion` với version đang chạy, rồi mới đăng ký bản tin và năm command. Lời gọi `setFwVersion` này **ghi đè** giá trị ban đầu mà `loadPeerMgmt` lấy từ khóa `[peer] fw_version`. Firmware tắt (cấu hình mặc định, thiếu `dir`) thì không ghi đè, `getdeviceinfo` vẫn trả version từ khóa đó. `MessageRouter` không gỡ được handler, nên nếu đăng ký trước mà nạp hỏng thì handler sẽ gọi vào module chưa nạp. Module chưa nạp thì mọi `accept...` trả `Drop`, không trả lời gì.

Cấu hình, mục `[fwupdate]` của file ini:

| Khóa | Phía | Mặc định |
|---|---|---|
| `enabled` | server | `true` |
| `dir` | server | không có; thiếu thì chức năng không bật |
| `version` | server | version dùng khi kho chưa có file version |
| `max_image_mb` | server | 128, tối đa 1024 [GIẢ ĐỊNH] |
| `session_timeout_s` | server | 300: hạn của một phiên, tính từ lúc mở (Lang chốt giá trị; việc cho cấu hình là [GIẢ ĐỊNH]; mục 5.4) |
| `reply_timeout_ms` | client | 2000 |
| `open_timeout_ms` | client | 15000: chờ reply mở phiên (mục 3.6) |
| `max_resends` | client | 3 |
| `busy_retries`, `busy_retry_ms` | client | 3 lần, cách 2000 [GIẢ ĐỊNH] |
| `block_size` | client | 1024 |

## 5. Từng layer, thread và khóa

### 5.1 Từng layer làm gì và không làm gì

| Layer | Làm | Không làm |
|---|---|---|
| `message` | Mã hóa, giải mã; bỏ gói sai kích thước | Không biết trạng thái phiên; không quyết `DataInvalid`, chỉ đưa lên độ dài khai và độ dài thật |
| `messaging` | Định tuyến; ở file riêng: lắp ráp chức năng, đọc cấu hình, nạp version lúc khởi động | Không giữ trạng thái hay luật firmware |
| `command` phía server | Gọi `FirmwareMgmt`, xếp việc chặn, trả lời, gửi notify | Không đọc trạng thái rồi tự quyết; không thấy `IFirmwareStore`, không chạm file |
| `command` phía client | Lái luồng của một lần nâng cấp: số lần gửi lại, hạn chờ, kết luận | Không giữ gì sau khi báo kết quả |
| `firmwaremgmt` | Trạng thái, mọi luật ở mục 3.4, hạn 5 phút của phiên, dọn ảnh dở, cập nhật version, chỗ chờ khởi động lại | Không biết bản tin trên dây, socket, worker; không gửi gì ra mạng |
| Kho lưu (`IFirmwareStore`) | Ghi, đọc lại tính CRC, áp dụng, xóa | Không biết phiên, khối, client; không tự quyết khi nào áp dụng |
| `peermgmt` | Danh sách peer online, version của chính mình | Không biết firmware |

### 5.2 Khóa: một khóa cho trạng thái, một quyền dùng kho

Cả module có **một khóa** (`ILock`) nằm trong `FirmwareUpdateSession`. Mỗi hàm làm trọn "kiểm trạng thái rồi đổi trạng thái" trong một lần giữ khóa. Khóa không bao giờ được giữ khi đọc ghi đĩa, khi gọi sang `LocalPeerMgmt`, `RemotePeerMgmt` hoặc khi ghi log. Ngoại lệ duy nhất là `IPeer::sameAddress`: nó chỉ so hai đối tượng không đổi và không lấy khóa nào.

Ghi đĩa mất thời gian nên không làm được dưới khóa. Thay vào đó mỗi lúc chỉ một bên có **quyền dùng kho** (`FwStoreJob`):

1. `accept...` chạy trên worker, dưới khóa: kiểm luật; nếu cần chạm kho thì đánh dấu kho bận và trả về `job`.
2. Việc chặn chạy trên blocking pool, không giữ khóa, dùng `job` để gọi kho.
3. Xong thì lấy khóa lần nữa: phiên vẫn còn đó thì ghi nhận kết quả; phiên đã bị hủy trong lúc ghi thì bỏ kết quả và trả `UnknownSession`.
4. Quyền dùng kho được trả ngay trong lần giữ khóa ghi nhận kết quả. `job` bị hủy mà chưa trả thì tự trả, kể cả khi việc không xếp được vào pool, khi code ném exception, hay khi hệ thống dừng giữa chừng.

Riêng `job` của việc áp dụng có **ba mức**, đổi dưới khóa; `job` bị hủy ở mức nào thì phiên xử lý theo mức đó (F4):

| Mức | `job` bị hủy lúc này thì phiên |
|---|---|
| Chưa chạy (pool đầy, hoặc hàng đợi bị bỏ khi dừng) | Trở lại Receiving, ảnh vẫn đủ; áp dụng lại được |
| Đang chạy | Giữ Applying. Trên thực tế không xảy ra, vì việc đang chạy cũng giữ `job`, và `apply()` có guard luôn ghi kết quả rồi đưa phiên về Idle, kể cả khi có exception giữa chừng (S2) |
| Đã xong | Không đổi gì: phiên đã về Idle từ lúc áp dụng xong. Không bao giờ quay lại "ảnh đã đủ" |

Hủy phiên, hoặc phiên hết hạn, để lại một **ảnh cần xóa**. Dấu này gắn với **số phiên** của ảnh đó (F5). Mở phiên mới thành công thì dấu cũ bị xóa trong cùng lần giữ khóa, vì việc mở đã bỏ ảnh cũ. Thread dọn kiểm dấu và lấy quyền dùng kho trong cùng một lần giữ khóa, nên không thể xóa nhầm ảnh của phiên mới. **Cờ ngắt việc kiểm CRC** cũng nằm trong từng `job`: hủy phiên A không ngắt nhầm việc của phiên B.

Nhờ vậy kho luôn chỉ có một bên dùng, hai gói giống nhau không thể ghi hai lần, và một client gửi dồn dập không chiếm hết 4 thread của blocking pool.

```mermaid
sequenceDiagram
  participant N as Thread nhận
  participant W as Worker (FwDataCommand)
  participant F as FirmwareMgmt và phiên
  participant B as Blocking pool
  participant K as Kho lưu
  N->>W: tạo command cho khối N
  W->>F: acceptBlock(session, from, N, ...)
  Note over F: giữ khóa: đúng phiên, đúng khối, đánh dấu kho bận
  F-->>W: Run, job
  W->>B: runBlocking(storeBlock)
  B->>K: write (không giữ khóa)
  B->>F: ghi nhận: chờ khối N+1, trả quyền dùng kho
  B-->>W: onJobResult
  W-->>N: ctx.reply (OK, N)
```

### 5.3 Việc nào chạy ở đâu

| Việc | Thread |
|---|---|
| Giải mã, định tuyến | Thread nhận |
| `accept...`, `status`, `abort`, trả lời, gửi notify | Worker |
| Mở file và giữ chỗ trên đĩa, ghi khối, đọc lại tính CRC, áp dụng; client đọc file ảnh | Blocking pool, qua `runBlocking` |
| Đóng phiên quá 5 phút, xóa ảnh dở | Thread dọn của `firmwaremgmt` |

- **Không callback nào của worker chạm đĩa.** `abort` chỉ đổi trạng thái, báo dừng việc kiểm CRC nếu đang chạy, và đánh thức thread dọn; thread dọn xóa file khi lấy được quyền dùng kho.
- **Hạn chờ của `runBlocking`:** mở file và ghi khối 10 giây, kiểm CRC 5 phút [GIẢ ĐỊNH]. Hết hạn thì command kết thúc, không trả lời; việc vẫn chạy tới hết và trạng thái vẫn đúng, client gửi lại sẽ nhận câu trả lời theo bảng 3.4 (với mở phiên: mục 3.6).
- **Riêng `apply`:** hạn đặt rất dài (24 giờ) [GIẢ ĐỊNH], vì chính command này phải gửi notify. Kho treo hẳn thì phiên ở Applying tới khi tiến trình khởi động lại.
- **Kết quả của `apply` không được phụ thuộc vào sự kiện báo xong** (F3). Hàng đợi của worker đầy thì sự kiện đó bị bỏ (`Worker::post` trong `platform/worker/worker.cpp`); khi đó không ai gửi notify. Vì vậy `apply()` đổi trạng thái phiên và ghi kết quả vào `job` **trước khi trả về**, còn `FwApplyCommand` đặt một timer 2 giây [GIẢ ĐỊNH] để tự hỏi `applyResult(job)`. Báo xong tới trước hay timer tới trước đều được, command chỉ xử lý một lần. Kết quả nằm trong `job` chứ không nằm trong phiên, vì phiên về Idle rồi thì có thể đã được phiên mới dùng lại.
- Với mở kho và ghi khối, sự kiện bị bỏ chỉ làm mất một reply; client gửi lại.
- Hai hàm chặn `open` và `storeBlock` chỉ nhận giá trị chép ra, không giữ con trỏ tới bản tin hay command.

### 5.4 Thread dọn và hạn 5 phút của phiên

Thread dọn tạo qua `ThreadFactory`, ngủ bằng `ICondition::waitUntil`, thức khi có việc xóa, đúng lúc phiên hết hạn, và chậm nhất 10 giây một lần. **Mỗi phiên có đúng 5 phút, tính từ lúc mở phiên** (Lang chốt 28/12/2026). Hết 5 phút mà phiên chưa sang Applying thì server đóng phiên và xóa ảnh dở.

- **Không gói nào làm mới hạn**, kể cả khối ghi thành công. Vì vậy không ai giữ phiên quá 5 phút được, dù gửi gì (F8). Cách này thay cho "im lặng 5 phút" của bản trước và đơn giản hơn: chỉ một hạn, một mốc thời gian.
- **Tính từ lúc mở kho xong**, tức lúc phiên sang Receiving và `session` được cấp [GIẢ ĐỊNH], để đĩa chậm không ăn vào thời gian truyền.
- **Chỉ áp cho giai đoạn Receiving**, tới khi `FwUpdateApply` được nhận; việc áp dụng đang chạy không bao giờ bị cắt [GIẢ ĐỊNH của Quân, chờ Lang xác nhận].
- **Giá trị cấu hình được**, khóa `session_timeout_s`, mặc định 300 giây [GIẢ ĐỊNH của Quân].
- **Đang ghi khối hoặc đang kiểm CRC lúc hết hạn:** chờ việc đó xong rồi mới đóng, vì kho chỉ có một bên dùng.

Phiên quá hạn bị phát hiện ở hai chỗ: khi có gói tới lúc kho rảnh, và khi thread dọn thức dậy đúng lúc hết hạn (kho đang bận thì ngay khi kho rảnh). Với gói tới: `FwDataRequest`, `FwUpdateApply` đúng phiên thì phiên bị đóng ngay và trả `UnknownSession`; `FwUpdateRequest`, kể cả gói lặp, thì phiên cũ bị đóng trước rồi request được xử lý như lúc Idle, nên không bao giờ trả lại `OK` cho một phiên đã hết hạn. Thời gian đo bằng đồng hồ đơn điệu.

**Hệ quả: cả ảnh phải truyền xong, kiểm CRC xong và được yêu cầu áp dụng trong 5 phút.** Các con số trong bảng là tính toán, và chưa trừ thời gian kiểm CRC:

| Cỡ khối | Ảnh 128 MiB cần | Nếu mỗi lượt gửi và chờ mất 10 mili giây thì truyền được tối đa |
|---|---|---|
| 1024 byte (mặc định) | khoảng 437 khối mỗi giây, tức dưới 2,3 mili giây một lượt | khoảng 29 MiB |
| 2020 byte (tối đa) | khoảng 222 khối mỗi giây, tức dưới 4,5 mili giây một lượt | khoảng 58 MiB |

Mỗi lần mất gói còn tốn thêm 2 giây chờ. Đã đo ngày 28/12/2026 trên WSL, qua `127.0.0.1`: khoảng 266 khối mỗi giây, tức khoảng 80 MB trong 5 phút với khối 1024 byte, chưa đủ cho ảnh 128 MiB (chi tiết: LLD client mục 4.7). Ảnh lớn thì phải tăng cỡ khối hoặc tăng `session_timeout_s`. Ảnh không kịp truyền trong hạn thì client nhận `UnknownSession`, truyền lại từ đầu tối đa 3 lần rồi báo thất bại, tức mất khoảng 20 phút mới biết là không được (mục 12.2).

Lúc khởi động, ảnh dở của lần chạy trước bị xóa. Client gửi tiếp vào phiên đã đóng thì nhận `UnknownSession`. Client khởi động lại giữa lúc truyền phải chờ hết 5 phút, trong lúc đó nhận `Busy`; Lang đã chấp nhận, không có luật thay phiên cũ.

### 5.5 Áp dụng, notify và khởi động lại

`FwApplyCommand` gửi notify, vì `firmwaremgmt` không biết socket. Nó lấy bản sao danh sách online từ `RemotePeerMgmt` và gửi cho từng peer một lần.

```mermaid
sequenceDiagram
  participant C as Client
  participant A as FwApplyCommand (worker)
  participant F as FirmwareMgmt và phiên
  participant B as Blocking pool
  participant L as LocalPeerMgmt
  participant R as RemotePeerMgmt
  C->>A: FwUpdateApply (session)
  A->>F: acceptApply: sang Applying, cấp job
  A->>B: runBlocking(apply), đặt timer hỏi lại 2 giây
  A-->>C: FwUpdateApplyReply (OK)
  B->>B: 1. kho áp dụng ảnh
  alt thành công
    B->>L: 2. setFwVersion(version mới)
    B->>F: 3. giữ khóa một lần
    Note over F: version đang chạy = bản mới, Applying sang Idle, ghi kết quả OK, trả quyền dùng kho
  else lỗi
    B->>B: xóa ảnh
    B->>F: giữ khóa một lần
    Note over F: Applying sang Idle, version giữ nguyên, ghi kết quả ApplyFail
  end
  B-->>A: báo xong (hoặc timer tự hỏi applyResult)
  A->>R: lấy danh sách peer online
  loop mỗi peer, một lần, từng lô 32
    A-)C: 4. FwUpdateApplyNotify (OK hoặc ApplyFail, version)
  end
  A->>F: 5. finishApply: nếu OK thì restartDevice (chỉ ghi log)
```

**Thứ tự khi áp dụng thành công:**

1. Kho áp dụng xong ảnh.
2. `LocalPeerMgmt::setFwVersion(version mới)`, gọi ngoài khóa của module.
3. Trong **một lần giữ khóa**: `FirmwareMgmt` nhận version đang chạy mới, phiên về Idle, kết quả ghi vào `job`, quyền dùng kho được trả.
4. Gửi notify.
5. `restartDevice()` bản giả, chỉ ghi log.

Vì sao xếp như vậy:

- **Thứ tự này do Lang chốt** (28/12/2026). Cùng ngày, trước đó Lang nói "phiên đang Idle thì cập nhật version thoải mái, vì sau này khởi động lại thật thì phiên cũng về Idle"; sau khi đội nêu trường hợp ở dòng dưới, Lang đồng ý đặt version trước rồi mới về Idle. Chốt sau thay chốt trước.
- **Bước 2 đứng ngay trước bước 3.** Client thấy `Idle` là hỏi `getdeviceinfo` ngay. Nếu phiên về Idle trước rồi mới đổi `LocalPeerMgmt` thì có một khoảng rất ngắn client đọc phải version cũ và báo thất bại nhầm. Đổi trước thì bảo đảm: **khi `FwUpdateStatus` trả được `Idle`, version mới đã có ở cả hai chỗ**. Trong khoảng ngắn giữa hai bước, `getdeviceinfo` đã trả version mới mà status còn là `Ongoing`; vô hại, vì ảnh đã được áp dụng xong. Không gộp bước 2 vào khóa vì khóa của module không được giữ khi gọi module khác.
- **Bước 3 gộp version và Idle vào một lần giữ khóa** (F2), nên không có lúc nào phiên đã Idle mà `FirmwareMgmt` còn nhớ version cũ. Đang chạy 1.0, áp dụng xong 1.3 thì gửi 1.2 nhận `VersionInvalid`; không hạ version được.

**Hệ quả của việc về Idle trước khi gửi notify** (F11): một phiên mới có thể mở ngay trong lúc notify của lần trước đang được gửi. Với code khởi động lại giả thì vô hại: `restartDevice()` chỉ ghi log, notify và kết quả của lần trước nằm trong `job` và command cũ nên không lẫn với phiên mới. Peer có thể nhận notify sau khi client đã kết luận xong (mục 3.5).

**Khi thay bằng khởi động lại thật, phải xem lại ba điểm:**

- Giữa lúc về Idle và lúc khởi động lại, phiên mới mở được rồi bị cắt ngang. Khi đó nên từ chối phiên mới từ lúc áp dụng xong tới lúc khởi động lại.
- `setFwVersion` ngay sau khi áp dụng là báo version mới trong khi vẫn đang chạy bản cũ. Khi đó bỏ bước 2, version mới được nạp lúc khởi động; và client phải kiểm version **sau khi** server khởi động lại, không phải ngay khi thấy `Idle`.
- `restartDevice()` chạy trên worker nên chỉ được đặt cờ hoặc đánh thức app, không tự dừng hệ thống.

Các điểm còn lại:

- **Áp dụng lỗi:** ảnh bị xóa, phiên về Idle, version ở cả hai chỗ giữ nguyên, notify mang `ApplyFail`, không gọi `restartDevice()`. Muốn thử lại phải truyền lại từ đầu [GIẢ ĐỊNH]. Kho ném exception thì cũng coi là `ApplyFail`. Exception sau khi kho đã áp dụng xong (ví dụ ở `setFwVersion`) thì kết quả vẫn là `OK`, vì ảnh đã được áp dụng [GIẢ ĐỊNH]; guard bảo đảm phiên luôn về Idle (S2).
- **Gửi notify lỗi hoặc ném exception** (F4): lỗi ở một peer thì đếm, ghi log một dòng và gửi tiếp cho peer sau; `finishApply` luôn được gọi, kể cả khi command chết giữa chừng, và chỉ có tác dụng một lần cho mỗi `job`. Trạng thái phiên không phụ thuộc vào việc gửi notify.
- **Gửi theo lô 32 peer** (F13), lô sau bằng timer ngắn, để một callback không gửi tới 256 gói liền. Lúc dừng hệ thống không dùng được timer nên gửi hết một lượt.
- **Không xếp được việc vào pool** (hàng đợi đầy): phiên trở lại Receiving với ảnh vẫn đủ, không trả lời; client gửi lại.
- **Không giữ kết quả lần áp dụng gần nhất sau khi notify đã gửi** [GIẢ ĐỊNH]. Client lỡ notify thì biết kết quả nhờ `FwUpdateStatus` rồi `getdeviceinfo`.
- `Context::sendNotify` và `LocalPeerMgmt::setFwVersion(uint32_t)` do lượt PeerMgmt cung cấp (mục 11).

### 5.6 Thứ tự khởi động và dừng

Một bảng chung cho cả server. Dừng theo chiều ngược lại với nạp.

| Bước | Khởi động | Ghi chú |
|---|---|---|
| 1 | `WorkerManagement::Init` | Worker và blocking pool. Firmware cần pool |
| 2 | `MessageRouter::Init` | |
| 3 | `loadPeerMgmt` | Phải trước firmware: `setFwVersion` gọi khi PeerMgmt chưa nạp thì không có tác dụng |
| 4 | `loadFirmware` | Mở kho, đọc version đang chạy, ghi đè vào `LocalPeerMgmt` giá trị ban đầu từ `[peer] fw_version`; đăng ký handler sau cùng. Firmware tắt thì giá trị ban đầu còn nguyên |
| 5 | `loadPerformance` | Độc lập với firmware |
| 6 | Mở cổng | Từ đây mới có gói tới |

| Bước | Dừng | Ghi chú |
|---|---|---|
| 1 | `MessageRouter::Stop()` | Không nhận thêm gói |
| 2 | `stopPerformance()`, `stopFirmware()`, `stopPeerMgmt()` | `stopFirmware`: từ chối việc mới, ngắt việc kiểm CRC, `join` thread dọn. Danh sách peer vẫn đọc được tới bước 5 |
| 3 | `WorkerManagement::Shutdown()` | Pool dừng trước: **bỏ việc còn trong hàng đợi**, chờ việc đang chạy. Sau đó từng worker dừng và gọi `onShutdown` của các command còn sống; lúc này vẫn gửi được |
| 4 | `MessageRouter::Close()` | Đóng cổng |
| 5 | `unloadPerformance()`, `unloadFirmware()`, `unloadPeerMgmt()` | Xóa dữ liệu của module |

Thiếu blocking pool, kho không mở được hoặc `loadPeerMgmt` hỏng thì chức năng không bật, server vẫn chạy. Ở bước 2, ba hàm stop không phụ thuộc nhau nên thứ tự giữa chúng không ảnh hưởng tới tính đúng; các LLD ghi theo bảng này cho thống nhất.

### 5.7 Dừng đúng lúc đang áp dụng

Client đã nhận `OK` cho `FwUpdateApply`, nhưng việc áp dụng có thể chưa bắt đầu. Có **hai trường hợp** (F9):

| Trường hợp | Ảnh | Notify |
|---|---|---|
| `apply` **đang chạy** trên blocking pool | `Shutdown` chờ tới xong, ảnh được áp dụng | `FwApplyCommand::onShutdown` đọc `applyResult` và gửi kết quả thật. Không gọi `restartDevice()` |
| `apply` **còn trong hàng đợi**, hoặc tới lượt sau khi `stopFirmware()` đã chạy | **Không được áp dụng**, kho không bị chạm; ảnh bị xóa ở lần khởi động sau | `onShutdown` gửi `ApplyFail` [GIẢ ĐỊNH] |

Trong cả hai trường hợp client vẫn kết luận bằng `getdeviceinfo` khi server chạy lại, và phải truyền lại từ đầu nếu ảnh chưa được áp dụng. Tiến trình bị giết đột ngột thì không có notify nào.

**Giới hạn của notify lúc dừng (S4):** từ `MessageRouter::Stop()` không còn heartbeat mới, nên nếu `apply` còn chạy hơn 15 giây sau đó thì mọi dòng trong danh sách peer đã quá hạn, `onShutdown` không gửi được notify cho ai. Chấp nhận, không thêm cơ chế.

**Giới hạn:** kho treo hẳn trong một lời gọi thì `Shutdown()` chờ mãi. Kho phải tự có hạn cho mọi thao tác của nó.

## 6. Các phương án

### 6.1 Cả chức năng

| Phương án | Mô tả | Ưu | Nhược, rủi ro |
|---|---|---|---|
| (a) Giữ nguyên, không làm | Platform không có nâng cấp firmware | Không tốn công, không thêm rủi ro bảo mật | Mất một chức năng Lang cần; mã `0x12xx` bỏ trống |
| (b) Khôi phục version 1 | `git revert a3c0382` | Có sẵn, đã qua review | Đúng thứ Lang thấy quá dài; phải chuyển sang `ctx.reply` và `IPeer` |
| (c) Giữ giao thức version 1, viết gọn code | Sắp xếp lại module và command | Không đổi bản tin | Phần lớn độ dài do giao thức sinh ra nên giảm được ít |
| **(d) Version 2** | Giao thức mới, ba trạng thái, mỗi request một command | Ước lượng giảm khoảng một phần ba số dòng; server dễ kiểm hơn vì mọi luật nằm trong một bảng | Không tương thích version 1; không truyền tiếp được sau khi mất phiên |

### 6.2 Các lựa chọn bên trong

| Việc | Đã chọn | Đã cân nhắc và không chọn |
|---|---|---|
| Báo kết quả áp dụng | Notify tới mọi peer online (Lang) | Trả `ApplyFail` trong `FwUpdateStatusReply` (Quân đề xuất): ít code hơn, nhưng chỉ bên hỏi mới biết |
| Trạng thái phiên | Ba trạng thái và cờ "ảnh đã đủ" (Lang) | Tám trạng thái như version 1 |
| Nơi giữ phiên | Singleton trong `firmwaremgmt` (Lang chốt singleton) | Một command sống suốt phiên: phải chuyển gói giữa các command, đúng chỗ làm version 1 dài |
| Client khởi động lại giữa chừng | Chờ hết 5 phút (Lang) | Phiên mới của cùng `peer_id` thay phiên cũ (Quân đề xuất) |
| `FwUpdateRequest` lặp của chính phiên đang có | Bỏ khi đang mở, trả lại `OK` cùng `session` khi đã mở (Lang) | Luôn `Busy`: đĩa chậm hoặc mất một gói là khóa chức năng 5 phút. Chỉ tăng hạn chờ của client: không cứu được khi mất reply |
| Lúc nào đổi version | Ngay trước khi phiên về Idle (Lang) | Đổi sau khi về Idle: client có thể đọc phải version cũ. Đổi trong `restartDevice()` sau khi gửi notify (Tú): phiên phải giữ Applying suốt lúc gửi |
| Hạn của phiên | Đúng 5 phút từ lúc mở (Lang) | Im lặng 5 phút, gói nào cũng làm mới: giữ được phiên vô hạn. Chỉ tính tiến triển, kèm hạn tổng 60 phút (Tú): không giới hạn cỡ ảnh chặt như vậy, nhưng hai hạn |
| Bảo vệ kho | Một khóa ngắn và một quyền dùng kho | Khóa thứ hai giữ suốt lúc ghi đĩa: gói lặp làm các thread của pool đứng chờ nhau |
| Gói lặp khi đang ghi hoặc đang kiểm | Bỏ, client gửi lại | Ghi nhớ transaction id mới nhất để trả lời khi xong (bản nháp): thêm trạng thái dùng chung giữa các command |
| Ai đóng phiên quá hạn | Thread dọn trong module | Timer trong một command: cần một command sống mãi chỉ để giữ timer |
| Bên gửi notify | `FwApplyCommand` | Module firmware tự gửi: module phải biết messaging, trái luật layer |

## 7. Khuyến nghị

Chọn phương án (d), theo đúng các điểm Lang đã chốt. Lý do: độ dài của version 1 nằm ở giao thức, nên chỉ đổi giao thức mới giảm được thật; và khi mọi luật nằm trong một bảng trả lời (mục 3.4), cả code lẫn test đều đối chiếu được từng ô.

## 8. Ảnh hưởng

| Nơi | Ảnh hưởng |
|---|---|
| `platform/worker`, `platform/peermgmt` | Không sửa: dùng `Context::sendNotify` và `LocalPeerMgmt::setFwVersion` có sẵn từ lượt PeerMgmt. Khóa `[peer] fw_version` được giữ (Quân chốt, Y1): là giá trị ban đầu, `loadFirmware` ghi đè khi firmware bật |
| `platform/message`, `messaging`, `command`, `firmwaremgmt` | File mới ở mục 4.3; không sửa hành vi của file có sẵn |
| Build | `firmwaremgmt` vào `platform/Makefile` (giữ CRLF) và `tests/Makefile`; không thêm thư viện ngoài |
| `server` | Gọi `loadFirmware`, `stopFirmware`, `unloadFirmware`; bỏ qua tín hiệu `SIGXFSZ` khi dùng kho file; thêm file ini mẫu |
| `client` | Tham số `--fw <file> <version>`; in notify nhận được |
| `m2m` | Không ảnh hưởng |
| `tests` | Các ca ở mục 10 |
| `docs/ARCHITECTURE.md` | Sau khi Lang duyệt: viết lại §4.9; sửa §2 (cây thư mục), §3 (layer), §4.5 (dải MsgID, notify đầu tiên), §4.7 (thứ tự dừng), §6 (app mẫu) |
| Tương thích | Không nói chuyện được với bản version 1. Trên `main` không còn version 1; [CẦN XÁC NHẬN: có thiết bị nào đang chạy version 1 ngoài thực địa không] |
| Hiệu năng | Mỗi khối là một lượt gửi rồi chờ. Tính toán, chưa đo: ảnh 128 MiB, khối 1024 byte, 10 mili giây một lượt thì khoảng 22 phút; khối 2020 byte thì khoảng 11 phút. Cả hai đều vượt hạn 5 phút của phiên, xem mục 5.4 |

## 9. Kế hoạch chuyển đổi

Làm và commit thẳng trên `main`. Mỗi commit build được và qua các ca của nó.

| Thứ tự | Commit | Người | Điều kiện |
|---|---|---|---|
| 0 | Lượt PeerMgmt xong tới commit K7 của nó, gồm mọi thứ ở mục 11 (có `sendNotify`, `setFwVersion`, `FwVersion.h`) | theo đề xuất PeerMgmt | Lang duyệt cả hai đề xuất |
| 1 | `Message`: mã bản tin, mã kết quả, mười một lớp bản tin | Long | 0 |
| 2 | `Firmware`: `firmwaremgmt`, kho file, build | Hưng | 1 |
| 3 | `Command`, `Messaging`: năm command phía server, notify, hàm load, ini. Không bỏ khóa `[peer] fw_version` | Long | 2 |
| 4 | `Command`: `FwUpdateCommand` phía client | Long | 3 |
| 5 | `Apps`: `server`, `client`, `tests/app_run.sh` | Long, Vân | 4 |
| 6 | `Docs`: `ARCHITECTURE.md` | Dũng | 5 |

Vân viết test từ LLD cùng lúc dev code. Trước commit 5 không app nào dùng chức năng này, nên hệ thống chạy như hiện nay. Quay lui bằng `git revert` từ commit cuối ngược lên; khi đang chạy thì tắt bằng `enabled = false`.

## 10. Kế hoạch test

**Tổng 28 ca (server 14, client 14)** sau khi gộp và thêm theo review LLD của Tú (Quân chốt). **Hai LLD là nơi giữ danh sách và tên ca**: mục kế hoạch test của `docs/LLD-fw-update-v2-server.md` và `docs/LLD-fw-update-v2-client.md`.

| Nhóm | Phải kiểm |
|---|---|
| Bản tin | Đúng từng byte trên dây; gói sai cỡ bị bỏ |
| Server: bảng trả lời | Từng ô của bảng 3.4, gồm cột đang mở, cột đủ byte chưa kiểm CRC, gói lặp, độ dài sai |
| Server: kho và phiên | Kho chỉ một bên dùng; hủy lúc đang ghi; hạn 5 phút; ghi lỗi, sai CRC; kho file an toàn |
| Server: áp dụng và dừng | Thứ tự version, Idle, notify, chỗ chờ khởi động lại; mất sự kiện báo xong; dừng khi `apply` đang chạy và khi còn trong hàng đợi |
| Client | Mất reply ở từng bước; mã lỗi; `block` ngoài miền; kết luận theo version; luôn kết thúc đúng một lần |
| Hai app thật | Nâng cấp xong và từ chối version không mới hơn; client bị giết giữa chừng. Ghi lại số khối mỗi giây đo được, để biết ảnh lớn nhất truyền kịp trong 5 phút |

Ba ca Tú thấy còn thiếu, đã đưa vào tổng trên:

1. Pool từ chối việc mở kho, sau đó vẫn mở lại được (S1).
2. Client gửi lỗi liên tục ở bước chờ kết quả vẫn kết thúc (C1), và có gửi hủy khi kết thúc ở bước đó (C2).
3. Quan trọng nhất: `FwUpdateCommand` thật chạy với command server thật trong cùng tiến trình, kho giả mở chậm, kênh làm rơi và nhân đôi gói.

Vượt khung 10–20 ca của mức M4, vì chức năng có hai phía độc lập, mỗi kịch bản lệch Tú nêu là một lỗi đã chỉ ra được, và cả hai phía đều đọc dữ liệu mạng không tin cậy. Từng phía thì vẫn trong khung.

Version 1 đã bị xóa nên không có "code cũ" để kiểm ca đỏ; thay vào đó Vân làm hỏng tạm một luật cho vài ca chính để chắc ca đó bắt được lỗi. Đổi qua lại giữa `1.2.3` và số (`FwVersion.h`) do lượt PeerMgmt kiểm (K3), không tính ở đây.

Mức M4 làm như M3: các ca này chạy thêm với asan và tsan (5 lần); một lượt đủ bộ khi cả chức năng xong. Quan trọng nhất với tsan: bảng trả lời, mở lặp, kho bận, hủy lúc đang ghi, hạn phiên, áp dụng và dừng hệ thống.

## 11. Cần gì từ PeerMgmt

Quân chốt (P1 trong báo cáo review): cả bảng dưới đây thuộc lượt PeerMgmt, firmware version 2 chỉ dùng, không thêm lại.

| Cần | Dùng để |
|---|---|
| `ctx.reply(rsp)` | Mọi command phía server trả lời |
| `ctx.requestPeer()` trả `CCPeer::PeerPtr` | Truyền `from` xuống `FirmwareMgmt` |
| `IPeer::sameAddress(other)`, header `peermgmt/IPeer.h` không kéo theo `transport` | So bên gửi với bên mở phiên. `peer_id` không dùng được vì gói thường không mang nó |
| `RemotePeerMgmt::listOnline()` trả bản sao danh sách, đọc được cả trong `onShutdown` | Gửi notify. Cùng địa chỉ mà `peer_id` mới thì dòng mới thay dòng cũ (Lang chốt 28/12/2026), nên một client chạy lại không nhận notify hai lần |
| `getdeviceinfo` | Client kiểm version; `{}` nghĩa là không biết |
| `Context::sendNotify(msg, to)` | Gửi notify, transaction id bằng 0, không chờ trả lời |
| `LocalPeerMgmt::setFwVersion(uint32_t)` | Đưa version vào lúc khởi động và sau khi áp dụng; gọi được từ mọi thread, nhiều lần, sau khi `loadPeerMgmt` xong |
| `platform/message/FwVersion.h` | Đổi qua lại giữa `1.2.3` và u32 |

## 12. Rủi ro, cổng PO và ý kiến của Dũng

### 12.1 Rủi ro bảo mật (cổng G5)

Lang đã chấp nhận rủi ro không xác thực ở version 1 (xác thực peer hoãn, QĐ-041). Phạm vi của version 2 hiện nay: app mẫu chỉ nghe trên `127.0.0.1`, kho chỉ ghi file, không cài đặt gì.

**`127.0.0.1` không có nghĩa là tin cậy** (F10). Mọi tài khoản trên cùng máy đều gửi được gói tới cổng 3388. Nếu server chạy bằng root thì một tài khoản thường ghi được một file tới 128 MiB do root sở hữu. Với kho cài đặt thật, đó là đường chiếm quyền root, kể cả khi chưa mở cổng ra mạng.

Vì vậy có **hai điều kiện dừng**. Gặp một trong hai thì phải quay lại bảng này và xử lý trước:

- **(A) Mở cổng ra mạng**, tức nghe trên địa chỉ khác `127.0.0.1`.
- **(B) Dùng kho cài đặt thật**, kể cả khi vẫn chỉ nghe `127.0.0.1`.

Sáu rủi ro cần Lang chấp nhận hoặc từ chối (theo báo cáo review của Tú, gồm cả phần của PeerMgmt):

| # | Rủi ro | Mức hiện nay | Đang giảm bằng | Phải xử lý trước khi |
|---|---|---|---|---|
| 1 | Ai gửi được gói tới server cũng nạp được firmware: không kiểm người gửi, ảnh không có chữ ký, CRC-32 chỉ phát hiện lỗi truyền | Thấp tới Trung bình; Cao khi gặp (A) hoặc (B) | `127.0.0.1`; kho chỉ ghi file | (A) hoặc (B) |
| 2 | Một bên mở phiên rồi giữ, không ai khác nâng cấp được | Trung bình | Mỗi phiên tối đa 5 phút, không gói nào kéo dài được (Lang chốt). Kẻ phá vẫn mở lại được phiên mới sau đó | (A) |
| 3 | Kẻ giả mang `peer_id` của client thật: notify đi nhầm chỗ, hoặc client tạm biến khỏi danh sách peer. Không cần giả địa chỉ nguồn; kịch bản ở mục 8 của đề xuất PeerMgmt | Thấp; Trung bình khi gặp (A) | Client kết luận bằng `getdeviceinfo`, không bằng notify | (A) |
| 4 | Kẻ giả làm đầy danh sách 256 peer, client thật không nhận notify | Thấp | Như dòng 3; giới hạn 256 | (A) |
| 5 | Server bị lợi dụng để gửi gói tới máy khác | Thấp: gói trả lời nhỏ | Notify không mang `session` hay dữ liệu nhạy cảm | (A), hoặc khi `getdeviceinfo` có thêm nhiều trường |
| 6 | Client không kiểm câu trả lời đến từ đâu (đã chấp nhận ở bước 3) | Thấp: phải đoán đúng transaction id | Client kiểm miền của `block` (mục 3.5); app chỉ hiển thị notify | (A) |

Tú đề nghị Lang chấp nhận cả sáu trong đúng phạm vi hiện nay, kèm hai điều kiện dừng ở trên; Dũng đồng ý.

Ngoài ra, ai biết `session` và giả được địa chỉ nguồn thì hủy được phiên hoặc chèn được khối; `session` là số ngẫu nhiên 64 bit và ảnh được kiểm CRC. `session` không được ghi ra log mức INFO trở lên.

### 12.2 Rủi ro khác

- **Ảnh phải truyền xong trong 5 phút.** Với khối 1024 byte, ảnh 128 MiB cần khoảng 437 khối mỗi giây liên tục; đo được khoảng 266 (WSL, `127.0.0.1`). Không đạt thì nâng cấp luôn thất bại, và client truyền lại vô ích tối đa 3 lần trước khi báo. Ảnh lớn thì phải tăng cỡ khối (tối đa 2020 byte) hoặc `session_timeout_s`. Chi tiết ở mục 5.4.
- **Kích thước ảnh:** `length` do client khai, tới 4 GiB. Server từ chối trên giới hạn cấu hình (mặc định 128 MiB) và giữ đủ chỗ trên đĩa ngay lúc mở phiên, nên hết đĩa thì biết ngay từ đầu.
- **Ghi file khi chạy bằng root:** không tên file hay đường dẫn nào lấy từ mạng. Thư mục kho phải là đường dẫn tuyệt đối và tồn tại; kho không kiểm chủ sở hữu, quyền ghi hay liên kết của thư mục nữa, việc đó thuộc về bên cài đặt (Lang 29/12/2026, QĐ-077; trước đó kho giữ cách kiểm của version 1); file tạo mới với quyền `0600`. Kho không chạy file ảnh.
- **Notify bị mất:** UDP không bảo đảm tới nơi và notify chỉ gửi một lần. Client không bật heartbeat thì không nhận được.
- **Việc phụ thuộc:** chưa có PeerMgmt thì chưa làm được từ commit 2 trở đi (`firmwaremgmt` cần `IPeer` và `LocalPeerMgmt`; command cần `ctx.reply` và `sendNotify`).

### 12.3 Cổng PO chạm tới

G2 (a), kiến trúc: duyệt tài liệu này. G5: chấp nhận hoặc từ chối sáu rủi ro ở 12.1. Không chạm G4 (không xóa file, không thêm thư viện).

### 12.4 Ý kiến của Dũng

Thiết kế ở trên theo đúng các điểm đã chốt. Ba điểm nêu ở bản trước (D1 trả lời lại gói mở phiên bị lặp, D2 mã riêng cho version cũ, D3 lúc cập nhật version) Lang đã chốt ngày 28/12/2026, xem mục 13, dòng 39 tới 41 và 44. Các điểm còn lại, Lang không đổi thì giữ nguyên:

| # | Điểm | Mức | Lý do | Đề xuất |
|---|---|---|---|---|
| D4 | "Cả hai trường hợp đều chắc chắn có notify" | Thấp | Server chủ động gửi trong cả hai trường hợp, kể cả khi dừng có thứ tự (mục 5.7), nhưng không bảo đảm được khi tiến trình bị giết đột ngột, khi gói mất, hoặc khi dừng mà `apply` còn chạy hơn 15 giây (mục 5.7) | Hiểu là "server cố gửi", không phải "client luôn nhận"; client đã có đường hỏi `getdeviceinfo` |
| D5 | Chưa có chữ ký ảnh | Cao, trước khi dùng thật | Xem 12.1, dòng 1 | Không làm ở version này; đưa vào backlog như điều kiện bắt buộc trước khi dùng kho thật |
| D6 | Phiên chỉ 5 phút, trong khi server nhận ảnh tới 128 MiB (cấu hình được tới 1024 MiB) | Trung bình, khi chạy qua mạng thật | Hai giới hạn không khớp nhau: 10 mili giây một lượt thì chỉ kịp khoảng 29 MiB. Server vẫn nhận mở phiên cho ảnh chắc chắn không kịp | Giữ 5 phút làm mặc định như Lang chốt; đo tốc độ thật rồi mới chỉnh cỡ khối hoặc hạn |

## 13. Quyết định của Lang đã đưa vào tài liệu này

"25–26/12" là buổi thảo luận đầu, bản nháp không ghi riêng từng ngày.

| # | Điểm đã chốt | Ngày |
|---|---|---|
| 1 | Làm version 2 vì version 1 quá dài; làm cả client và server | 25/12/2026, 26/12/2026 |
| 2 | Dùng lại MsgID của version 1; mỗi tiến trình chỉ có một version | 25–26/12/2026 |
| 3 | `FwUpdateRequest` gồm `version`, `length`, `crc`, cùng kiểu và thứ tự với version 1 | 25–26/12/2026 |
| 4 | `FwUpdateReply` có `status`; server bận thì trả `Busy` | 25–26/12/2026 |
| 5 | `FwDataRequest` mang `session`, `block`, `dataLength`, `data`; `session` lấy từ bước mở phiên | 25–26/12/2026 |
| 6 | `FwDataReply` gồm `status`, `block`; khi `OK` là khối vừa nhận, khi lỗi là khối server đang chờ | 25–26/12/2026 |
| 7 | Reply mang đúng transaction id của request | 25–26/12/2026 |
| 8 | Dùng tên `block` và `WrongBlock`, thay cho `sequence` | 25–26/12/2026 |
| 9 | Một kiểu mã kết quả chung cho mọi reply, với các mã `OK` đến `Idle` ở mục 3.2 | 25–26/12/2026 |
| 10 | Khối đầu là 1, tăng dần; khối 0 là kết thúc; server chỉ nhận đúng khối đang chờ và ghi nối đuôi | 25–26/12/2026 |
| 11 | Server kiểm CRC xong mới trả lời khối 0 | 25–26/12/2026 |
| 12 | Server nhớ địa chỉ bên đã mở phiên | 25–26/12/2026 |
| 13 | Chưa có lần nâng cấp nào thì trả `UnknownSession` | 25–26/12/2026 |
| 14 | `FwUpdateApply` chỉ mang `session`; reply chỉ có `status`, trùng transaction id; sai phiên là `UnknownSession`, ảnh chưa xong là `UnfinishImage` | 26/12/2026 |
| 15 | Server trả lời `FwUpdateApply` ngay, trước khi áp dụng | 26/12/2026 |
| 16 | Có `FwUpdateStatus` mang `session`; `Ongoing` khi đang áp dụng; `Idle` khi chưa apply hoặc đã xong. `Ongoing`, `Idle` nằm chung kiểu mã kết quả | 26/12/2026 |
| 17 | `Idle` có hai nghĩa, client phân biệt nhờ thứ tự; `FwUpdateStatusReply` không mang version | 26/12/2026 |
| 18 | Sau khi server khởi động lại, client lấy version về để kiểm | 26/12/2026 |
| 19 | Kết quả áp dụng báo bằng notify, `OK` hoặc `ApplyFail`, tới tất cả client đang kết nối; cả hai trường hợp đều có notify | 26/12/2026 |
| 20 | Notify có `version`, không có `session` | 26/12/2026 |
| 21 | "Đang kết nối" lấy từ heartbeat: còn trong 3 chu kỳ là online; server nhớ bên gửi heartbeat | 26/12/2026 |
| 22 | `FwUpdateStatus` và notify cùng tồn tại | 26/12/2026 |
| 23 | Có `getdeviceinfo`; bản đầu chỉ trả version, sau thêm thông tin khác; reply là JSON `{"fwVersion":"1.2.3"}` | 26/12/2026 |
| 24 | Module `PeerMgmt` gồm `LocalPeerMgmt` (nguồn của `getdeviceinfo`) và `RemotePeerMgmt` (nguồn danh sách online) | 26/12/2026 |
| 25 | Việc khởi động lại do server làm | 26/12/2026 |
| 26 | Có bản tin hủy | 26/12/2026 |
| 27 | Client im lặng 5 phút thì server đóng phiên; client khởi động lại cũng chờ hết 5 phút, không có luật thay phiên cũ. Cách tính 5 phút: dòng 43 thay | 26/12/2026 |
| 28 | Có `FirmwareUpdateSession`, ba trạng thái Idle, Receiving, Applying | 28/12/2026 |
| 29 | Danh sách thông tin `FirmwareUpdateSession` giữ | 28/12/2026 |
| 30 | `FirmwareUpdateSession` là singleton | 28/12/2026 |
| 31 | `FwUpdateStatus` khi đang nhận ảnh trả `Receiving` | 28/12/2026 |
| 32 | Hủy mang `session`; được khi đang nhận ảnh; đang áp dụng thì không cho hủy, trả về thất bại | 28/12/2026 |
| 33 | Client chờ mỗi reply 2 giây, gửi lại tối đa 3 lần, cấu hình được | 28/12/2026 |
| 34 | Notify gửi một lần cho mỗi peer online | 28/12/2026 |
| 35 | Sau khi áp dụng thành công có khởi động lại; code nằm trong `FirmwareMgmt`, dạng code giả, chỉ ghi log | 28/12/2026 |
| 36 | Giữ các giá trị số: mã kết quả 0–10, notify `0x3204`, hủy `0x1206`/`0x2206`, `getdeviceinfo` `0x1401`/`0x2401` | 28/12/2026 |
| 37 | Bỏ firmware version 1 ngay, không chờ version 2 (thay chốt ngày 26/12/2026). Đã xóa ở `a3c0382` | 28/12/2026 |
| 38 | Command trả lời bằng `ctx.reply(rsp)` (Lang tạm đồng ý); PeerMgmt làm một lượt, trước firmware version 2 | 28/12/2026 |
| 39 | `FwUpdateRequest` lặp của chính phiên đang có (cùng địa chỉ, `version`, `length`, `crc`): đang mở kho thì bỏ, không trả lời; đã mở xong và chưa nhận khối nào thì trả lại `OK` cùng `session`. Client chờ reply mở phiên lâu hơn hạn mở kho của server. Bổ sung cho dòng 4 và 27, không thay | 28/12/2026 |
| 40 | Từ chối mở phiên vì version cũ thì trả `VersionInvalid` (mã mới) | 28/12/2026 |
| 41 | Phiên đang Idle thì version được cập nhật thoải mái, vì sau này khởi động lại thật thì phiên cũng về Idle. **Đã được dòng 44 thay cùng ngày** | 28/12/2026 |
| 42 | (PeerMgmt) Cùng địa chỉ mà `peer_id` mới thì thay dòng cũ trong danh sách | 28/12/2026 |
| 43 | "Một phiên nên chỉ 5 phút thôi": hạn 5 phút tính từ lúc mở phiên, không gói nào làm mới. Thay cách tính "im lặng 5 phút" ở dòng 27 và thay đề xuất hạn tổng của Tú (F8) | 28/12/2026 |
| 44 | Thứ tự sau khi áp dụng thành công: `LocalPeerMgmt` nhận version mới; rồi trong một lần giữ khóa `FirmwareMgmt` nhận version mới và phiên về Idle; rồi gửi notify; rồi `restartDevice()` bản giả chỉ ghi log. Lý do: về Idle trước thì client có thể còn đọc phải version cũ. Thay dòng 41 | 28/12/2026 |

## 14. [GIẢ ĐỊNH] chờ Lang xác nhận

Cột "Nguồn" ghi ai đưa ra giả định. Các số 5, 17, 18, 26 đã được chốt hoặc được thay nên bỏ khỏi bảng; các số khác giữ nguyên để tham chiếu cũ không sai.

| # | Giả định | Nguồn |
|---|---|---|
| 1 | `session` u64 nằm trong `FwUpdateReply`, server cấp ngẫu nhiên, khác 0; bằng 0 khi `Busy` | Quân |
| 2 | `block` u32, `dataLength` u16; khối 0 có `dataLength` bằng 0 | Quân |
| 3 | MsgID `0x1204`, `0x1205` và tên các lớp bản tin; tên kiểu `FwResult`; giá trị `Receiving` là 11 | Quân |
| 4 | Thứ tự và kiểu trường của notify; `version` trong notify là version của ảnh được yêu cầu áp dụng, kể cả khi `ApplyFail` | Quân |
| 6 | `UnknownSession` gồm cả sai số phiên và gói đến từ địa chỉ khác; áp dụng cho cả `FwUpdateApply` và hủy | Quân; Dũng mở rộng sang apply và hủy |
| 7 | `FwUpdateStatus` với phiên không đúng luôn trả `Idle` | Dũng, mở rộng từ giả định "Idle thì không kiểm số phiên" |
| 8 | `DataInvalid` gồm cả sai độ dài và vượt `length`; phiên không bị đóng | Quân; Dũng thêm việc giữ phiên |
| 9 | Sau `WriteFail` hoặc `CrcMismatch`, server xóa ảnh và đóng phiên. Kho lỗi khi đọc lại để kiểm CRC cũng là `WriteFail` | Quân; Lan thêm phần đọc lại |
| 10 | `VersionInvalid` mang giá trị 12. `length` bằng 0 hoặc ảnh quá lớn: `DataInvalid`. Kho hết chỗ hoặc không mở được: `WriteFail`. `Busy` chỉ khi bận thật | Quân; Dũng thêm phần `WriteFail` |
| 11 | Gói lặp trong lúc server đang ghi hoặc đang kiểm: bỏ, không trả lời. Khối 0 gửi lại sau khi đã `OK`: trả lại `OK`, kể cả khi đang Applying | **Dũng sửa:** bản nháp để server nhớ transaction id mới nhất và trả lời một lần khi xong; cách mới không cần trạng thái dùng chung giữa các command |
| 12 | Từ chối hủy khi đang Applying dùng mã `Ongoing`; `FwUpdateApply` gửi lại khi đang Applying cũng nhận `Ongoing` | Quân |
| 13 | Hủy đúng phiên trả `OK`, không có phiên trả `UnknownSession` | Quân |
| 14 | Client chờ reply của khối 0 60 giây; bắt đầu lại tối đa 3 lần sau `UnknownSession` | Quân |
| 15 | "Gửi lại tối đa 3 lần" hiểu là tổng 4 lần gửi; client dừng khi quá 3 lần `WrongBlock` không tiến trong một phiên (bản được duyệt ghi "3 lần liên tiếp"; cách đếm mới Lang đã chốt: Q-015 (A), QĐ-075); hỏi trạng thái mỗi 2 giây, tối đa 5 phút; gửi hủy một lần khi dừng vì lỗi | Dũng |
| 16 | Hạn 5 phút chỉ áp cho giai đoạn Receiving, từ lúc mở phiên tới khi `FwUpdateApply` được nhận; việc áp dụng đang chạy không bị cắt. Giá trị cấu hình được, mặc định 300 giây | Quân; **Lang xác nhận 28/12/2026 (Q-013)** |
| 19 | `FwApplyCommand` là bên gửi notify | Quân đề xuất một command; Dũng chọn command này |
| 20 | Áp dụng lỗi thì xóa ảnh, phải truyền lại; không lưu kết quả lần áp dụng gần nhất | Dũng |
| 21 | `FirmwareUpdateSession` nằm trong `platform/firmwaremgmt`, là phần bên trong của `FirmwareMgmt` | Dũng |
| 22 | Khối mặc định 1024 byte; ảnh tối đa mặc định 128 MiB, trần cấu hình 1024 MiB | Dũng, theo giá trị của version 1 |
| 23 | Client đọc cả ảnh vào bộ nhớ | Dũng |
| 24 | Hạn của việc chặn: 10 giây cho mở và ghi, 5 phút cho kiểm CRC, 24 giờ cho áp dụng; `FwApplyCommand` tự hỏi lại kết quả mỗi 2 giây | Dũng; Tú (F3) |
| 25 | Gặp mã kết quả lạ thì coi là thất bại | Quân |
| 27 | Mốc bắt đầu của hạn 5 phút là lúc mở kho xong; đang ghi hoặc kiểm CRC lúc hết hạn thì chờ việc đó xong rồi mới đóng phiên | Dũng |
| 28 | Client chờ reply mở phiên 15 giây; `Busy` thì thử lại 3 lần, cách 2 giây | Lan |
| 29 | Mất hết reply của `FwUpdateApply` thì client sang hỏi `FwUpdateStatus` thay vì dừng | Lan, Quân đồng ý |
| 30 | Chờ kết quả mà nhận `Receiving` thì gửi lại `FwUpdateApply`, tối đa 3 lần; hết 5 phút chờ thì báo "chưa biết kết quả" | Lan |
| 31 | `getdeviceinfo` trả `{}` hoặc không trả lời thì báo "không xác nhận được", tách khỏi thất bại | Tú (F12), Lan |
| 32 | Người dùng ngắt client thì client gửi hủy một lần; app chờ notify thêm tối đa 2 giây sau khi kết luận | Lan |
| 33 | Dừng server khi `apply` còn trong hàng đợi thì gửi notify `ApplyFail` | Lan |

**[CẦN XÁC NHẬN], sự thật đội chưa biết:** cỡ ảnh firmware thật và RAM của máy chạy client; có thiết bị nào đang chạy version 1 ngoài thực địa không; hệ file và tốc độ đĩa của máy server, tốc độ mạng giữa client và server (quyết định các hạn 10 giây và 5 phút có đủ không); server có chạy bằng root không và máy có tài khoản khác không (F10).

## 15. Review của Tú

Báo cáo đầy đủ: `docs/BAO-CAO-review-peermgmt-fw-v2-hld.md` (vòng 1, 28/12/2026, bản `c2456bf`).

**Kết luận của Tú:** đạt sau khi sửa F1 (Cao) và F2–F10 (Trung bình); đều sửa được bằng vài dòng luật, không đổi kiến trúc. Mô hình khóa đúng, không thấy deadlock hay use-after-free trong thiết kế. **Phải đọc lại phần sửa của F1.**

| Mã | Mức | Tóm tắt | Xử lý |
|---|---|---|---|
| F1 | Cao | Mở kho chậm hoặc mất reply mở phiên thì client tự nhận `Busy`, phiên khóa 5 phút, lặp lại mãi | **Sửa** (Lang chốt): 3.3, 3.4, 3.5, **3.6**. Tú đã đọc lại: đủ |
| F2 | TB | Áp dụng xong vẫn nhớ version cũ nên hạ version được | **Sửa**, khác đề xuất của Tú: version đổi ngay trước khi phiên về Idle, trước notify, không đổi trong `restartDevice()` (Lang chốt, 5.5) |
| F3 | TB | Sự kiện báo xong bị bỏ thì không có notify, phiên kẹt Applying | **Sửa:** 5.3. Kết quả ghi vào `job`, không vào phiên, vì phiên đã về Idle |
| F4 | TB | `job` hủy lúc Applying thì về đâu; gửi notify ném exception | **Sửa:** `job` ba mức (5.2); notify lỗi không ảnh hưởng trạng thái (5.5) |
| F5 | TB | Thread dọn xóa nhầm ảnh của phiên mới | **Sửa:** 5.2 |
| F6 | TB | Client dùng `block` từ mạng mà không kiểm miền | **Sửa:** 3.5 |
| F7 | TB | Không nói "khối đang chờ" khi đã đủ byte | **Sửa:** luôn là 0; tách cột ở 3.4 |
| F8 | TB (G5) | Một gói mỗi 4 phút là giữ phiên vô hạn | **Sửa**, theo Lang: 5 phút từ lúc mở phiên, không gói nào làm mới; không cần hạn tổng riêng (5.4) |
| F9 | TB | Việc áp dụng còn trong hàng đợi bị bỏ khi dừng | **Sửa:** 5.7 |
| F10 | TB (G5) | `127.0.0.1` không có nghĩa là tin cậy | **Sửa:** 12.1, hai điều kiện dừng |
| F11 | Thấp | Phiên mới chen vào giữa lúc về Idle và lúc khởi động lại | **Ghi tài liệu:** chấp nhận với code giả, theo thứ tự Lang chốt; phải xem lại khi khởi động lại thật (5.5) |
| F12 | Thấp | Bảng client thiếu vài trường hợp | **Sửa:** 3.5 |
| F13 | Thấp | Tới 256 notify trong một callback | **Sửa:** gửi theo lô 32 peer (5.5) |
| F14 | Thấp | Kho mẫu đổi tên hai file, không trọn vẹn khi lỗi giữa chừng | **Ghi tài liệu:** giới hạn của kho mẫu (4.3) |
| P1 | TB | Hai đề xuất ghi trùng và lệch chữ ký | **Sửa** (Quân chốt): thuộc lượt PeerMgmt (4.3, 8, 9, 11) |
| P4 | Thấp | Nạp hỏng giữa chừng mà handler đã đăng ký | **Sửa:** nạp module trước, đăng ký sau cùng (4.4) |

**Vòng đọc lại F1 và review LLD** (28/12/2026, `docs/BAO-CAO-review-peermgmt-fw-v2-lld.md`): F1 **đã xử lý đủ** cho cả bốn kịch bản. Không có phát hiện mức Cao; hai LLD firmware đạt sau khi sửa các điểm Trung bình (S1, C1, C2, Y1, Y2). S1 là một lỗ cùng họ với F1: việc mở kho không xếp được vào pool mà dấu "đang mở" không được xóa; luật ở mục 3.6 (phiên trở lại Idle) đã đúng, LLD server sửa theo. Các điểm chạm HLD này: Y1 (4.4, 5.6, 8, 9), S2 (5.2, 5.5), S4 (5.7), gộp ca test (10). Thứ tự `setFwVersion` (Y2) ở mục 5.5 giữ nguyên, đúng chốt của Lang (dòng 44).

## 16. Quyết định của Lang (PO)

**Duyệt** (Lang, 28/12/2026, Q-013, QĐ-071): "1. duyệt. 2.Duyệt. 3. Chấp nhận rủi ro bảo mật nhé. 4. Xác nhận. 5. Theo giả định. 6. Trả lời khi có, không chặn code." Câu 2 là đề xuất này: duyệt kiến trúc firmware version 2. Câu 3: Lang chấp nhận sáu rủi ro bảo mật ở mục 12.1 trong phạm vi chỉ nghe `127.0.0.1` và kho chỉ ghi file; trước khi mở cổng ra mạng hoặc dùng kho thật phải làm xác thực [điều kiện dừng do Quân đề xuất trong Q-013]. Câu 4: hạn 5 phút tính từ lúc mở phiên, chỉ áp cho giai đoạn nhận ảnh, cấu hình được (giả định 16 thành Lang chốt). Câu 5: các [GIẢ ĐỊNH] còn lại ở mục 14 được dùng như đã chốt. Code sau khi PeerMgmt xong.
