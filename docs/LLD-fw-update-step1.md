# LLD — Nâng cấp firmware, bước 1: CRC-32 và bản tin `FW_*`

| | |
|---|---|
| Phiên bản | 1.1 (24/12/2026), Lan soạn; **Dũng duyệt: Đạt có sửa** (mục 7) |
| Đề xuất / HLD | `docs/DE-XUAT-KT-fw-update.md` bản 5: mục 4.1–4.4, 5.1, 5.5, 6 (bước 1). Duyệt: Lang, QĐ-045. Chốt liên quan: QĐ-041 đến QĐ-044 |
| Code nền | `main` tại `c3a0436` |
| Nhánh thực hiện | `main` (QĐ-030) |
| Mẫu | `docs/LLD-ban-tin-thiet-bi-step2.md` |
| Chạm kiến trúc hệ thống | Có (dải MsgID `0x12xx`/`0x22xx`, định dạng bản tin), **đã duyệt ở QĐ-045**. LLD không thêm gì ngoài phạm vi đó: không đổi layering, không thêm module, không đổi `Makefile`/`SUBDIRS` |
| Tương thích | Tương thích ngược: chỉ thêm file, thêm hai hàm inline vào `DeviceMsgCodec.h`; không đổi API hay bản tin cũ |

## 1. Bối cảnh cần biết

- Header 14 byte, big-endian: MsgID u16, Length u16 (số byte VALUE), TID u64, SEQ u16 (`platform/message/IMessage.h`).
- `encode` **không** ghi Length và SEQ; router ghi bằng `stampWireLengthAndSeq`. Test tự gọi hàm này trước khi `decode`.
- `decode` trả số byte đã đọc (`14 + Length`) hoặc -1; không log.
- `DeviceReply` không dùng được: khi `STATUS != 0` nó bắt `Length == 1` (`DeviceReply.cpp:19-20`), trong khi reply `FW_*` luôn đủ trường. Nó cũng chỉ có một byte trạng thái.
- `DeviceRequest` không đặt lại trường khi `decode` hỏng, và chỉ nhận VALUE cố định; `FW_DATA` dài thay đổi. Vì vậy FW có cơ sở request riêng.
- `decode` của `DeviceRequest`/`DeviceReply` chép header trước rồi mới so MsgID, nên đối tượng giữ header lạ khi hỏng. Lớp FW kiểm trên byte thô trước rồi mới chép.
- Trần một bản tin: `MessageRouter::kMaxMsgSize = 2048`. `platform/message` không include `messaging`/`transport`.
- `DeviceMsgCodec.h` mới có `get/putU16`, `get/putU32`; chưa có u64.
- Dải `0x12xx`/`0x22xx`: đã grep `platform`, `server`, `client`, `m2m`, `tests`, `include`, chưa ai dùng làm MsgID. Chưa có hàm CRC-32 nào trong `platform/`.
- `platform/*/*.cpp` được gom bằng `wildcard`, object nằm phẳng một thư mục: tên `.cpp` mới phải không trùng.

```mermaid
flowchart TB
  subgraph UT["platform/utils"]
    CRC["crc32 / crc32Update<br/>namespace CCUtils"]
  end
  subgraph MS["platform/message, namespace CCMessage"]
    BASE["IIPBaseMessage (có sẵn)"]
    IDS["FwMsgIds.h<br/>MsgID, FwErr, FwState, hằng số"]
    COD["DeviceMsgCodec.h<br/>thêm getU64, putU64"]
    RQ["FwRequest"]
    RP["FwReply<br/>status, err"]
    RQS["FwStartRequest, FwDataRequest,<br/>FwEndRequest, FwApplyRequest,<br/>FwStatusRequest, FwAbortRequest"]
    RPS["FwStartReply, FwDataReply,<br/>FwEndReply, FwApplyReply,<br/>FwStatusReply, FwAbortReply"]
    BASE --> RQ --> RQS
    BASE --> RP --> RPS
    IDS --> RQ
    IDS --> RP
    COD --> RQS
    COD --> RPS
  end
  T["tests/fw_msg_test.cpp"] --> CRC
  T --> RQS
  T --> RPS
```

Mũi tên từ lớp cơ sở sang lớp con là quan hệ kế thừa; các mũi tên còn lại là "được dùng bởi" hoặc "test gọi".

## 2. Phạm vi

### 2.1 Trong phạm vi
CRC-32; MsgID, mã lỗi, trạng thái; hai lớp cơ sở và 12 lớp bản tin; 10 ca test.

### 2.2 Ngoài phạm vi
Đăng ký bản tin vào router (`FwUpdateMessages`), `FwSessionCommand`, `FwUpdateCommand`, `IFirmwareStore`, stub, sửa `server`/`client`, cờ hủy, sàn `chunk_max` (mục 5.5, việc của bước 2). Không sửa `ARCHITECTURE.md`/`DESIGN-*` (Dũng làm riêng).

### 2.3 Chỗ khác đề xuất và chỗ LLD chốt thêm

| Đề xuất | LLD | Lý do |
|---|---|---|
| 5.1: `FwRequests.{h,cpp}`, `FwReplies.{h,cpp}` | Mỗi lớp một cặp file tên bằng tên lớp; `FwRequests.h`, `FwReplies.h` chỉ là header gom | Theo chốt của Lang 19/12/2026 ("tách luôn các lớp bản tin") và khuôn `DeviceRequests.h`/`DeviceReplies.h` |
| 4.3: `status u8, err u8`, chưa định nghĩa giá trị | `status`: 0 OK, 1 FAIL; là kết quả của **request này**. `err`: lý do | Xem quy tắc ở 4.3 |
| 4.1: STATUS trả "FAILED + mã lỗi" | `status = OK`, `state = FAILED`, `err` = lý do phiên hỏng | Câu hỏi STATUS vẫn thành công |
| 4.3: `session` chỉ có giá trị khi OK | `FwStartReply` tự ghi 0 lên dây khi `status != OK` | Không lộ số phiên dù server gán nhầm |
| 4.2: kiểm `len > 0` | `decode` chấp nhận data 0 byte, `isValid()` trả false; bước 2 trả `BAD_LENGTH` | Theo lệ repo: `decode` chỉ kiểm cấu trúc, miền giá trị ở `isValid()`; client nhận được mã lỗi thay vì chỉ quá hạn |

## 3. Ràng buộc

- **C1** `platform/utils` và các file `Fw*` không include `messaging`, `transport`, `worker`, `command`.
- **C2** Mọi trường nhiều byte là big-endian, đọc/ghi qua `memcpy` (không ép con trỏ, không struct packed cho VALUE).
- **C3** `decode` không đọc quá `len` byte; mọi kiểm độ dài làm **trước** khi đọc trường.
- **C4** `decode` hỏng thì trả -1 và đối tượng về trạng thái mặc định (trường, data, TID, Length, SEQ; MsgID giữ đúng của lớp). Reply hỏng thì `ok() == false`.
- **C5** `encode` trả -1 và không ghi byte nào khi `len` không đủ; không ghi quá số byte trả về.
- **C6** Reply lỗi và reply OK của cùng một MsgID dài bằng nhau.
- **C7** CRC-32 không cấp phát, không lock, gọi được từ mọi thread.
- **C8** Không log trong `decode`/`encode`.

## 4. Thiết kế chi tiết

### 4.1 CRC-32 — `platform/utils/crc32.h`, `crc32.cpp`

```cpp
#ifndef CRC32_H_CCPLATFORM
#define CRC32_H_CCPLATFORM
#include <stddef.h>
#include <stdint.h>

namespace CCUtils {
	// CRC-32 IEEE 802.3 (same result as zlib crc32). data may be null only if len == 0.
	// Incremental: start from 0, feed the previous return value back in.
	uint32_t crc32Update(uint32_t crc, const void* data, size_t len);
	// One shot: crc32Update(0, data, len).
	uint32_t crc32(const void* data, size_t len);
}
#endif
```

- Đa thức `0x04C11DB7`, dạng phản xạ `0xEDB88320`; thanh ghi trong khởi tạo `0xFFFFFFFF`, XOR cuối `0xFFFFFFFF`.
- Giá trị **người gọi** truyền vào để bắt đầu là `0`; việc đảo nằm trong hàm:

```text
crc32Update(crc, data, len):
    r = crc ^ 0xFFFFFFFF
    với mỗi byte b: r = table[(r ^ b) & 0xFF] ^ (r >> 8)
    trả r ^ 0xFFFFFFFF
```

- Bảng 256 phần tử sinh lúc biên dịch (`constexpr`) trong `crc32.cpp`.
- Kết quả: `"123456789"` → `0xCBF43926`; dữ liệu rỗng → `0`.

### 4.2 MsgID, mã lỗi, trạng thái, hằng số — `platform/message/FwMsgIds.h`

| Bản tin | Request | Reply |
|---|---|---|
| FW_START | `0x1201` `kFwMsgStart` | `0x2201` `kFwMsgStartReply` |
| FW_DATA | `0x1202` `kFwMsgData` | `0x2202` `kFwMsgDataReply` |
| FW_END | `0x1203` `kFwMsgEnd` | `0x2203` `kFwMsgEndReply` |
| FW_APPLY | `0x1204` `kFwMsgApply` | `0x2204` `kFwMsgApplyReply` |
| FW_STATUS | `0x1205` `kFwMsgStatus` | `0x2205` `kFwMsgStatusReply` |
| FW_ABORT | `0x1206` `kFwMsgAbort` | `0x2206` `kFwMsgAbortReply` |

```cpp
enum class FwStatus : uint8_t { kOk = 0, kFail = 1 };
enum class FwErr : uint8_t { /* bảng dưới */ };
enum class FwState : uint8_t { /* bảng dưới */ };

constexpr uint16_t kFwDataFixedSize = 12;       // session u64 + offset u32
constexpr uint16_t kFwMaxDataSize = 2022;       // 2048 - 14 - 12
constexpr uint16_t kFwDefaultChunkSize = 1024;
// Data bytes that fit in one FW_DATA under a given message ceiling; 0..kFwMaxDataSize.
constexpr uint16_t fwDataCapacity(int maxMsgSize);
// major(8).minor(8).patch(16); compare as unsigned integers.
constexpr uint32_t fwVersion(uint8_t major, uint8_t minor, uint16_t patch);
```

| `err` | Giá trị | Nghĩa (server dùng từ bước 2) |
|---|---|---|
| `kNone` | 0 | Không lỗi |
| `kBadValue` | 1 | Trường ngoài miền (vd `size = 0`) |
| `kBusy` | 2 | Đang có phiên khác, hoặc chưa mở được phiên mới |
| `kWaitApply` | 3 | START khi file đã kiểm đang đợi APPLY |
| `kApplyMismatch` | 4 | APPLY không khớp version/CRC đang giữ |
| `kNoSession` | 5 | Sai `session` |
| `kWrongState` | 6 | Bản tin không hợp ở trạng thái này (vd ABORT khi APPLYING) |
| `kBadOffset` | 7 | `offset > next_offset` |
| `kBadLength` | 8 | Data rỗng, quá `chunk_max` hoặc vượt `size` |
| `kIncomplete` | 9 | END khi chưa đủ dữ liệu |
| `kTooLarge` | 10 | `size` quá giới hạn |
| `kNoSpace` | 11 | Không đủ chỗ chứa |
| `kOldVersion` | 12 | Version nhỏ hơn bản đang chạy |
| `kSameVersion` | 13 | Version bằng bản đang chạy `[GIẢ ĐỊNH Q-009]` |
| `kCrcMismatch` | 14 | CRC file không khớp |
| `kStoreFail` | 15 | Ghi/đọc/áp dụng lỗi |
| `kStoreTimeout` | 16 | Job quá hạn |

| `state` | Giá trị |
|---|---|
| `kIdle` | 0 |
| `kOpening` | 1 |
| `kReceiving` | 2 |
| `kVerifying` | 3 |
| `kVerified` | 4 |
| `kApplying` | 5 |
| `kClosing` | 6 |
| `kFailed` | 7 |

Version: `[GIẢ ĐỊNH]` u32 `major(8).minor(8).patch(16)`, theo mục 4.3 của đề xuất. `[CẦN XÁC NHẬN: dạng version thật của sản phẩm (số trường, miền giá trị, có hậu tố/build hay không)]`. Phương án khác: bốn trường u8, hoặc chuỗi độ dài cố định (khi đó phải viết luật so sánh).

### 4.3 Bố trí byte

"Offset" tính từ đầu VALUE (byte 14 của bản tin). Mọi số nguyên big-endian.

**Request**

| Bản tin | Offset | Trường | Kiểu | Byte | Length |
|---|---|---|---|---|---|
| FW_START | 0 | ver | u32 | 4 | 12 |
| | 4 | size | u32 | 4 | |
| | 8 | crc32 (cả file) | u32 | 4 | |
| FW_DATA | 0 | session | u64 | 8 | 12 + n, n = 0..2022 |
| | 8 | offset | u32 | 4 | |
| | 12 | data | byte[n] | n = Length − 12 | |
| FW_END | 0 | session | u64 | 8 | 8 |
| FW_APPLY | 0 | ver | u32 | 4 | 8 |
| | 4 | crc32 | u32 | 4 | |
| FW_STATUS | — | không có trường | | | 0 |
| FW_ABORT | — | không có trường | | | 0 |

Không có cờ `last`. `FW_APPLY` không có `session`.

**Reply** — mọi reply mở đầu `status u8` (offset 0), `err u8` (offset 1); Length cố định kể cả khi lỗi.

| Bản tin | Offset | Trường | Kiểu | Byte | Length |
|---|---|---|---|---|---|
| FW_START | 2 | session (0 khi `status != OK`) | u64 | 8 | 25 |
| | 10 | chunk_max | u16 | 2 | |
| | 12 | next_offset | u32 | 4 | |
| | 16 | state | u8 | 1 | |
| | 17 | held_ver | u32 | 4 | |
| | 21 | held_crc | u32 | 4 | |
| FW_DATA | 2 | next_offset | u32 | 4 | 6 |
| FW_END | 2 | next_offset | u32 | 4 | 7 |
| | 6 | state | u8 | 1 | |
| FW_APPLY | 2 | state | u8 | 1 | 3 |
| FW_STATUS | 2 | ver (bản đang chạy) | u32 | 4 | 27 |
| | 6 | boot_id | u32 | 4 | |
| | 10 | state | u8 | 1 | |
| | 11 | next_offset | u32 | 4 | |
| | 15 | size | u32 | 4 | |
| | 19 | held_ver | u32 | 4 | |
| | 23 | held_crc | u32 | 4 | |
| FW_ABORT | 2 | state | u8 | 1 | 3 |

`FW_STATUS` không trả `session`. `held_ver`, `held_crc` bằng 0 khi IDLE (server đặt, bước 2).

Quy tắc `status`/`err` (bên gửi bảo đảm):
- `status = FAIL` thì `err != kNone`.
- `status = OK` thì `err = kNone`, **trừ** reply mang `state = kFailed` để báo tình trạng phiên (FW_STATUS, FW_END lặp lại): `err` là lý do hỏng.

`decode` không ép quan hệ này và **giữ nguyên giá trị `err` và `state` lạ**. Lý do: ngay sau khi nâng cấp, client cũ hỏi STATUS server bản mới. Nếu từ chối reply chỉ vì server thêm một `state`, client sẽ báo "không liên lạc được" dù nâng cấp đã thành công. Client coi `err` lạ là lỗi chung, `state` lạ là "trạng thái khác". Chỉ `status > 1` bị từ chối.

**Bố trí ở bước này là cố định:** Length phải đúng bằng bảng trên, nên thêm trường vào một MsgID đã có sẽ làm bản cũ không đọc được. Sau này cần thêm trường (vd `boot_id` trong request STATUS khi có U-Boot) thì phải tính cách tương thích trong đề xuất của đợt đó.

### 4.4 Kích thước data của `FW_DATA`

```text
data tối đa = trần bản tin − header − session − offset
            = 2048 − 14 − 8 − 4 = 2022 byte
```

`fwDataCapacity(m)` = 0 nếu `m <= 26`, ngược lại `min(m − 26, 2022)`. Mặc định 1024; 1446 nếu cần không phân mảnh IP với MTU 1500. Việc chọn `chunk_max = min(cấu hình, fwDataCapacity(MessageRouter::maxMsgSize()))` và sàn của nó thuộc bước 2. Test đối chiếu `14 + 12 + kFwMaxDataSize == MessageRouter::kMaxMsgSize` để hai hằng số không lệch nhau.

### 4.5 Lớp cơ sở

```cpp
namespace CCMessage {
	// Base of every FW request. VALUE length is within [minLen, maxLen].
	class FwRequest : public IIPBaseMessage {
		public:
			int decode(uint8_t buf[], uint16_t len) final;
			int encode(uint8_t buf[], uint16_t len) const final;
			// Domain check of the fields. NOT called by decode.
			virtual bool isValid() const { return true; }
		protected:
			FwRequest(uint16_t msgId, uint16_t minLen, uint16_t maxLen);
			virtual void     readValue(const uint8_t* v, uint16_t n) = 0;  // minLen <= n <= maxLen
			virtual uint16_t valueSize() const = 0;
			virtual void     writeValue(uint8_t* v) const = 0;             // v has room for valueSize()
			virtual void     clearData() = 0;
		private:
			const uint16_t mExpectedId, mMinLen, mMaxLen;
	};

	// Base of every FW reply: VALUE = status(1) err(1) body, same length on success and failure.
	class FwReply : public IIPBaseMessage {
		public:
			FwStatus status() const { return mStatus; }
			FwErr    err() const { return mErr; }
			bool     ok() const { return mStatus == FwStatus::kOk; }
			void     setResult(FwStatus s, FwErr e) { mStatus = s; mErr = e; }
			int decode(uint8_t buf[], uint16_t len) final;
			int encode(uint8_t buf[], uint16_t len) const final;
		protected:
			FwReply(uint16_t msgId, uint16_t bodyLen);
			virtual void readBody(const uint8_t* b) = 0;     // exactly bodyLen bytes
			virtual void writeBody(uint8_t* b) const = 0;
			virtual void clearData() = 0;
		private:
			const uint16_t mExpectedId, mBodyLen;
			FwStatus mStatus = FwStatus::kOk;
			FwErr    mErr = FwErr::kNone;
	};
}
```

Giả mã `decode` (`FwReply`; `FwRequest` giống, khác ở bước 1 và 3):

```text
1. clearData(); status = FAIL; err = NONE      (request: chỉ clearData)
   setTID(0); setMsgLen(0); setSeq(0); setMsgID(expected)
2. len < 14                                  -> -1
3. reply: Length (byte thô) != 2 + bodyLen   -> -1
   request: Length ngoài [minLen, maxLen]    -> -1
4. len != 14 + Length (tính bằng uint32)     -> -1
5. MsgID (byte thô) != expected              -> -1
6. reply: status > 1                         -> -1
7. reply: readBody(...); request: readValue(..., Length)
8. chép header (IIPBaseMessage::decode); reply: gán status, err; trả len
```

`encode`: tính `total = 14 + Length`; `len < total` thì -1; ghi header rồi VALUE; trả `total`.

### 4.6 Các lớp bản tin — `platform/message`

| Lớp (file cùng tên) | Trường / API chính | `isValid()` |
|---|---|---|
| `FwStartRequest` `.h/.cpp` | `set(ver, size, crc)`, `ver()`, `size()`, `crc32()` | `size() > 0` |
| `FwDataRequest` `.h/.cpp` | `session()`, `offset()`, `data()` (`const std::vector<uint8_t>&`), `set(session, offset)`, `bool setData(const uint8_t*, size_t)` | `!data().empty()` |
| `FwEndRequest` `.h/.cpp` | `session()`, `setSession()` | — |
| `FwApplyRequest` `.h/.cpp` | `set(ver, crc)`, `ver()`, `crc32()` | — |
| `FwStatusRequest` `.h` | không trường | — |
| `FwAbortRequest` `.h` | không trường | — |
| `FwStartReply` `.h/.cpp` | `session`, `chunkMax`, `nextOffset`, `state`, `heldVer`, `heldCrc` | |
| `FwDataReply` `.h/.cpp` | `nextOffset` | |
| `FwEndReply` `.h/.cpp` | `nextOffset`, `state` | |
| `FwApplyReply` `.h/.cpp` | `state` | |
| `FwStatusReply` `.h/.cpp` | `ver`, `bootId`, `state`, `nextOffset`, `size`, `heldVer`, `heldCrc` | |
| `FwAbortReply` `.h/.cpp` | `state` | |

- Reply đặt trường theo lệ getter `x()` / setter `setX()`; mặc định mọi trường số bằng 0, `state = kIdle`; `clearData()` đưa về đúng mặc định đó.
- `setData` trả false và không đổi gì khi `n > kFwMaxDataSize` hoặc con trỏ null với `n > 0`. `data` được sao vào đối tượng, không trỏ vào bộ đệm nhận.
- Header guard theo khuôn `FW_START_REQUEST_H_CCPLATFORM`.
- `DeviceMsgCodec.h` thêm `getU64`, `putU64` (ghép hai lần u32, nửa cao trước).

### 4.7 Luồng

```mermaid
sequenceDiagram
  participant G as Bên gửi
  participant R as Router bên gửi
  participant N as Bên nhận
  G->>G: đặt trường, setTID
  G->>R: encode(buf) trả 14 + Length
  R->>R: stampWireLengthAndSeq(buf, n)
  R->>N: byte trên dây
  N->>N: đặt lại đối tượng, kiểm Length, MsgID, status
  alt hợp lệ
    N->>N: đọc trường, trả số byte
    Note over N: request: isValid() do handler gọi (bước 2)
  else thiếu, thừa hoặc sai
    N->>N: trả -1, đối tượng ở trạng thái mặc định
  end
```

## 5. Kế hoạch test

File mới `tests/fw_msg_test.cpp` (Vân). `tests/Makefile` tự nhận file test và `platform/utils/crc32.cpp` bằng `wildcard`, không phải sửa. Test không compile được trên code cũ (chưa có file).

| # | Tên ca | Kịch bản | Mong đợi |
|---|---|---|---|
| 1 | `fw_crc32_check_value` | `crc32("123456789", 9)` | `0xCBF43926` |
| 2 | `fw_crc32_incremental_equals_oneshot` | Bộ đệm 5000 byte; `crc32Update` theo đoạn 1, 7, 1024 byte và đoạn rỗng xen giữa | Bằng `crc32` một lần |
| 3 | `fw_crc32_empty` | `crc32(nullptr, 0)`; `crc32Update(x, nullptr, 0)` | `0`; giữ nguyên `x` |
| 4 | `fw_start_request_roundtrip` | encode, stamp, so từng byte, decode vào đối tượng khác | 26 byte đúng bố trí; ver, size, crc, TID khớp |
| 5 | `fw_data_request_one_byte` | data 1 byte, session có hai nửa khác nhau | 27 byte đúng thứ tự; roundtrip khớp |
| 6 | `fw_data_request_max_block` | data 2022 byte; thử `setData` 2023; `fwDataCapacity(2048, 1470, 26, 14)` | bản tin 2048 byte, roundtrip khớp; 2023 bị từ chối; 2022, 1444, 0, 0; hằng số khớp `kMaxMsgSize` |
| 7 | `fw_data_request_missing_field_rejected` | decode một bản đúng, rồi bản Length = 11, bản cắt cụt (`len < 14 + Length`), bản `len < 14` | -1; sau mỗi lần: session, offset, TID bằng 0, data rỗng |
| 8 | `fw_reply_error_keeps_next_offset` | `FwDataReply` FAIL/`kBadOffset`, next 4096; `FwStartReply` FAIL/`kWaitApply` có gán session | Length 6 và 25; next_offset còn nguyên; session trên dây là 0; held, state khớp |
| 9 | `fw_status_reply_all_fields` | OK + `state = kFailed` + `kCrcMismatch`, mọi trường khác nhau; thêm `err = 200`; thêm `state = 8`; thêm `status = 2` | 41 byte, mọi trường khớp; `err` và `state` lạ giữ nguyên; bản `status = 2` trả -1, `ok() == false`, trường về 0 |
| 10 | `fw_extra_bytes_rejected` | Với **cả 12 lớp**: decode bản đúng; thêm 1 byte mà không tăng Length; với 11 lớp VALUE cố định thêm byte và tăng Length; với DATA dùng Length = 12 + 2023; thêm một bản sai MsgID | Bản đúng được nhận (`14 + Length` theo bảng 4.3); mọi bản sai trả -1 và đối tượng về mặc định |

Ghi chú ca 6: `fwDataCapacity(1470)` = 1470 − 26 = 1444. Con số 1446 ở đề xuất 4.4 là khối tối đa với MTU 1500, ứng với bản tin 1472 byte.

Chỉ chạy 10 ca này (chạy trong WSL, không song song với lần test khác):

```powershell
wsl -e bash -lc 'cd /mnt/c/Works/ccplatform && make -C tests build/run_tests_plain && cd tests && rc=0; for t in fw_crc32_check_value fw_crc32_incremental_equals_oneshot fw_crc32_empty fw_start_request_roundtrip fw_data_request_one_byte fw_data_request_max_block fw_data_request_missing_field_rejected fw_reply_error_keeps_next_offset fw_status_reply_all_fields fw_extra_bytes_rejected; do ./build/run_tests_plain $t || rc=1; done; exit $rc'
```

Kiểm layering (mong đợi: không có dòng nào):

```bash
grep -nE '#include *["<](\.\./)?(messaging|transport|worker|command)/' platform/utils/crc32.* platform/message/Fw*
```

## 6. Thứ tự commit dự kiến

1. `Utils: add CRC-32` — `crc32.{h,cpp}` và ca 1–3.
2. `Message: add firmware update messages` — `FwMsgIds.h`, hai lớp cơ sở, 12 lớp, hai header gom, `get/putU64`, ca 4–10.

Thân commit theo `AGENTS.md` §4 (`Task:`, `Status:`, `Verify:`, `Agent:`).

## 7. Duyệt

**Dũng, 24/12/2026: Đạt có sửa** (bản 1.1). Đối chiếu với đề xuất bản 5, QĐ-041 đến QĐ-045 và code nền.

| Điểm | Phán quyết |
|---|---|
| Mỗi lớp một cặp file, header gom | Đồng ý |
| `status` là kết quả của request, `err` kèm `state = FAILED` là lý do phiên hỏng | Đồng ý |
| `FW_DATA` 0 byte: `decode` nhận, `isValid()` false, bước 2 trả BAD_LENGTH | Đồng ý |
| `FwStartReply` ghi `session = 0` khi bị từ chối | Đồng ý, đúng QĐ-043 |
| Giữ `err` lạ; từ chối `status > 1` | Đồng ý |
| Từ chối `state > 7` | **Sửa**: giữ nguyên `state` lạ (mục 4.3, 4.5, 4.7, ca 9). `readBody` vì thế trả `void` |
| `getU64`/`putU64` trong `DeviceMsgCodec.h` | Đồng ý |
| MsgID, 2022 byte, version u32 | Đồng ý; dạng version vẫn là `[GIẢ ĐỊNH]` |

Dũng thêm ghi chú "bố trí ở bước này là cố định" ở mục 4.3.

Đã kiểm: `held_ver`, `held_crc` có ở reply START và STATUS; `boot_id` ở STATUS; APPLY mang version và CRC; ABORT rỗng; Length từng bản tin cộng đúng. 10 ca khớp mục 6 bước 1 của đề xuất. Không đổi kiến trúc ngoài QĐ-045, không chạm Makefile hay `SUBDIRS`. Phân công: `platform/utils` là Hưng, `platform/message` là Long, `tests/` là Vân.
