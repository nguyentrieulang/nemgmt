# LLD — Bản tin thiết bị, bước 1: header 14 byte, router đóng dấu và kiểm Length

| | |
|---|---|
| Phiên bản | 1.1 (2026-12-19): Dũng duyệt **Đạt có sửa**, đã sửa thẳng D1–D5 (xem §9) |
| Đề xuất / HLD | `docs/DE-XUAT-KT-ban-tin-thiet-bi.md` bản 3, mục 1.1, 4.1, 5.1, 5.2, 6 (dòng "1. Header 14 byte"). Duyệt: Lang, QĐ-032 (19/12/2026), phương án (c)+(g)+(h), Length theo (B). Phiếu: GV-20261219-01 |
| Code nền | `main` tại `7618d36` |
| Nhánh thực hiện | `main` (QĐ-030), không tạo nhánh |
| Mẫu | `docs/LLD-transport-step7.md`, `docs/LLD-worker-ledger-step1.md` |
| Chạm kiến trúc hệ thống | Có (định dạng bản tin trên dây, trần kích thước transport). **Đã được Lang duyệt** ở QĐ-032; LLD đi đúng phương án đó, không lệch |
| Tương thích | **Không tương thích ngược trên dây** (header 12 → 14 byte, nghĩa mới của Length). Hai đầu cùng bản build (QĐ-032 điểm 6). API nguồn: xem §2.4 |

---

## 1. Bối cảnh cần biết (code hiện tại, `7618d36`)

| # | Sự thật đã đọc trên code | Chỗ |
|---|---|---|
| B1 | Header 12 byte, packed, lưu thô big-endian: `mMsgID, mLen, mTidSeq, mTidRnd`; `kMsgHeaderSize = sizeof(MsgHdr_t)` kèm `static_assert == 12` | `platform/message/IMessage.h:11-22` |
| B2 | `IIPBaseMessage::decode/encode` chỉ `memcpy` đúng `kMsgHeaderSize` byte, trả `kMsgHeaderSize`; không đụng Length | `IMessage.cpp:10-21` |
| B3 | `getMsgLen/setMsgLen` có sẵn; bản tin mới có `Length = 0` (header khởi tạo 0) | `IMessage.h:59-60, 78` |
| B4 | Chỉ `HeartbeatMsg` tự đặt Length, theo nghĩa "cả bản tin": `setMsgLen(kMsgHeaderSize)` | `HeartbeatMsg.cpp:6`; comment "12-byte header" `HeartbeatMsg.h:11, 14` |
| B5 | `SampleMsg` chỉ có header (không VALUE), không đặt Length | `sample_msg.cpp:23-26, 37-43` |
| B6 | `MessageRouter::send`: encode vào mảng stack `kMaxMsgSize`, `return -1` nếu `n < 0 \|\| n > kMaxMsgSize`, rồi `sendBytes`. **Không đóng dấu Length** | `MessageRouter.cpp:205-221` |
| B7 | `MessageRouter::onReceive` kiểm thứ tự: Stop, kênh tồn tại, `len < 0 \|\| len > kMaxMsgSize` (droppedTooLong), `buf == nullptr \|\| len < kMsgHeaderSize` (droppedShort), `msgKindOf(id) == Unknown` (droppedBadMessage), factory/handler, `decode`. **Không đọc `mLen`** | `MessageRouter.cpp:223-285` |
| B8 | `kMaxMsgSize = 1024`, `static_assert(kMaxMsgSize == CCTransport::kMaxPayload)`; `kMaxPayload = 1024` | `MessageRouter.h:38-39`, `IEndpoint.h:10` |
| B9 | `RouterStats` có `droppedShort, droppedTooLong, droppedBadMessage, droppedUnknownTid, droppedNoHandler, droppedNoWorker, droppedNoChannel, routedReplies, droppedStopped`; bộ đếm là `std::atomic<uint64_t>` toàn cục, `Reset()` về 0 | `MessageRouter.h:22-32`, `MessageRouter.cpp:61-70, 104-112, 287-300` |
| B10 | `UdpEndpoint::onReadable` có mảng stack `kMaxPayload + 1` (1 byte thừa để phát hiện datagram quá dài) và **bỏ datagram > kMaxPayload ngay ở endpoint**, nên router không bao giờ thấy chúng | `UdpEndpoint.cpp:74-93`; `sendTo` trả -1 nếu `len > kMaxPayload` `:101` |
| B11 | `FifoEndpoint`: khung `u16 frameLen, u16 pathLen, path, payload`; `kMaxFrameLen = 2 + kMaxPathLen(255) + kMaxPayload`; `static_assert(2 + kMaxFrameLen <= PIPE_BUF)`; mảng stack `sendTo` `kHeaderLen + kMaxPathLen + kMaxPayload`; khung có payload > `kMaxPayload` bị coi là hỏng (xóa bộ đệm) | `FifoEndpoint.cpp:18-20, 247, 255, 272, 276`; `FifoEndpoint.h:26` |
| B12 | Ba app mẫu (`server/server.cpp`, `client/client.cpp`, `m2m/client.cpp`) chỉ gọi `registerMessage`, `registerCommand`, `openUdp`; **không** chứa số 12, 1024, `kMsgHeaderSize`, `setMsgLen`. Command mẫu `SamplePeriodicRequestCommand`, `SampleResponderCommand` tạo `SampleMsg` và gọi `ctx.sendRequest/sendReply` (qua `MessageRouter::send`) | grep `server client m2m platform/command` |
| B13 | `PeerMonitor::answerHeartbeat` và `HeartbeatCommand` gửi `HeartbeatMsg` qua `MessageRouter::send` (nên được đóng dấu) | `PeerMonitor.cpp:54-60`, `HeartbeatCommand.cpp:45` |
| B14 | Nhiều test dựng gói bằng `msg.encode(...)` rồi gọi thẳng `onReceive`, **không qua `send`**. `TestIpMsg` (test_helpers) và `OomIp` đặt `setMsgLen(kMsgHeaderSize)`: sau khi `kMsgHeaderSize = 14` thì Length = 14 trên gói dài 14 byte, **trái luật `len == 14 + Length`**, nên các test này sẽ bị bỏ gói (§4.8) | `tests/test_helpers.h:196`, `tests/ledger_oom_main.cpp:634` |
| B15 | Bộ test chạy một tên mỗi lần: `./build/run_tests_plain <tên>` (khớp đúng tên, một tên) | `tests/test_main.cpp:24-37` |

### Hình 1 — Thành phần và chỗ phải sửa

```mermaid
flowchart LR
  subgraph msg["platform/message (Long)"]
    imsg["IMessage.h/.cpp: MsgHdr_t thêm mSeq, kMsgHeaderSize = 14, getSeq/setSeq, hàm đọc/đóng dấu Length và SEQ"]
    hb["HeartbeatMsg: bỏ setMsgLen, Length = 0"]
    smp["SampleMsg: không đổi code"]
  end
  subgraph rt["platform/messaging (Long)"]
    router["MessageRouter: send đóng dấu Length và SEQ = 0; onReceive kiểm len == 14 + Length; setMaxMsgSize; droppedBadLength"]
  end
  subgraph tr["platform/transport (Long)"]
    ie["IEndpoint.h: kMaxPayload 1024 → 2048"]
    udp["UdpEndpoint: mảng stack theo trần mới"]
    fifo["FifoEndpoint: kMaxFrameLen và PIPE_BUF theo trần mới; khung không đổi"]
  end
  subgraph apps["server / client / m2m"]
    app["Không đổi mã nguồn; build lại cùng bản header 14 byte"]
  end
  subgraph tst["tests (Vân)"]
    t["message_test, router_test, transport_test, test_helpers.h, ledger_oom_main.cpp"]
  end
  imsg --> router
  hb --> router
  smp --> router
  router -->|"kMaxMsgSize == kMaxPayload"| ie
  ie --> udp
  ie --> fifo
  router --> app
  t -.->|"kiểm"| router
```

---

## 2. Phạm vi

### 2.1 Trong phạm vi (bước 1)
1. Header 14 byte: `MsgID(2) · Length(2) · TID(8) · SEQ(2)` rồi VALUE; `MsgHdr_t` thêm `mSeq`; `kMsgHeaderSize = 14`; `getSeq/setSeq`.
2. **Length = số byte VALUE**, không tính header (QĐ-032 điểm 2). Gói hợp lệ khi `len == 14 + Length`.
3. `MessageRouter::send` đóng dấu `Length = n − 14` và `SEQ = 0` sau `encode`. `onReceive` kiểm `len == 14 + Length` với mọi transport; sai thì bỏ và đếm `droppedBadLength`. **Hai việc cùng một commit** (§7).
4. Heartbeat: bỏ `setMsgLen(kMsgHeaderSize)`, `Length = 0`, dài 14 byte. `SampleMsg` không tự đặt Length.
5. SEQ không có nghĩa trên UDP và FIFO tên: gói SEQ ≠ 0 vẫn vào handler, router không đọc SEQ ở nhánh nhận.
6. Kích thước tối đa: trần compile-time 2048 (`kMaxPayload`, `kMaxMsgSize`); giá trị chạy của router cấu hình được qua `setMaxMsgSize`, kẹp vào `[kMsgHeaderSize, 2048]`; gói dài hơn bị `droppedTooLong`.
7. `FifoEndpoint` giữ nguyên định dạng khung. App mẫu build lại. Không cần tương thích với bản 12 byte.
8. Sửa test đang dùng nghĩa cũ và thêm các ca ở §5.

### 2.2 Ngoài phạm vi (bước sau, **không thiết kế ở đây**)
- MsgID lệnh thiết bị, lớp bản tin thiết bị, command thiết bị (bước 2).
- `IFrameEndpoint`, `FrameChannel`, thread nhận + hàng đợi của kênh FPGA, kiểm reply đúng kênh, `TidTable` lưu kênh (bước 3a).
- FRAME_TYPE, chia/ghép mảnh, `FrameSplitter/FrameAssembler`, `kMaxAssembledSize`, hạn ghép (bước 3b). Bước 1 chỉ để chỗ: SEQ 2 byte có trong header và router không dùng nó.
- Đổi định dạng khung `FifoEndpoint`; đặt trần riêng cho UDP; ini/cấu hình ngoài cho kích thước tối đa (hiện chỉ có API trong code).

### 2.3 Chỗ khác HLD (đề xuất đã duyệt)

| Đề xuất / HLD | LLD này | Lý do |
|---|---|---|
| Mục 5.1: "`kMaxMsgSize` thành giá trị cấu hình trong trần", chưa nói API | Thêm `MessageRouter::setMaxMsgSize(int)` / `maxMsgSize()`; chỉ router kẹp theo giá trị chạy, **endpoint luôn dùng trần compile-time** | Endpoint không biết router; giữ `transport` không phụ thuộc `messaging` (C1). [GIẢ ĐỊNH G1] — Dũng duyệt |
| Mục 4.1 (dòng "Giá trị chạy chỉ đặt một lần trước `openEndpoint`… kẹp về trần và ghi log") | `setMaxMsgSize` gọi được từ mọi thread (atomic); **khuyến nghị** gọi trước `openUdp/openFifo`. Đổi khi đang chạy vẫn an toàn: một gói đang xử lý dùng giá trị cũ hoặc mới, không hỏng bộ nhớ (mảng stack theo trần compile-time). Kẹp thì ghi `WARN` | Atomic rẻ hơn ràng buộc "một lần" mà không ai kiểm được; giữ ý "kẹp và ghi log" của đề xuất (Dũng, D2) |
| Mục 4.1: `onReceive` kiểm Length (không nói thứ tự so với MsgID) | Kiểm Length **trước** `msgKindOf` và `decode` | Gói sai Length luôn đếm `droppedBadLength` dù MsgID lạ; không decode gói đã biết là hỏng. [GIẢ ĐỊNH G3] |
| Mục 6, dòng bước 1: "app mẫu server/client đổi theo" | **Không sửa mã nguồn** `server/`, `client/`, `m2m/`; chỉ build lại (`apps-check`) | grep (B12) cho thấy app không chứa hằng header hay Length |
| Mục 6: "gói 2049 byte `droppedTooLong`" | Với UDP và FIFO thật, gói 2049 byte bị **endpoint** bỏ trước (B10, B11), router không đếm. `droppedTooLong` chỉ đếm gói tới router: gọi thẳng `onReceive`, kênh giả, hoặc gói trong khoảng `(maxMsgSize, 2048]` khi đã hạ giá trị chạy | Đúng với code hiện tại; test phải gọi `onReceive` trực tiếp |
| Mục 5.1 (Test): liệt kê `message_test`, `transport_test:82-85, 366, 381`, `router_test:263` | Thêm: `transport_test.cpp:127, 223-224` (1025 → 2049), `router_test.cpp:82` (1025), `:235-236`, `:377-378` (12 → 14), `tests/test_helpers.h:196` hệ quả B14 | grep lại (§4.9) |

### 2.4 Tương thích

| Hạng mục | Kết quả |
|---|---|
| Dây | **Không tương thích**. Gói 12 byte cũ: `len < 14` thì `droppedShort`; gói 14+ byte của build cũ không tồn tại. Không crash |
| `IIPBaseMessage` | Thêm `getSeq/setSeq` (tương thích nguồn). `setMsgLen` giữ nguyên chữ ký; khi gửi qua router, giá trị bị ghi đè |
| `getMsgLen()` | Nghĩa đổi: sau `decode` là số byte VALUE (trước đây không ai dùng). Code ngoài repo đọc nó như "cả bản tin" sẽ sai [CẦN XÁC NHẬN: còn code nào ngoài repo đọc `getMsgLen`?] |
| `kMaxPayload`, `kMaxMsgSize` | Giá trị 1024 → 2048. Code cứng số 1024 sẽ lệch (grep trong repo: chỉ test, §4.9) |
| `RouterStats` | Thêm một trường cuối `droppedBadLength`; tương thích nguồn |
| App (`ccplatform.h`, `Context`, `ICommand`…) | Không đổi |

---

## 3. Ràng buộc

| # | Ràng buộc (kiểm chứng được) |
|---|---|
| C1 | Layering giữ nguyên: `platform/transport` không include `message`, `command`, `worker`, `messaging`. `static_assert(kMaxMsgSize == CCTransport::kMaxPayload)` vẫn ở `MessageRouter.h`. Kiểm: `grep -rnE '#include .*(message\|messaging\|command\|worker)' platform/transport` rỗng |
| C2 | Thứ tự byte trên dây: big-endian cho mọi trường; `MsgHdr_t` packed; `sizeof == 14`; `offsetof(mLen) == 2`, `offsetof(mTidSeq) == 4`, `offsetof(mSeq) == 12` (`static_assert`) |
| C3 | `Length` = số byte VALUE của gói trên dây; tối đa `2048 − 14 = 2034`, vừa `uint16_t` (`static_assert(kMaxMsgSize - kMsgHeaderSize <= 0xFFFF)`) |
| C4 | `send`: sau khi `encode` thành công, **luôn** ghi `Length = n − 14` và `SEQ = 0` vào buffer, bất kể giá trị app đặt; không có đường gửi byte thô bỏ qua `encode` ở router |
| C5 | `onReceive`: thứ tự kiểm cố định: Stop → kênh → `len > max` (hoặc `< 0`) → `len < 14` hoặc `buf == nullptr` → `len == 14 + Length` → loại MsgID → factory/`decode` → định tuyến. Mỗi gói bị bỏ tăng **đúng một** bộ đếm |
| C6 | Gói có SEQ ≠ 0 không bị bỏ ở bước 1; router không đọc SEQ khi nhận |
| C7 | Heartbeat luôn dài 14 byte, `Length = 0`, sau khi qua `send` |
| C8 | Giá trị chạy `maxMsgSize()` thuộc `[kMsgHeaderSize, kMaxMsgSize]` mọi lúc; đọc/ghi bằng `std::atomic<int>`, không cần khóa; `Reset()` đặt lại `kMaxMsgSize` |
| C9 | Mảng stack: `send` 2048 byte, UDP 2049 byte, FIFO gửi `4 + 255 + 2048 = 2307` byte, FIFO đọc `tmp[4096]` (không đổi). Không cấp phát heap mới trên đường nhận hay gửi |
| C10 | FIFO: một khung ghi nguyên tử: `2 + kMaxFrameLen = 2 + (2 + 255 + 2048) = 2307 ≤ PIPE_BUF` (Linux 4096). `static_assert` ở `FifoEndpoint.cpp:20` giữ nguyên và tự kiểm giá trị mới |
| C11 | Không thêm thread, lock, phụ thuộc, thư viện (G4). Không đổi `SUBDIRS`/Makefile |
| C12 | File có sẵn giữ kiểu xuống dòng (đa số LF); comment tiếng Anh, thụt lề tab, header guard cũ |

---

## 4. Thiết kế chi tiết

### 4.1 Bố cục byte của header

Hình 2 — header 14 byte (big-endian):

```mermaid
flowchart LR
  a["offset 0-1: MsgID (u16)"] --> b["offset 2-3: Length (u16) = số byte VALUE"] --> c["offset 4-7: TidSeq (u32)"] --> d["offset 8-11: TidRnd (u32)"] --> e["offset 12-13: SEQ (u16)"] --> f["offset 14..: VALUE (Length byte)"]
```

| Offset | Độ dài | Trường | `MsgHdr_t` | Ghi chú |
|---|---|---|---|---|
| 0 | 2 | MsgID | `mMsgID` | nibble cao `1/2/3` = request/reply/notify |
| 2 | 2 | Length | `mLen` | **số byte VALUE**, không gồm header. Router đóng dấu khi gửi, kiểm khi nhận |
| 4 | 4 | TidSeq | `mTidSeq` | 32 bit cao của TID |
| 8 | 4 | TidRnd | `mTidRnd` | 32 bit thấp của TID |
| 12 | 2 | SEQ | `mSeq` | mới. Bước 1: gửi 0, nhận không dùng. Không nằm trong TID |
| 14 | `Length` | VALUE | (không thuộc `MsgHdr_t`) | do lớp bản tin dẫn xuất ghi/đọc |

### 4.2 `platform/message/IMessage.h` (hiện tại `:11-22, 53-79`)

```cpp
#include <stddef.h>   // offsetof

// 14-byte header, every field big-endian on the wire. Stored as raw bytes:
// decode copies them and does not convert; getters convert once.
typedef struct __attribute__((__packed__)) {
	uint16_t mMsgID;    // offset 0
	uint16_t mLen;      // offset 2: number of VALUE bytes that follow the header
	uint32_t mTidSeq;   // offset 4
	uint32_t mTidRnd;   // offset 8
	uint16_t mSeq;      // offset 12: fragment sequence (0 until fragmentation is introduced)
} MsgHdr_t;

namespace CCMessage {
	constexpr uint16_t kMsgHeaderSize = sizeof(MsgHdr_t);
	static_assert(kMsgHeaderSize == 14, "IP message header is 14 bytes");
	static_assert(offsetof(MsgHdr_t, mLen) == 2 && offsetof(MsgHdr_t, mSeq) == 12,
	              "IP message header layout changed");
	constexpr size_t kMsgLenOffset = offsetof(MsgHdr_t, mLen);
	constexpr size_t kMsgSeqOffset = offsetof(MsgHdr_t, mSeq);

	// Raw-buffer helpers for the router (it holds bytes, not a message object).
	// wireValueLength: Length field of buf; requires len >= kMsgHeaderSize.
	inline uint16_t wireValueLength(const uint8_t* buf) {
		uint16_t v; memcpy(&v, buf + kMsgLenOffset, sizeof(v)); return ntohs(v);
	}
	// stampWireLengthAndSeq: writes Length = total - kMsgHeaderSize and SEQ = 0.
	// Requires buf holding an encoded message of total bytes, kMsgHeaderSize <= total <= 0xFFFF + 14.
	inline void stampWireLengthAndSeq(uint8_t* buf, int total) {
		uint16_t len = htons(static_cast<uint16_t>(total - kMsgHeaderSize));
		uint16_t seq = 0;
		memcpy(buf + kMsgLenOffset, &len, sizeof(len));
		memcpy(buf + kMsgSeqOffset, &seq, sizeof(seq));
	}
	...
}
```

`IIPBaseMessage` (thêm, cạnh `getMsgLen/setMsgLen`):

```cpp
	// Number of VALUE bytes (not counting the header). The router overwrites it on send.
	uint16_t getMsgLen() const { return ntohs(mMsgHdr.mLen); }
	void     setMsgLen(uint16_t len) { mMsgHdr.mLen = htons(len); }
	// Fragment sequence. The router sets it to 0 on send; unused until fragmentation exists.
	uint16_t getSeq() const { return ntohs(mMsgHdr.mSeq); }
	void     setSeq(uint16_t seq) { mMsgHdr.mSeq = htons(seq); }
```

`IMessage.h` cần `#include <string.h>` cho `memcpy` (nay chỉ `.cpp` include). `IMessage.cpp:10-21` không đổi mã: `decode/encode` đã dùng `kMsgHeaderSize`; `mMsgHdr{}` zero cả `mSeq`. Cập nhật comment `:11-12`.

### 4.3 Heartbeat và Sample

`HeartbeatMsg.cpp:4-8` sau khi sửa:
```cpp
HeartbeatMsg::HeartbeatMsg(uint16_t id) {
	setMsgID(id);
	// No VALUE: Length stays 0 (the router also stamps it on send).
	setTID(0);
}
```
`HeartbeatMsg.h:11, 14`: comment thành "Heartbeat request or reply: the 14-byte header only, no payload" và "Sets the id and tid = 0; Length is 0." `SampleMsg`: không đổi mã (B5). Mọi lớp bản tin dẫn xuất có VALUE sau này (bước 2) chỉ nối VALUE sau header trong `encode` và trả tổng số byte; **không** đặt Length.

### 4.4 `platform/messaging/MessageRouter.{h,cpp}`

`MessageRouter.h` (hiện tại `:22-32, 38-39`):
```cpp
struct RouterStats {
	... // existing fields unchanged
	uint64_t droppedStopped    = 0;   // received after Stop()
	uint64_t droppedBadLength  = 0;   // len != kMsgHeaderSize + Length (new)
};
...
// Compile-time ceiling of one message on the wire (header + VALUE). Equals the transport ceiling.
static constexpr int kMaxMsgSize = 2048;
static_assert(kMaxMsgSize == CCTransport::kMaxPayload, "router and transport sizes differ");
static_assert(kMaxMsgSize - CCMessage::kMsgHeaderSize <= 0xFFFF, "Length must fit in u16");

// Runtime limit of one message (header + VALUE) for send() and onReceive(). Default kMaxMsgSize.
// bytes is clamped into [CCMessage::kMsgHeaderSize, kMaxMsgSize]; returns the value in effect.
// Any thread; call it before openUdp/openFifo. A clamped value logs a WARN.
// Endpoints are not affected: they always use the compile-time ceiling.
static int setMaxMsgSize(int bytes);
static int maxMsgSize();
```
`MessageRouter.cpp`: thêm `std::atomic<uint64_t> gDroppedBadLength{0}` và `std::atomic<int> gMaxMsgSize{MessageRouter::kMaxMsgSize}` cạnh `:61-70`; `Reset()` (`:96-112`) thêm `gDroppedBadLength = 0; gMaxMsgSize = kMaxMsgSize;`; `stats()` (`:287-300`) thêm `s.droppedBadLength = gDroppedBadLength.load();`. `setMaxMsgSize`: `clamp (WARN nếu bytes != v) → gMaxMsgSize.store(v); return v;`.

`send` (hiện tại `:217-220`) sau khi sửa:
```cpp
uint8_t buf[kMaxMsgSize];
int cap = maxMsgSize();
int n = msg.encode(buf, static_cast<uint16_t>(cap));
if (n < CCMessage::kMsgHeaderSize || n > cap) return -1;   // encode failed or too long
CCMessage::stampWireLengthAndSeq(buf, n);                  // Length = n - 14, SEQ = 0
return channel->sendBytes(buf, n, to.addr);
```
(`n < 0` cũ nay gộp vào `n < 14`: một `encode` trả `< 14` là lỗi của lớp dẫn xuất.) Gửi quá dài: trả -1, **không đếm** [GIẢ ĐỊNH G2; phương án khác: thêm `droppedSendTooLong`].

`onReceive` (hiện tại `:233-242`) sau khi sửa, phần mới đánh dấu `// NEW`:
```cpp
if (len < 0 || len > maxMsgSize()) { gDroppedTooLong++; return; }
if (buf == nullptr || len < CCMessage::kMsgHeaderSize) { gDroppedShort++; return; }
// NEW: the Length field must match the bytes that arrived, on every transport.
if (len != CCMessage::kMsgHeaderSize + CCMessage::wireValueLength(buf)) { gDroppedBadLength++; return; }
uint16_t idRaw = 0; ... (unchanged: MsgID, msgKindOf == Unknown -> droppedBadMessage, factory, decode)
```
`PeerMonitor::noteReceived` (`:265`) vẫn chỉ gọi sau `decode`, nên gói sai Length không làm peer "còn sống".

Bảng "ai tăng bộ đếm nào" (mỗi gói đúng một):

| Điều kiện | Bộ đếm | Ai |
|---|---|---|
| Sau `Stop()` | `droppedStopped` | router |
| Kênh không còn | `droppedNoChannel` | router |
| `len < 0` hoặc `len > maxMsgSize()` | `droppedTooLong` | router (UDP/FIFO thật: gói `> 2048` bị endpoint bỏ trước, chỉ log WARN, không đếm router) |
| `buf == nullptr` hoặc `len < 14` | `droppedShort` | router |
| `len != 14 + Length` | `droppedBadLength` (mới) | router |
| nibble MsgID lạ | `droppedBadMessage` | router |
| `decode` lỗi | `droppedBadMessage` | router |
| reply không có TID | `droppedUnknownTid` | router |
| còn lại | như hiện nay | router |

### 4.5 `platform/transport`

- `IEndpoint.h:9-10`: `constexpr int kMaxPayload = 2048;` comment "Largest payload of one datagram or FIFO frame (ceiling). Equal to MessageRouter::kMaxMsgSize."
- `UdpEndpoint.cpp:75, 89-93, 101`: không đổi mã (đã dùng hằng); mảng thành 2049 byte; log WARN dùng `kMaxPayload`.
- `FifoEndpoint.cpp:19-20, 255, 272, 276`: không đổi mã. `kMaxFrameLen = 2 + 255 + 2048 = 2305`; `static_assert(2 + 2305 <= PIPE_BUF)` đúng (2307 ≤ 4096). Mảng `frame[kHeaderLen + kMaxPathLen + kMaxPayload]` = 2307 byte.
- Comment: `FifoEndpoint.h:16` (`payload (<= kMaxPayload)`) giữ; `UdpEndpoint.h:11` giữ. Chỉ thêm ghi chú ở `IEndpoint.h`: "UDP: a 2048-byte datagram exceeds a 1500-byte MTU and is IP-fragmented on a real network; fine on loopback and LAN".
- Định dạng khung FIFO **không đổi**; chỉ payload dài thêm 2 byte header.

### 4.6 Luồng

Hình 3 — nhánh nhận (`onReceive`):

```mermaid
flowchart TD
  rx["Gói từ endpoint (hoặc gọi thẳng onReceive)"] --> s{"Đã Stop()?"}
  s -->|có| d1["droppedStopped"]
  s -->|không| ch{"Kênh tồn tại?"}
  ch -->|không| d2["droppedNoChannel"]
  ch -->|có| lg{"len < 0 hoặc len > maxMsgSize()?"}
  lg -->|có| d3["droppedTooLong"]
  lg -->|không| sh{"buf null hoặc len < 14?"}
  sh -->|có| d4["droppedShort"]
  sh -->|không| ln{"len == 14 + Length?"}
  ln -->|không| d5["droppedBadLength (mới)"]
  ln -->|có| kd{"Nibble MsgID hợp lệ?"}
  kd -->|không| d6["droppedBadMessage"]
  kd -->|có| dc{"decode thành công?"}
  dc -->|không| d6
  dc -->|có| rt["Định tuyến: reply theo TID, request/notify tới handler (không đổi). SEQ không được đọc"]
```

Hình 4 — luồng chính request/reply với bản tin 14 byte:

```mermaid
sequenceDiagram
  participant C as Command (worker)
  participant RS as MessageRouter.send (bên gửi)
  participant W as Endpoint UDP/FIFO (dây)
  participant RR as MessageRouter.onReceive (bên nhận)
  participant H as Handler / TidTable
  C->>RS: sendRequest(msg)
  RS->>RS: encode vào buf, n byte, n phải trong [14, maxMsgSize()]
  RS->>RS: đóng dấu Length = n - 14 và SEQ = 0 (ghi đè giá trị app đặt)
  RS->>W: sendBytes(buf, n)
  W->>RR: callback(buf, len, from), len ≤ 2048 do endpoint kiểm
  RR->>RR: kiểm len ≤ max, len ≥ 14, len == 14 + Length, nibble MsgID
  alt gói sai ở một bước kiểm
    RR-->>RR: bỏ, đếm đúng một bộ đếm
  else hợp lệ
    RR->>H: decode, rồi handler (request) hoặc TidTable (reply)
  end
```

### 4.7 Kích thước và `PIPE_BUF` (đã kiểm)

| Mảng / giới hạn | Giá trị cũ | Giá trị mới | Kiểm |
|---|---|---|---|
| `MessageRouter::send` buf stack | 1024 | 2048 | stack worker thread; chấp nhận |
| `UdpEndpoint::onReadable` buf | 1025 | 2049 | stack thread nhận; chấp nhận |
| `FifoEndpoint::sendTo` frame | 1283 | 2307 | `4 + 255 + 2048` |
| `kMaxFrameLen` (giá trị `frameLen`) | 1281 | 2305 | `2 + 255 + 2048` |
| Ghi nguyên tử | `2 + 1281 ≤ 4096` | `2307 ≤ 4096` | `static_assert` có sẵn (`FifoEndpoint.cpp:20`); POSIX bảo đảm `PIPE_BUF ≥ 512` nhưng code đã dựa vào 4096 của Linux (Dũng/Long đã chấp nhận ở bước 7). [CẦN XÁC NHẬN: nền tảng triển khai chỉ là Linux?] |

### 4.8 Hệ quả cho test đang dựng gói trực tiếp (B14)

`TestIpMsg` và `OomIp` đặt `Length = 14` trong constructor. Sau thay đổi, một gói `encode` ra dài 14 byte với Length 14 sẽ bị `droppedBadLength` khi gọi thẳng `onReceive` (không qua `send`), làm vỡ các test: `router_test.cpp:87, 109, 115, 127, 264`, `worker_shutdown_test.cpp:205, 215` và mọi test dựng gói tương tự. **Phải bỏ `setMsgLen(...)` ở `test_helpers.h:196` và `ledger_oom_main.cpp:634`** (Length mặc định 0 = đúng cho bản tin không VALUE). Đây là việc của commit A (§7; bắt buộc trước commit C), không phải rủi ro của sản phẩm.

### 4.9 File phải sửa (đã grep lại trên `7618d36`)

| File | Dòng hiện tại | Việc | Người |
|---|---|---|---|
| `platform/message/IMessage.h` | `11-22, 53-79` | §4.2 | Long |
| `platform/message/IMessage.cpp` | `10-21` | không đổi mã (xác nhận) | Long |
| `platform/message/HeartbeatMsg.cpp/.h` | `.cpp:6`, `.h:11, 14` | §4.3 | Long |
| `platform/messaging/MessageRouter.h` | `22-32, 38-39, 99-101` | §4.4 | Long |
| `platform/messaging/MessageRouter.cpp` | `61-70, 96-112, 205-221, 233-242, 287-300` | §4.4 | Long |
| `platform/transport/IEndpoint.h` | `9-10` | `kMaxPayload = 2048` + comment | Long |
| `platform/transport/UdpEndpoint.cpp`, `FifoEndpoint.cpp/.h` | `75, 89-93, 101` / `19-20, 255, 272, 276` | không đổi mã (hằng); rà comment `FifoEndpoint.h:11-17`, `UdpEndpoint.h:11` | Long |
| `server/`, `client/`, `m2m/` | — | không sửa; `apps-check` phải build | Long, Vân |
| `tests/message_test.cpp` | `8-24` (`== 12`, `setMsgLen(12)`, mảng 12), `26-38` (`wire[12]`, `getMsgLen() == 12`), `55-64` | §5 | Vân |
| `tests/test_helpers.h` | `191, 196` | bỏ `setMsgLen`, sửa comment "12-byte" | Vân |
| `tests/ledger_oom_main.cpp` | `634` | bỏ `setMsgLen` | Vân |
| `tests/router_test.cpp` | `72-93` (`1025` ở `:82`), `225-238` (`buf[12]`, `:235-236`), `368-380` (`:377-378`), `263` (`n == kMsgHeaderSize` vẫn đúng với 14) | §5 | Vân |
| `tests/transport_test.cpp` | `80-86` (gói 12 byte, tùy chọn đổi 14), `120-136` (`1100`, `1025` ở `:126-128`), `210-224` (`1025` ở `:223-224`); `358-385` dùng `kMaxPayload` (tự đúng) | §5 | Vân |
| Không phải sửa | `tests/worker_shutdown_test.cpp:205, 215`, `tests/peer_monitor_test.cpp` (qua `send`/`TestIpMsg` đã sửa) | chỉ chạy lại | Vân |

Lệnh grep dùng khi code và khi review:
```
grep -rnE 'kMsgHeaderSize|setMsgLen|getMsgLen' platform server client m2m tests
grep -rnE '\b(12|1024|1025)\b' platform/message platform/messaging platform/transport tests/message_test.cpp tests/router_test.cpp tests/transport_test.cpp tests/test_helpers.h
grep -rnE '#include .*(message|messaging|command|worker)' platform/transport      # phải rỗng (C1)
```

### 4.10 Việc Dũng phải sửa trong tài liệu ở bước 1 (Lan không sửa hai file này)

| File | Dòng | Việc |
|---|---|---|
| `docs/ARCHITECTURE.md` | 57 | Hình: "header 12 byte" → 14 |
| `docs/ARCHITECTURE.md` | 132-135 | Bảng header: thêm cột `SEQ (u16)`, `Len` = số byte VALUE; "header 12 byte" → 14 |
| `docs/ARCHITECTURE.md` | 138-142 | Đoạn Transport/Router: 1024 → trần khung 2048, router kiểm `len == 14 + Length`, router đóng dấu Length/SEQ khi gửi |
| `docs/DESIGN-worker-event.md` | 292 | "Header trên dây là 12 byte (MsgID, Len, TidSeq, TidRnd)" → 14 byte có SEQ; nêu nghĩa của Len |
| `docs/DESIGN-worker-event.md` | 303 | "bỏ datagram dài hơn 1024 hoặc ngắn hơn 12" → trần 2048 / ngắn hơn 14; thêm kiểm `len == 14 + Length` và `droppedBadLength` |
| `docs/DESIGN-worker-event.md` | 309-310 | Datagram > 1024 → > 2048; FIFO payload ≤ 1024 → ≤ 2048 |

Các LLD/báo cáo cũ ghi "12 byte" là lịch sử, không sửa.

---

## 5. Kế hoạch test

Quy ước: Lang chọn khoảng 10 ca cơ bản cho bước, chỉ chạy các ca đó, không chạy cả bộ. "Đỏ" = trên code `7618d36` ca không biên dịch hoặc fail assert (QĐ-025). Vì mọi ca chung một binary `run_tests_plain`, Vân kiểm "đỏ" bằng cách thêm test vào cây `7618d36` rồi build; ca dùng API mới (`setSeq`, `setMaxMsgSize`, `droppedBadLength`) đỏ ở biên dịch, ca khác đỏ ở assert. [CHƯA CHẠY: chưa kiểm trên code cũ, LLD không chạy build.]

| # | Tên test (file) | Đầu vào | Kết quả mong đợi | Đỏ trên code cũ |
|---|---|---|---|---|
| 1 | `header_is_14_bytes_and_big_endian` (`message_test.cpp`, thay `header_is_12_bytes_and_big_endian`) | `setMsgID(0x1002)`, `setMsgLen(5)`, `setTID(0x1122334455667788)`, `setSeq(0xABCD)`; `encode(buf, 13)`, `encode(buf, 14)` | `encode(buf,13) < 0`; `== 14`; byte: `10 02 00 05 11 22 33 44 55 66 77 88 AB CD`; `static_assert(kMsgHeaderSize == 14)` | Có, biên dịch (`setSeq`) |
| 2 | `decode_reads_length_and_seq` (`message_test.cpp`, thay `decode_converts_byte_order_once`) | wire 14 byte như trên; `decode(wire, 14)` và `decode(wire, 13)` | `== 14`; `getMsgID == 0x1002`, `getMsgLen == 5`, `getTID`, `getSeq == 0xABCD`; 13 byte `< 0`. Trên bản tin khởi tạo mới: `getSeq() == 0` (sửa `new_message_header_is_zeroed`: buffer 14 byte đều 0) | Có, biên dịch |
| 3 | `heartbeat_is_14_bytes_with_length_zero` (`message_test.cpp`) | `HeartbeatMsg hb(MSG_HEARTBEAT_ID)`; `encode(buf, 32)` | `n == 14`; `getMsgLen() == 0`; byte 2..3 = `00 00`; byte 12..13 = `00 00`; MsgID `0x1001` | Có, assert (cũ: Length 12, dài 12) |
| 4 | `router_send_stamps_length_and_zero_seq` (`router_test.cpp`) | kênh chặn byte (`CaptureChannel`); `PayloadMsg` thử nghiệm (id `0x1002`, header + 5 byte VALUE, app tự `setMsgLen(999)` và `setSeq(7)`); `send` | gói bắt được dài 19 byte; Length = 5; SEQ = 0; 5 byte VALUE nguyên vẹn; `send` trả `>= 0` | Có (cũ: Length 999 và SEQ 7 ra dây; biên dịch do `setSeq`) |
| 5 | `router_send_rejects_over_max_and_accepts_exact_max` (`router_test.cpp`) | `PayloadMsg` VALUE 2034 byte, rồi 2035 byte | 2034: `send >= 0`, gói bắt được dài 2048, Length 2034; 2035: `send < 0`, kênh không nhận gì | Có (cũ: trần 1024) |
| 6 | `router_drops_bad_length` (`router_test.cpp`) | kênh giả, handler đếm; gửi qua `onReceive` trực tiếp: (a) 19 byte Length=4, (b) 19 byte Length=6, (c) 14 byte Length=1, (d) 14 byte Length=0 (hợp lệ), (e) MsgID lạ `0x0002` kèm Length sai | (a)(b)(c)(e): `droppedBadLength == 4`, handler 0 lần, `droppedBadMessage == 0`; (d): handler 1 lần | Có, biên dịch (`droppedBadLength`) |
| 7 | `router_accepts_nonzero_seq_and_ignores_it` (`router_test.cpp`) | gói request hợp lệ (Length 0) dựng bằng `setSeq(5)` + `encode`, gọi `onReceive` | handler 1 lần; mọi `dropped*` bằng 0; cùng gói với `setSeq(0xFFFF)` cũng vào handler | Có, biên dịch |
| 8 | `router_drops_short_and_too_long_with_14_byte_header` (`router_test.cpp`, sửa `router_drops_short_long_and_unknown_kind`) | `onReceive`: 13 byte; 2049 byte (buffer 1 byte, không đọc); `TestIpMsg(0x0002)` 14 byte; gói request 2048 byte Length 2034 | `droppedShort == 1`, `droppedTooLong == 1`, `droppedBadMessage == 1`; gói 2048 byte vào handler (không bị bỏ) | Có, assert (cũ: 2048 bị `droppedTooLong`) |
| 9 | `router_max_msg_size_is_configurable_and_clamped` (`router_test.cpp`) | `maxMsgSize()` mặc định; `setMaxMsgSize(100)`, `(5000)`, `(3)`; với 100: `onReceive` 101 byte, `send` bản tin 101 byte; `Reset()` | mặc định 2048; trả `100`, `2048`, `14`; với 100: 101 byte `droppedTooLong`, `send` -1, 100 byte hợp lệ qua; sau `Reset()` `maxMsgSize() == 2048` | Có, biên dịch |
| 10 | `router_udp_enforces_length_on_the_wire` (`router_test.cpp`) | `openUdp("127.0.0.1", <cổng test mới>)` + handler; dùng `sendRawUdp` (`router_test.cpp:270`): gói 14 byte hợp lệ (Length 0), gói 13 byte, gói 20 byte Length=3 | handler 1 lần; `droppedShort == 1`; `droppedBadLength == 1`; chờ bằng `waitUntil` (gói quá dài trên UDP thật đã do ca 11 kiểm ở endpoint; Dũng bỏ phần 2049 byte ở đây, D3) | Có, assert (cũ: gói 20 byte Length=3 vẫn vào) |
| 11 | `udp_oversized_dropped` (`transport_test.cpp`, sửa) | `big(2200)`; `sendTo(big, 2049) == -1`; `sendRawUdp(.., 2200)`; marker 3 byte | `sendTo == -1`; rx chỉ nhận marker 3 byte | Có (cũ: 2049 gửi được) |

Hồi quy giữ xanh, không viết mới: `fifo_max_payload_round_trip`, `udp_max_payload_round_trip` (dùng `kMaxPayload` = 2048 qua FIFO/UDP thật), `fifo_request_reply_roundtrip`, `udp_request_reply_roundtrip`, `fake_link_request_gets_one_reply`, các test heartbeat trong `peer_monitor_test.cpp`, `fifo_send_without_reader_fails` (đổi `1025` → `2049` ở `:223-224`), `channel_ids_are_not_reused_after_reset` và `open_udp_busy_port_returns_zero` (đổi `buf[12]` → `buf[14]`, tùy chọn, tránh nhầm).

Chạy riêng (bộ test chỉ nhận **một** tên mỗi lần, B15), trong WSL, tuần tự:
```
wsl -e bash -lc "cd /mnt/c/Works/ccplatform/tests && make build/run_tests_plain && for t in header_is_14_bytes_and_big_endian decode_reads_length_and_seq heartbeat_is_14_bytes_with_length_zero router_send_stamps_length_and_zero_seq router_send_rejects_over_max_and_accepts_exact_max router_drops_bad_length router_accepts_nonzero_seq_and_ignores_it router_drops_short_and_too_long_with_14_byte_header router_max_msg_size_is_configurable_and_clamped router_udp_enforces_length_on_the_wire udp_oversized_dropped; do ./build/run_tests_plain \$t || exit 1; done"
```
Ngoài ra `make -C tests apps-check` (demo server/client build với header 14). Không chạy song song với test khác (cổng UDP cố định; ca 10 dùng cổng chưa có trong `tests/`: Vân chọn cổng `39070+` sau khi grep trùng).

---

## 6. Rủi ro và ghi chú cho review (Tú, Dũng)

1. **Đóng dấu và kiểm phải cùng commit** (QĐ-032 điểm 3): nếu kiểm trước đóng dấu thì mọi `SampleMsg` gửi Length 0 vẫn đúng (VALUE rỗng), nhưng bản tin có VALUE (bước 2) sẽ bị bỏ; nếu đóng dấu mà chưa kiểm thì mất ý nghĩa. Gộp để không có trạng thái nửa vời.
2. Gói sai Length bị bỏ **trước** `decode` và trước `PeerMonitor::noteReceived`: gói giả không làm peer "còn sống".
3. `Length` do app đặt bị ghi đè; test nào cần gói sai Length phải dựng gói thô (mảng byte) hoặc `encode` rồi sửa buffer, rồi gọi `onReceive` trực tiếp.
4. UDP 2048 byte > MTU 1500: IP phân mảnh trên mạng thật. Loopback/LAN ổn. [CẦN XÁC NHẬN: UDP có chạy trên mạng ngoài loopback/LAN không? Nếu có, đặt trần riêng cho UDP ở bước sau.]
5. `droppedTooLong` của router không phản ánh gói quá dài từ UDP/FIFO thật (endpoint bỏ trước, chỉ log WARN). Muốn thống kê đủ phải thêm bộ đếm ở endpoint (ngoài phạm vi; ghi nhận).
6. Thread/lock: không thêm gì. `gMaxMsgSize` là atomic; đọc trên thread nhận và thread worker (`send`) không cần thứ tự bộ nhớ chặt.

---

## 7. Thứ tự commit dự kiến (mỗi commit build và qua các ca của nó)

| # | Commit (gợi ý) | Nội dung | Người |
|---|---|---|---|
| A | `Message: 14-byte header with SEQ, wire helpers, Length 0 for heartbeat` | §4.2, §4.3; sửa `message_test.cpp` (ca 1-3), `test_helpers.h:196`, `ledger_oom_main.cpp:634`, các `buf[12]` ở `router_test.cpp:235, 377` (tùy chọn: hai ca đó bị `droppedNoChannel` trước mọi kiểm độ dài). Router chưa đóng dấu/kiểm (còn trần 1024): hệ thống vẫn chạy vì Length mọi nơi bằng 0 và chưa ai kiểm | Long (code), Vân (test) |
| B | `Transport: 2048-byte payload ceiling, router runtime limit` | `IEndpoint.h`, `MessageRouter.h/.cpp` (`kMaxMsgSize`, `setMaxMsgSize`, `maxMsgSize`, dùng trong `send/onReceive`), sửa `transport_test.cpp` (ca 11, `:223-224`), `router_test.cpp:82` (**bắt buộc** đổi 1025 → 2049: để 1025 với bộ đệm 1 byte thì sau trần 2048 router đọc quá bộ đệm, ASan báo), ca 8, 9. Thêm ở đây hai helper test `PayloadMsg`, `CaptureChannel` (ca 9 dùng `send` 101 byte); mọi gói ca 8, 9 dựng **đã đúng Length** để còn xanh sau commit C | Long, Vân |
| C | `Router: stamp Length and SEQ on send, check len == 14 + Length on receive` | `droppedBadLength`, đóng dấu trong `send`, kiểm trong `onReceive` (**cùng commit**), ca 4, 5 (cả ca: phần 2034 byte cần Length đã đóng dấu, D4), 6, 7, 10 | Long, Vân |
| D (Dũng) | `Docs: header 14 byte` | §4.10 | Dũng |

Quay lui: `git revert` C, B, A theo thứ tự ngược; hai đầu cùng bản build (QĐ-032).

---

## 8. Điều kiện xong của bước 1
- Các ca ở §5 (11 ca) xanh khi chạy riêng từng ca; các ca hồi quy liệt kê xanh; `apps-check` build.
- `grep` ở §4.9: không còn `setMsgLen(kMsgHeaderSize)`, không còn `== 12` / `1025` chưa giải thích trong phạm vi file §4.9; layering C1 rỗng.
- Tú review: đồng thời (không đổi), dữ liệu mạng không tin cậy (kiểm Length trước `decode`), không đổi kiến trúc ngoài QĐ-032.
- Dũng đã sửa các dòng ở §4.10.

---

## 9. Duyệt

**Dũng, 19/12/2026: Đạt có sửa.** Đã đối chiếu với code `7618d36` (`IMessage.{h,cpp}`, `HeartbeatMsg.*`, `sample_msg.cpp`, `MessageRouter.{h,cpp}`, `IEndpoint.h`, `UdpEndpoint.cpp`, `FifoEndpoint.cpp`, `tests/router_test.cpp`, `transport_test.cpp`, `message_test.cpp`, `test_helpers.h`, `ledger_oom_main.cpp`, `worker_shutdown_test.cpp`, `peer_monitor_test.cpp`). LLD đi đúng QĐ-032 (header 14 byte, Length = số byte VALUE, đóng dấu + kiểm cùng commit, heartbeat Length 0, trần 2048), không lấn sang bước 2, 3a, 3b, không đổi layering, luật thread hay API công khai ngoài phạm vi QĐ-032. Trích dẫn file:dòng đã soát mẫu, đúng.

Phán quyết các giả định:

| Giả định | Phán quyết | Căn cứ |
|---|---|---|
| G1 `setMaxMsgSize` chỉ áp cho router, endpoint dùng trần compile-time | **Duyệt** | `transport` không include `messaging` (AGENTS §3, C1). Router kiểm giá trị chạy ở cả `send` và `onReceive`, nên giới hạn vẫn có hiệu lực đầu-cuối. Endpoint nhận tới 2048 rồi router bỏ: tốn tối đa một gói, chấp nhận |
| G2 `send` gói quá dài trả -1, không đếm | **Duyệt** | Giống hành vi hiện tại của `send` khi `encode` lỗi (`MessageRouter.cpp:219`, không đếm); `RouterStats` là thống kê đường nhận. Thêm `droppedSendTooLong` để bước sau nếu cần |
| G3 kiểm Length trước `msgKindOf` và `decode` | **Duyệt** | Dữ liệu mạng không tin cậy: không decode gói đã biết hỏng; `PeerMonitor::noteReceived` (`MessageRouter.cpp:265`) chỉ chạy sau `decode` nên gói sai Length không làm peer "còn sống". Mỗi gói đúng một bộ đếm (gói MsgID lạ và sai Length đếm `droppedBadLength`) |
| G4 `wireValueLength`, `stampWireLengthAndSeq` trong `IMessage.h` | **Duyệt** | Bố cục header thuộc `message`; `messaging` đã include `message` (`MessageRouter.h:9`), không thêm phụ thuộc. Nhớ `#include <string.h>`, `<stddef.h>` |

Đã sửa thẳng trong bản này:
- D1 (Thấp): §4.8 ghi "commit B" trái §7 (commit A) → sửa thành commit A, bắt buộc trước C.
- D2 (Thấp): `setMaxMsgSize` lệch câu "đặt một lần trước `openEndpoint`, kẹp thì ghi log" của đề xuất mục 4.1 → thêm dòng §2.3, comment API "call it before openUdp/openFifo", kẹp thì `WARN`.
- D3 (Thấp): ca 10 bỏ phần gói 2049 byte (trùng ca 11, lại là khẳng định phủ định phụ thuộc thời gian).
- D4 (TB): ca 5 tách hai commit nhưng phần 2034 byte cần Length đã đóng dấu → cả ca 5 vào commit C; commit B thêm helper `PayloadMsg`, `CaptureChannel` và dựng gói ca 8, 9 với Length đúng.
- D5 (TB): `router_test.cpp:82` (`onReceive(id, &one, 1025, 1)`) phải đổi trong commit B, nêu rõ lý do: sau trần 2048, 1025 qua kiểm quá dài và kiểm ngắn, router đọc MsgID/Length và `decode` 14 byte từ bộ đệm 1 byte (đọc quá bộ đệm). Commit A ghi `buf[12]` ở `router_test.cpp:235, 377` là tùy chọn.

Chấp nhận như Lan đề xuất: ca "gói 2049 byte `droppedTooLong`" của đề xuất chỉ kiểm được bằng gọi thẳng `onReceive` (ca 8), vì UDP/FIFO thật bỏ ở endpoint (`UdpEndpoint.cpp:89`, `FifoEndpoint.cpp:255`); ca 11 kiểm phía endpoint. App `server/`, `client/`, `m2m/` không cần sửa nguồn (grep không có hằng header, Length hay 1024). `TestIpMsg`/`OomIp` phải bỏ `setMsgLen(kMsgHeaderSize)`: đúng.
