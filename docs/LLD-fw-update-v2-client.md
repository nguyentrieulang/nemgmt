# LLD — Nâng cấp firmware version 2: bản tin, phía client và hai app

> Kiến trúc đã được Lang duyệt (Q-013, QĐ-071, 28/12/2026).

| Mục | Giá trị |
|---|---|
| Phiên bản | 1.6 (28/12/2026), Lan soạn, Dũng sửa bản 1.6. HLD `8961f4e` và chốt của Lang 28/12 |
| Lịch sử sửa | 1.6 (28/12): trần thời gian của giai đoạn truyền (4.6), tốc độ đo được (4.7), dòng kết quả và notify của app (4.9), thứ tự đọc ini của `server` (4.10), `app_run.sh` (6.3), theo code `98be8dc` và phán quyết của Dũng. 1.5 (28/12): chuỗi log khởi động lại, 2.3, C7, luật của `FwUpdateCommand` ở 4.6, app `client` ở 4.9, số dòng ở 4.1, theo code đã commit và phán quyết của Dũng. 1.4 (28/12): sửa cho khớp code sau review của Tú và Dũng, 28/12/2026. 1.3 (28/12): C1–C6, Y1–Y10, S7, `WriteFail` khi mở phiên, hạn phiên 5 phút, `FwClientIni.*`, thêm log số khối, gộp và thêm ca test |
| HLD | `docs/DE-XUAT-KT-fw-update-v2.md` mục 3.1, 3.2, 3.4, 3.5, 4.3, 4.4, 8, 9, 10. Nền: `docs/DE-XUAT-KT-peermgmt.md` mục 5.7, 5.8, 5.12 |
| Code nền | `c2456bf`, cộng lượt PeerMgmt (K1 đến K7) xong trước |
| Nhánh thực hiện | `main` (QĐ-030) |
| Mức | M4 |
| LLD đi cùng | `LLD-fw-update-v2-server.md` (module, command và hàm load phía server), `LLD-peermgmt-module.md`, `LLD-peermgmt-worker.md` |
| Chạm kiến trúc hệ thống | Có (định dạng bản tin, giao thức, notify đầu tiên của platform), nằm trong đề xuất đã được Lang duyệt (Q-013, QĐ-071). LLD không thêm gì ngoài đề xuất |
| Tương thích | **Không tương thích** firmware version 1 (đã xóa ở `a3c0382`). Với code đang có trên `main`: chỉ thêm |

Đây là **nơi duy nhất định nghĩa định dạng trên dây** của các bản tin firmware version 2. LLD server dùng các lớp và hằng ở mục 4, không định nghĩa lại.

## 1. Bối cảnh cần biết

- Header 14 byte, big-endian: MsgID u16 (offset 0), Length u16 (offset 2, số byte VALUE), TID u64 (offset 4), SEQ u16 (offset 12) (`platform/message/IMessage.h`).
- `encode` không ghi Length và SEQ; router ghi bằng `stampWireLengthAndSeq`. `decode` trả `14 + Length` hoặc `-1`, không log.
- Router đã bỏ gói dài quá `maxMsgSize()` (`droppedTooLong`) và gói có `len != 14 + Length` (`droppedBadLength`) trước khi gọi `decode`; `decode` hỏng thì đếm `droppedBadMessage`.
- Loại bản tin theo nibble cao: `0x1xxx` request, `0x2xxx` reply, `0x3xxx` notify. Reply ghép theo TID; notify tới handler đăng ký theo MsgID.
- `platform/message/DeviceMsgCodec.h` có `getU16/U32/U64`, `putU16/U32/U64`. `platform/utils/crc32.h` có `CCUtils::crc32(data, len)`.
- Trần một bản tin `MessageRouter::kMaxMsgSize = 2048`; trần lúc chạy `maxMsgSize()`. `command` và `worker` không được include `messaging`, `transport`.
- Object của `platform/*` nằm phẳng một thư mục: tên `.cpp` mới không được trùng giữa các module.
- API sau PeerMgmt (LLD này viết theo API mới, không theo code hiện tại):
  - `ICommand::onMessage(Context&, const IMessage&)`, không còn `from`;
  - `Context::sendRequest(req, const CCPeer::PeerPtr& to, timeoutMs)`, trả TID hoặc 0;
  - `WorkerManagement::create<T>(initial, args...)`;
  - `MessageRouter::RequestHandler` = `void(std::unique_ptr<IMessage>, CCPeer::PeerPtr)`;
  - `getdeviceinfo`: `GetDeviceInfoRequest` (`0x1401`), `GetDeviceInfoReply` (`0x2401`).

## 2. Phạm vi

### 2.1 Trong phạm vi

Mã bản tin, mã kết quả, định dạng từng byte; lớp bản tin trong `platform/message`; đăng ký bản tin trong `messaging`; `CCCommand::FwUpdateCommand`; đọc cấu hình phía client; phần firmware của `client` và `server`; ca test của các phần này.

### 2.2 Ngoài phạm vi

| Phần | Ở đâu |
|---|---|
| `platform/firmwaremgmt` (phiên, kho lưu, thread dọn, khởi động lại) | LLD server |
| Năm command phía server, gửi notify, `loadFirmware`/`stopFirmware`/`unloadFirmware`, khóa ini phía server | LLD server |
| `IPeer`, `RemotePeerMgmt`, `LocalPeerMgmt`, heartbeat, định dạng `getdeviceinfo` | LLD peermgmt |
| `Context::reply`, `sendNotify`, nguồn gốc command | LLD peermgmt worker |

Version 2 **không có**: truyền tiếp sau khi mất phiên, `boot_id`, đọc ảnh từng khối, cửa sổ nhiều khối, chữ ký ảnh, cách nhận biết version giao thức của bên kia.

### 2.3 Chỗ khác HLD / đề nghị sửa HLD

Không còn chỗ khác. HLD đã nhận các điểm F1, F6, F7, F12, E1, E4, E5 của bản 1.2 và ba điểm H1, H2, H3 của bản 1.4.

## 3. Ràng buộc

- **C1.** Mọi số trên dây là big-endian, đọc ghi bằng `get/putU*`; không bit-field, không ép con trỏ sang struct.
- **C2.** Dữ liệu từ mạng không tin cậy: kiểm độ dài trên byte thô trước khi đọc trường; `dataLength` (độ dài khai) và số byte thật giữ riêng; `decode` hỏng thì mọi trường về mặc định.
- **C3.** `platform/message` chỉ include thư viện chuẩn và header cùng thư mục.
- **C4.** `FwUpdateCommand` không include `transport`, `messaging`, `firmwaremgmt`.
- **C5.** Callback của command ngắn, không chạm đĩa; đọc file chỉ trong `runBlocking`, job chỉ chép giá trị.
- **C6.** Mỗi lúc command có **tối đa một** request đang chờ hoặc một timer.
- **C7.** `done` được gọi **tối đa một lần**; **đúng một lần** khi command đã được dựng trên worker, trên mọi đường kết thúc. Không gọi khi `create` trả ref không hợp lệ, khi dừng hệ thống trước lúc command bắt đầu, hoặc khi dựng command ném.
- **C8.** Notify không lái `FwUpdateCommand` (HLD 3.5).

## 4. Thiết kế chi tiết

### 4.1 File và ước lượng số dòng

| File | Nội dung | Dòng | Commit |
|---|---|---|---|
| `platform/message/FwMsgIds.h` (mới) | MsgID, `FwResult`, hằng kích thước | 55 | 1 |
| `platform/message/FwMessages.h` (mới) | 11 lớp bản tin và 3 lớp cha | 160 | 1 |
| `platform/message/FwMessages.cpp` (mới) | Mã hóa, giải mã | 140 | 1 |
| `platform/messaging/FwUpdateMessages.h`, `.cpp` (mới) | Đăng ký factory, handler notify | 75 | 3 |
| `platform/command/FwUpdateCommand.h` (mới) | API phía client | 115 | 4 |
| `platform/command/FwUpdateCommand.cpp` (mới) | Máy trạng thái, đọc ảnh | 445 | 4 |
| `platform/messaging/FwClientIni.h`, `.cpp` (mới) | `readFwClientIni` | 55 | 4 |
| `client/client.cpp`, `client/client.ini` | Chế độ `--fw`, in notify | 80 | 5 |
| `server/server.cpp`, `server/server.ini` | Bật firmware | 35 | 5 |
| `tests/fw2_msg_test.cpp`, `tests/fw2_client_test.cpp`, `tests/fw2_e2e_test.cpp`, `tests/app_run.sh` | Mục 6 | 600 | 1, 4, 5 |

### 4.2 `FwMsgIds.h` và `FwVersion.h`

```cpp
#ifndef FW_MSG_IDS_H_NEMGMT
#define FW_MSG_IDS_H_NEMGMT
// includes <stddef.h>, <stdint.h>
// from 29/12/2026 the id macros are defined in IMessage.h
#define MSG_FW_UPDATE_ID        (MSG_BASE_REQ_MSK    | 0x0201)   // reply: MSG_FW_UPDATE_REPLY_ID (MSG_BASE_REPLY_MSK | 0x0201)
#define MSG_FW_DATA_ID          (MSG_BASE_REQ_MSK    | 0x0202)   // reply: MSG_FW_DATA_REPLY_ID
// 0x1203 (file end of version 1) is left unused: block 0 replaces it.
#define MSG_FW_APPLY_ID         (MSG_BASE_REQ_MSK    | 0x0204)   // reply: MSG_FW_APPLY_REPLY_ID
#define MSG_FW_STATUS_ID        (MSG_BASE_REQ_MSK    | 0x0205)   // reply: MSG_FW_STATUS_REPLY_ID
#define MSG_FW_ABORT_ID         (MSG_BASE_REQ_MSK    | 0x0206)   // reply: MSG_FW_ABORT_REPLY_ID
#define MSG_FW_APPLY_NOTIFY_ID  (MSG_BASE_NOTIFY_MSK | 0x0204)   // 0x3204
namespace CCMessage {

	// One type for every reply and the notify. A received value outside this list is kept as is
	// and treated as a failure.
	enum class FwResult : uint8_t {
		Ok = 0, Busy = 1, WrongBlock = 2, WriteFail = 3, DataInvalid = 4, UnknownSession = 5,
		CrcMismatch = 6, ApplyFail = 7, UnfinishImage = 8, Ongoing = 9, Idle = 10, Receiving = 11,
		VersionInvalid = 12     // open refused: not newer than the running version (Lang)
	};

	constexpr size_t kFwDataFixedSize = 14;     // session 8 + block 4 + dataLength 2
	constexpr size_t kFwMaxBlockData  = 2020;   // 2048 - 14 (header) - 14

	// "ok", "busy", "wrong block", "write fail", "data invalid", "unknown session", "crc mismatch",
	// "apply fail", "unfinished image", "ongoing", "idle", "receiving", "version invalid";
	// any other value: "unknown".
	const char* fwResultName(FwResult r);       // inline switch in this header
}
#endif
```

`FwUpdateMessages.cpp` có `static_assert(kMsgHeaderSize + kFwDataFixedSize + kFwMaxBlockData == MessageRouter::kMaxMsgSize)`.

`platform/message/FwVersion.h` (tạo ở PeerMgmt K3, lấy lại từ `a3c0382^`, **không** include `FwMsgIds.h`):

```cpp
namespace CCMessage {
	// u32 layout: major (bits 31..24), minor (23..16), patch (15..0): newer compares greater.
	inline uint32_t fwVersion(uint8_t major, uint8_t minor, uint16_t patch);
	// "major.minor.patch", decimal digits only, major/minor <= 255, patch <= 65535, nothing else
	// around it. false leaves out unchanged.
	inline bool parseFwVersion(const std::string& text, uint32_t& out);
	inline std::string formatFwVersion(uint32_t ver);
}
```

### 4.3 Định dạng trên dây

Offset tính từ đầu VALUE; offset trong gói là offset này cộng 14. "Length" là trường Length của header.

| Bản tin | MsgID | Offset | Trường | Kiểu | Length | Luật kiểm khi giải mã |
|---|---|---|---|---|---|---|
| `FwUpdateRequest` | `0x1201` | 0 | `version` | u32 | 12 | Length đúng 12 |
| | | 4 | `length` | u32 | | |
| | | 8 | `crc` | u32, CRC-32 IEEE của cả ảnh | | |
| `FwUpdateReply` | `0x2201` | 0 | `status` | u8 | 9 | Length đúng 9 |
| | | 1 | `session` | u64, 0 khi không `Ok` | | |
| `FwDataRequest` | `0x1202` | 0 | `session` | u64 | 14 + n | 14 <= Length <= 14 + 2020. `dataLength` **không** làm `decode` hỏng |
| | | 8 | `block` | u32, từ 1; 0 là kết thúc | | |
| | | 12 | `dataLength` | u16 | | |
| | | 14 | `data` | n byte, n = Length - 14 | | |
| `FwDataReply` | `0x2202` | 0 | `status` | u8 | 5 | Length đúng 5 |
| | | 1 | `block` | u32: `Ok` là khối vừa nhận, lỗi là khối đang chờ | | |
| `FwUpdateApply` | `0x1204` | 0 | `session` | u64 | 8 | Length đúng 8 |
| `FwUpdateApplyReply` | `0x2204` | 0 | `status` | u8 | 1 | Length đúng 1 |
| `FwUpdateStatus` | `0x1205` | 0 | `session` | u64 | 8 | Length đúng 8 |
| `FwUpdateStatusReply` | `0x2205` | 0 | `status` | u8 | 1 | Length đúng 1 |
| `FwUpdateAbort` | `0x1206` | 0 | `session` | u64 | 8 | Length đúng 8 |
| `FwUpdateAbortReply` | `0x2206` | 0 | `status` | u8 | 1 | Length đúng 1 |
| `FwUpdateApplyNotify` | `0x3204` | 0 | `status` | u8: `Ok` hoặc `ApplyFail` | 5 | Length đúng 5 |
| | | 1 | `version` | u32: version của ảnh được yêu cầu áp dụng | | |

Luật chung cho cả 11 bản tin, theo thứ tự:

1. `len >= 14`;
2. `len == 14 + Length` (so bằng `uint32_t`, không cắt về u16);
3. MsgID trên byte thô đúng với lớp;
4. Length đúng như bảng.

Sai điều nào thì `decode` trả `-1`. **Không kiểm trong layer này:** giá trị `status`, `session` bằng 0, `length` bằng 0, `version`, `dataLength` khác n. Đó là luật của `firmwaremgmt` hoặc của command.

`status` của `FwUpdateReply` là một trong: `Ok` (0); `Busy` (1, bận thật); `WriteFail` (3, kho không mở được hoặc hết chỗ [GIẢ ĐỊNH, Dũng]); `DataInvalid` (4, ảnh quá lớn hoặc `length` 0 [GIẢ ĐỊNH của Quân]); `VersionInvalid` (12, version không mới hơn, **Lang chốt**; giá trị số [GIẢ ĐỊNH]). `block` của `WrongBlock` là 0 khi server đã đủ byte (**F7**).

TID: request lấy TID mới mỗi lần gửi (kể cả gửi lại), reply mang TID của request, notify để TID 0 [GIẢ ĐỊNH theo HLD].

Ví dụ `FwDataReply` `Ok`, khối 3, TID `0x0000000100000002`, đúng từng byte (dùng trong test):

```text
22 02  00 05  00 00 00 01 00 00 00 02  00 00  00  00 00 00 03
MsgID  Len    TID                       SEQ    st  block
```

### 4.4 Lớp bản tin

```mermaid
classDiagram
  class IIPBaseMessage {
    +getMsgID() u16
    +getTID() u64
  }
  class FwMessage {
    <<abstract>>
    +decode(buf, len) int
    +encode(buf, len) int
    #clearValue()
    #decodeValue(v, n) bool
    #valueSize() size_t
    #encodeValue(v)
  }
  class FwSessionRequest {
    <<abstract>>
    +session() u64
    +setSession(s)
  }
  class FwResultReply {
    <<abstract>>
    +status() FwResult
    +setStatus(st)
  }
  IIPBaseMessage <|-- FwMessage
  FwMessage <|-- FwUpdateRequest
  FwMessage <|-- FwUpdateReply
  FwMessage <|-- FwDataRequest
  FwMessage <|-- FwDataReply
  FwMessage <|-- FwUpdateApplyNotify
  FwMessage <|-- FwSessionRequest
  FwMessage <|-- FwResultReply
  FwSessionRequest <|-- FwUpdateApply
  FwSessionRequest <|-- FwUpdateStatus
  FwSessionRequest <|-- FwUpdateAbort
  FwResultReply <|-- FwUpdateApplyReply
  FwResultReply <|-- FwUpdateStatusReply
  FwResultReply <|-- FwUpdateAbortReply
```

```cpp
namespace CCMessage {
	// Common part of every firmware message: header checks, then the VALUE hooks.
	class FwMessage : public IIPBaseMessage {
		public:
			// Returns 14 + Length, or -1 (every field at its default). Does not log.
			int decode(uint8_t buf[], uint16_t len) final;
			// Returns 14 + Length, or -1 (nothing written) if len is too small. Does not set Length
			// or SEQ (the router does).
			int encode(uint8_t buf[], uint16_t len) const final;
		protected:
			explicit FwMessage(uint16_t msgId);            // setMsgID(msgId)
			virtual void   clearValue() = 0;
			virtual bool   decodeValue(const uint8_t* v, size_t n) = 0;   // false: wrong size
			virtual size_t valueSize() const = 0;
			virtual void   encodeValue(uint8_t* v) const = 0;             // writes valueSize() bytes
		private:
			const uint16_t mId;
	};
}
```

```cpp
int FwMessage::decode(uint8_t buf[], uint16_t len) {
	setTID(0); setMsgLen(0); setSeq(0); setMsgID(mId);
	clearValue();
	if (buf == nullptr || len < kMsgHeaderSize) return -1;
	const uint16_t length = wireValueLength(buf);
	if (len != static_cast<uint32_t>(kMsgHeaderSize) + length || getU16(buf) != mId) return -1;
	if (!decodeValue(buf + kMsgHeaderSize, length)) { clearValue(); return -1; }
	IIPBaseMessage::decode(buf, len);
	return len;
}

int FwMessage::encode(uint8_t buf[], uint16_t len) const {
	if (valueSize() > kFwDataFixedSize + kFwMaxBlockData) return -1;     // C4
	const size_t total = kMsgHeaderSize + valueSize();
	if (buf == nullptr || len < total || IIPBaseMessage::encode(buf, len) < 0) return -1;
	encodeValue(buf + kMsgHeaderSize);
	return static_cast<int>(total);
}
```

API của từng lớp (ngoài phần thừa kế). Mỗi lớp có constructor mặc định (cho factory):

| Lớp | Đọc | Ghi |
|---|---|---|
| `FwUpdateRequest` | `version()`, `length()`, `crc()` | `set(version, length, crc)` |
| `FwUpdateReply` | `status()`, `session()` | `set(status, session = 0)` |
| `FwDataRequest` | `session()`, `block()`, `declaredLength()` (u16 trên dây), `data()` (`const std::vector<uint8_t>&`, byte thật) | `set(session, block, const uint8_t* data, size_t len)`: chép dữ liệu, `declaredLength = len`. Khối 0: `set(s, 0, nullptr, 0)` |
| `FwDataReply` | `status()`, `block()` | `set(status, block)` |
| `FwSessionRequest` và ba con | `session()` | `setSession(s)` |
| `FwResultReply` và ba con | `status()` | `setStatus(st)` |
| `FwUpdateApplyNotify` | `status()`, `version()` | `set(status, version)` |

- `status` mặc định sau `clearValue` là `FwResult::Busy`, để đối tượng chưa giải mã không bao giờ trông như thành công.
- `FwDataRequest::set` với `len > kFwMaxBlockData`: `encode` trả `-1`. Vì vậy `FwMessage::encode` kiểm `valueSize() > kFwDataFixedSize + kFwMaxBlockData` (VALUE lớn nhất của cả nhóm bản tin), như code mẫu trên.

### 4.5 Đăng ký với `MessageRouter`

```cpp
// platform/messaging/FwUpdateMessages.h
namespace CCMessaging {
	// Factories of the eleven messages. Both sides need it; safe to call more than once.
	// The server load function calls it, then registers its five commands (server LLD).
	void registerFwMessages();

	// Runs on a receive thread: short, never blocks.
	using FwNotifyHandler = std::function<void(CCMessage::FwResult, uint32_t version)>;
	// Client side: registerFwMessages() and a handler for FwUpdateApplyNotify. An empty onNotify
	// drops the notify. Call after MessageRouter::Init(), before opening an endpoint.
	void registerFwUpdateClient(FwNotifyHandler onNotify);
}
```

Handler đăng ký bằng `MessageRouter::registerHandler(MSG_FW_APPLY_NOTIFY_ID, ...)`: `dynamic_cast` sang `FwUpdateApplyNotify`, gọi `onNotify` trong `try/catch` (log `ERROR_LOG`, nuốt). Bên gửi không được kiểm và không chuyển lên app.

Notify không phải request: command nào được tạo từ notify `0x3204` thì **không gọi `reply`** (`reply` trả `false` và log ERROR).

Factory của `getdeviceinfo` reply do `loadPeerMgmt` đăng ký; client phải gọi `loadPeerMgmt`.

### 4.6 `FwUpdateCommand`

#### API

```cpp
namespace CCCommand {
	enum class FwOutcome : uint8_t {
		Success,          // the server reports the target version
		ImageError,       // the image file cannot be used
		VersionRefused,   // VersionInvalid: the server already runs this version or a newer one
		Rejected,         // DataInvalid (image too large, empty) or an unusable open reply
		ServerBusy,       // still Busy after busyRetries
		Unverified,       // apply done or unknown, the server reports no version (F12): not a failure
		TransferFailed,   // the data phase failed
		ApplyFailed,      // the server refused the apply, or answered something unexpected
		VersionMismatch,  // apply ran, the server does not report the target version
		NoReply,          // no usable answer after every resend
		ResultTimeout,    // still ongoing after resultTimeoutMs
		SendFailed,       // a request could not be sent
		Cancelled,        // shutdown before the end
		Internal          // the command died (exception, cannot arm a timer), or the image
		                  // read cannot be queued
	};
	enum class FwStep : uint8_t { Load, Open, Data, Finish, Apply, Wait, Verify };

	struct FwReport {
		FwOutcome outcome = FwOutcome::Internal;
		FwStep step = FwStep::Load;              // where it ended
		bool hasResult = false;                  // false: no status was ever received
		CCMessage::FwResult result = CCMessage::FwResult::Busy;   // last status received
		uint32_t targetVersion = 0;
		uint32_t serverVersion = 0;              // from getdeviceinfo; 0 = unknown
	};
	const char* fwOutcomeName(FwOutcome o);      // "success", "image error", "version invalid", "rejected", ...
	const char* fwStepName(FwStep s);            // "load", "open", "data", "finish", "apply", "wait", "verify"

	struct FwUpdateOptions {
		uint64_t replyTimeoutMs   = 2000;
		uint64_t openTimeoutMs    = 15000;       // reply to FwUpdateRequest (F1)
		uint32_t busyRetries      = 3;           // FwUpdateReply Busy; 0 is allowed
		uint64_t busyRetryMs      = 2000;
		uint32_t maxResends       = 3;           // 4 sends in total; 0 is allowed
		uint32_t blockSize        = 1024;        // 0: default; above 2020: 2020
		uint64_t finishTimeoutMs  = 60000;       // reply to block 0
		uint64_t statusIntervalMs = 2000;
		uint64_t resultTimeoutMs  = 300000;
	};
	// A 0 time value means the default. Times are clamped to 2^40 ms.
	constexpr uint32_t kFwMaxRestarts    = 3;        // after UnknownSession in the data phase
	constexpr uint32_t kFwMaxStuckBlocks = 3;        // WrongBlock without progress, per session
	constexpr uint64_t kFwLoadTimeoutMs  = 60000;    // reading the image

	class FwUpdateCommand : public ICommand {
		public:
			// Called at most once, on the worker: short, never blocks. Exactly once when the command
			// was built on the worker. Not called when create() returned an invalid ref, when the
			// system shut down before the command started, or when building the command threw.
			using ResultCallback = std::function<void(const FwReport&)>;
			FwUpdateCommand(CCPeer::PeerPtr server, std::string imagePath, uint32_t version,
			                FwUpdateOptions options, ResultCallback onResult);
			~FwUpdateCommand() override;         // done not called yet: calls it with Internal

			int  onStart       (CCWorker::Context& ctx, const CCMessage::IMessage* initial) override;
			int  onJobResult   (CCWorker::Context& ctx, uint64_t jobId, std::unique_ptr<CCWorker::JobResult> r) override;
			int  onJobTimeout  (CCWorker::Context& ctx, uint64_t jobId) override;
			int  onMessage     (CCWorker::Context& ctx, const CCMessage::IMessage& msg) override;
			int  onReplyTimeout(CCWorker::Context& ctx, uint64_t tid) override;
			int  onTimeout     (CCWorker::Context& ctx, uint64_t timerId) override;   // next status query or open retry
			void onShutdown    (CCWorker::Context& ctx) override;

		private:
			int sendStep(CCWorker::Context& ctx);          // builds and sends the request of mStep
			int lost(CCWorker::Context& ctx);              // timeout or unusable reply
			int goTo(CCWorker::Context& ctx, FwStep step); // mStep = step, mResends = 0, sendStep
			int finish(CCWorker::Context& ctx, FwOutcome o);   // abort if needed, report, CMD_STOP
			void report(FwOutcome o);                      // calls mOnResult once, never throws

			const CCPeer::PeerPtr mTo;
			const std::string mPath;
			const uint32_t mVersion;
			FwUpdateOptions mOptions;
			ResultCallback mOnResult;
			std::shared_ptr<const std::vector<uint8_t>> mImage;
			uint32_t mCrc = 0;
			FwStep mStep = FwStep::Load;
			uint64_t mSession = 0;
			uint32_t mBlock = 1;          // block being sent
			uint32_t mBlockCount = 0;     // N
			uint64_t mHighBlock = 1;      // furthest position seen; N + 1 = end block
			uint32_t mStuck = 0, mResends = 0, mRestarts = 0, mBusy = 0, mReapply = 0;
			FwReport mReport;
			std::chrono::steady_clock::time_point mOpenedAt{}, mWaitDeadline{};
	};
}
```

#### Đọc ảnh

`onStart` gọi `ctx.runBlocking(load, kFwLoadTimeoutMs)`; job chỉ chép `mPath`:

1. `open(path, O_RDONLY | O_CLOEXEC | O_NONBLOCK)`, rồi `fstat`; phải là file thường.
2. Cỡ từ 1 byte tới 1 GiB [GIẢ ĐỊNH, bằng trần server]; ngoài khoảng là lỗi.
3. Đọc cả file (xử lý đọc thiếu và `EINTR`); đọc được ít hơn cỡ đã `fstat` là lỗi.
4. Kiểm lại bằng `fstat` sau khi đọc: cỡ, `mtime` hoặc `ctime` đã đổi (file bị ghi trong lúc đọc) là lỗi (`ImageError`).
5. Tính `CCUtils::crc32`, đóng file ở mọi đường ra.

Kết quả là `ImageResult : CCWorker::JobResult { std::shared_ptr<const std::vector<uint8_t>> data; uint32_t crc; std::string error; }`. `runBlocking` trả 0 (pool đã dừng, đầy hoặc không có, chưa ai mở file): log và `Internal`. Job hết hạn, `JobError` (gồm `bad_alloc`) hoặc `error` không rỗng: log và `ImageError`. Đọc xong thì không chạm đĩa nữa (HLD 4.4).

`mBlockCount = (size + blockSize - 1) / blockSize` (tính bằng u64). Khối `b` là byte `[(b-1) * blockSize, min(b * blockSize, size))`. **F6:** vị trí và độ dài khối tính bằng `uint64_t` (`uint64_t(b - 1) * blockSize`), không nhân hai `uint32_t`.

#### Máy trạng thái

```mermaid
stateDiagram-v2
    [*] --> Load: onStart
    Load --> Open: đọc ảnh xong
    Load --> Fail: lỗi ảnh
    Open --> Data: Ok, có session
    Open --> Open: Busy, thử lại tối đa 3 lần
    Open --> Fail: VersionInvalid, DataInvalid, WriteFail, mã khác, hoặc Busy quá số lần
    Data --> Data: Ok, còn khối, hoặc WrongBlock nhảy tới khối server chờ
    Data --> Finish: hết khối
    Data --> Open: UnknownSession, tối đa 3 lần
    Data --> Fail: WriteFail, DataInvalid, CrcMismatch, kẹt khối, block ngoài miền
    Finish --> Apply: Ok
    Finish --> Data: WrongBlock với khối trong miền, khác 0
    Finish --> Open: UnknownSession, tối đa 3 lần
    Finish --> Fail: CrcMismatch và mã khác
    Apply --> Wait: Ok hoặc Ongoing
    Apply --> Verify: UnknownSession
    Apply --> Wait: hết số lần gửi lại
    Apply --> Fail: UnfinishImage và mã khác
    Wait --> Wait: Ongoing, hoặc mất reply
    Wait --> Verify: Idle
    Wait --> Apply: Receiving, tối đa 3 lần
    Wait --> Fail: quá hạn chờ kết quả, mã khác
    Verify --> Success: đúng version
    Verify --> Fail: version khác
    Verify --> Unverified: version 0, hoặc hết lần gửi mà không đọc được
    Unverified --> [*]
    Success --> [*]
    Fail --> [*]
```

`Open`, `Data`, `Finish`: hết số lần gửi lại thì sang `Fail` với `NoReply`. `Apply`: hết số lần thì sang `Wait` (**E5**). `Verify`: JSON hỏng hoặc reply sai lớp thì gửi lại, hết số lần thì `Unverified`; version 0 thì `Unverified` ngay.

#### Request của từng bước

| `mStep` | Gửi | Hạn chờ reply | Lớp reply mong đợi |
|---|---|---|---|
| `Open` | `FwUpdateRequest(mVersion, size, mCrc)` | `openTimeoutMs` (**F1**) | `FwUpdateReply` |
| `Data` | `FwDataRequest(mSession, mBlock, ...)` | `replyTimeoutMs` | `FwDataReply` |
| `Finish` | `FwDataRequest(mSession, 0, nullptr, 0)` | `finishTimeoutMs` | `FwDataReply` |
| `Apply` | `FwUpdateApply(mSession)` | `replyTimeoutMs` | `FwUpdateApplyReply` |
| `Wait` | `FwUpdateStatus(mSession)` | `replyTimeoutMs` | `FwUpdateStatusReply` |
| `Verify` | `GetDeviceInfoRequest` | `replyTimeoutMs` | `GetDeviceInfoReply` |

#### Xử lý từng reply

`onMessage` chỉ xử lý bản tin mang TID đang chờ; bản tin khác (kể cả notify) bị bỏ qua và request đang chờ giữ nguyên. Mọi reply dùng được thì `mResends = 0` và ghi `mReport.result`. Reply `Ok` cho `FwUpdateRequest` gửi lại (cùng `session`, **F1**) xử lý như reply đầu.

| Bước | Reply | Làm |
|---|---|---|
| `Open` | `Ok`, `session != 0` | Lưu `mSession`; `mBlock = mHighBlock = 1`, `mStuck = mBusy = mReapply = 0`; log `"fw: session opened, sending %u blocks"`; `goTo(Data)` |
| | `Busy` | `++mBusy > busyRetries` thì `finish(ServerBusy)`; ngược lại `mResends = 0`, `startTimer(busyRetryMs)`, `onTimeout` gọi `sendStep` |
| | `VersionInvalid` (**Lang chốt**) | `finish(VersionRefused)`, không thử lại |
| | `WriteFail` (kho server không mở được hoặc hết chỗ), `DataInvalid`, `Ok` với `session == 0`, mã khác | `finish(Rejected)`, không thử lại |
| `Data` | `Ok`, `block == mBlock` | `mHighBlock = max(mHighBlock, mBlock + 1)` (không đặt lại `mStuck`); `mBlock < N` thì `++mBlock`, `goTo(Data)`; ngược lại ghi log `"fw: image sent, %u blocks in %llu ms"` (tính từ lúc mở phiên, `mOpenedAt`) rồi `goTo(Finish)` |
| | `Ok`, `block` khác | `finish(TransferFailed)` |
| `Data`, `Finish` | `WrongBlock`, khối chờ `e` | Xem dưới |
| | `UnknownSession` (gồm trường hợp reply `CrcMismatch`/`WriteFail` trước bị mất, **F12**) | `++mRestarts > kFwMaxRestarts` thì `finish(TransferFailed)`; ngược lại `mSession = 0`, `goTo(Open)` |
| | `WriteFail`, `DataInvalid`, `CrcMismatch`, mã khác | `finish(TransferFailed)` |
| `Finish` | `Ok`, `block == 0` | `goTo(Apply)` |
| | `Ok`, `block` khác 0 | `finish(TransferFailed)` |
| `Apply` | `Ok`, `Ongoing` | `mStep = Wait`, đặt `mWaitDeadline = now + resultTimeoutMs` nếu đây là lần đầu vào `Wait`, `startTimer(statusIntervalMs)` [GIẢ ĐỊNH: lần hỏi đầu sau một chu kỳ] |
| | `UnknownSession` | `goTo(Verify)` |
| | `UnfinishImage`, mã khác | `finish(ApplyFailed)` |
| `Wait` | `Ongoing` | Quá `mWaitDeadline` thì `finish(ResultTimeout)`; ngược lại `startTimer(statusIntervalMs)` |
| | `Idle` | `goTo(Verify)` |
| | `Receiving` (**F12**) [GIẢ ĐỊNH: server chưa áp dụng] | `++mReapply > maxResends` thì `finish(ApplyFailed)`; ngược lại `goTo(Apply)` |
| | mã khác | `finish(ApplyFailed)` |
| `Verify` | JSON hỏng | như reply sai lớp: gửi lại, hết lần thì `finish(Unverified)` |
| | `fwVersion == mVersion` | `finish(Success)` |
| | khác 0 và khác `mVersion` | `finish(VersionMismatch)` |
| | 0: reply `{}` hoặc không có version (**F12**) | `finish(Unverified)` |

`WrongBlock` với khối server đang chờ `e` (**F6**, **F7**; `e` là dữ liệu từ mạng):

```text
sent  = (mStep == Finish) ? N : mBlock           // highest data block just sent
if e == 0:                             target = Finish        // F7: the server has every byte
else if e <= N and e <= uint64(sent) + 1: target = Data, block e
else:                                  finish(TransferFailed) // F6: out of range, log e

pos = (target == Finish) ? uint64(N) + 1 : e
if pos > mHighBlock:       mHighBlock = pos                    // the server has moved on: not counted
else if ++mStuck > kFwMaxStuckBlocks: finish(TransferFailed)
goTo(target)
```

- Reply trước bị mất thì gửi lại nhận `WrongBlock` với khối kế: vượt vị trí xa nhất, không đếm vào `mStuck`. Mất reply của **khối cuối**: server trả 0, client gửi khối kết thúc.
- `mStuck` **chỉ về 0 khi mở phiên**. Không reply nào khác đặt lại nó, nên `Ok` cho khối cũ xen giữa các `WrongBlock` không xóa bộ đếm.
- `WrongBlock` 0 lặp lại khi đang `Finish` cũng đếm vào `mStuck`, nên không lặp vô hạn.
- `mHighBlock` là u64.

#### Mất gói và reply không dùng được

`onReplyTimeout` và "reply sai lớp" (`dynamic_cast` ra null) đều gọi `lost`; reply sai lớp ghi WARN một lần cho cả command:

**Đầu `sendStep` (C1):** `mStep` là `Wait` hoặc `Apply`, hạn chờ kết quả đã được đặt và `now >= mWaitDeadline` thì `finish(ResultTimeout)`, không gửi. Nhờ vậy gửi lỗi liên tục (TID 0, thử lại bằng timer) cũng có chặn.

```text
if mStep == Wait:
    if now >= mWaitDeadline: finish(ResultTimeout)
    else if wrong class: startTimer(statusIntervalMs)   // not at once; sendStep checks the deadline again
    else sendStep()                       // the reply timeout already spaced the queries
else if mResends < maxResends: ++mResends; sendStep()
else if mStep == Apply:                        // E5: the server may be applying
    mStep = Wait, mResends = 0; set mWaitDeadline if not set yet; sendStep()
else if mStep == Verify: finish(Unverified)    // F12
else finish(NoReply)
```

- **E5:** ở `Wait`, `Idle` thì kiểm version, `Ongoing` thì hỏi tiếp, `Receiving` (apply chưa tới server) thì gửi lại apply. Vòng `Apply`, `Wait`, `Apply` có chặn nhờ `mReapply`.
- **Phải gọi `lost` khi reply sai lớp:** TID đã được tiêu, sẽ không còn `onReplyTimeout`; bỏ qua thì command treo.
- Reply tới muộn của lần gửi cũ không tới command: TID đó đã bị gỡ (`droppedUnknownTid`). Gói reply lặp cũng vậy.
- `sendStep` nhận TID 0 (lỗi gửi tại máy): ở `Wait` thì `startTimer(statusIntervalMs)` rồi thử lại (server có thể đang khởi động lại); ở `Apply` khi **gửi lại vì không có reply dùng được** (`mResends > 0`) thì sang `Wait` (server có thể đã nhận lần gửi trước), lần gửi đầu lỗi vẫn là `SendFailed`; ở `Verify` thì `finish(Unverified)`; bước khác `finish(SendFailed)`. `startTimer` trả 0: `finish(Internal)`.
- **Giới hạn đã biết:** một lỗi gửi thoáng qua ở `Data` hoặc `Finish` làm hỏng cả lần truyền.

#### Hạn chờ

- **Một hạn chờ kết quả cho cả command** (`resultTimeoutMs`, mặc định 5 phút): tính từ lần đầu vào `Wait`, không đặt lại, và áp cả khi gửi lại `Apply` (do `Receiving`).
- **Không có hạn tổng cho giai đoạn truyền** (phán quyết của Dũng, giữ nguyên sau khi tính lại). Với server chạy đúng, thời gian vẫn có trần: 4 phiên nhân với hạn phiên của server, khoảng 20 phút theo mặc định. Chỉ server lỗi hoặc cố ý mới giữ client lâu hơn:

  | Yếu tố | Nhân |
  |---|---|
  | Mỗi khối chỉ được trả lời sát hạn của lần gửi cuối | (`max_resends` + 1) × `reply_timeout_ms` = 8 giây |
  | Server bắt lùi về khối 1, tối đa 3 lần mỗi phiên | 4 lượt |
  | Server báo `UnknownSession`, tối đa 3 lần | 4 phiên |

  Trần là khoảng số khối × 8 giây × 16: 4096 khối (4 MiB) là khoảng 146 giờ, tức 6 ngày, và tăng theo cỡ ảnh. Một lượt là khoảng 9 giờ. Con số này tính từ code, chưa chạy thử.

  Chấp nhận trong phạm vi hiện nay (`127.0.0.1`, có người chạy `client --fw`): mọi đường đều kết thúc, và người dùng ngắt được bằng `SIGINT`. Không thêm hạn mặc định vì client không biết `session_timeout_s` của server, đặt sai thì cắt nhầm lần truyền đang tốt.

  **Giới hạn cho app khác:** platform không có hàm hủy riêng một command, nên app chạy không người trông chỉ dừng được `FwUpdateCommand` bằng `WorkerManagement::Shutdown()`. Trước khi có app như vậy, hoặc trước khi mở cổng ra ngoài `127.0.0.1`, phải thêm một tùy chọn hạn tổng do app đặt, mặc định tắt.

#### Kết thúc và hủy

`finish(ctx, o)`:

1. `o` khác `Success`, `mSession != 0` và `mStep` là `Data`, `Finish`, `Apply` hoặc `Wait` (C2): gửi `FwUpdateAbort(mSession)` **một lần** bằng `sendRequest`, không chờ (command dừng ngay nên reply bị bỏ). Server đang áp dụng thì trả `Ongoing`, vô hại. Phần gửi bọc `try/catch` (C3): lỗi chỉ ghi log, bước 2 vẫn chạy.
2. `report(o)`: điền `outcome`, `step`, `targetVersion`; gọi `mOnResult` trong `try/catch`; gán `mOnResult = nullptr`.
3. Trả `CMD_STOP`.

- `UnknownSession` ở `Data` hoặc `Finish` đặt `mSession = 0` trước khi mở lại, nên không gửi hủy cho phiên đã mất.
- `onShutdown` gọi `finish(ctx, Cancelled)`: lúc này `sendRequest` vẫn gửi được (endpoint còn mở) [GIẢ ĐỊNH: ngắt client cũng gửi hủy].
- Destructor: `mOnResult` còn thì `report(Internal)`, không gửi gì. Đường này phủ exception trong callback (C7).

### 4.7 Luồng

Nâng cấp thành công:

```mermaid
sequenceDiagram
  participant A as App client
  participant C as FwUpdateCommand
  participant P as Blocking pool
  participant S as Server
  A->>C: create(server, path, version)
  C->>P: runBlocking(đọc ảnh, tính CRC)
  P-->>C: ảnh và crc
  C->>S: FwUpdateRequest
  S-->>C: FwUpdateReply Ok, session
  loop khối 1 đến N
    C->>S: FwDataRequest (session, b, data)
    S-->>C: FwDataReply Ok, b
  end
  C->>S: FwDataRequest (session, 0)
  S-->>C: FwDataReply Ok, 0
  C->>S: FwUpdateApply
  S-->>C: FwUpdateApplyReply Ok
  S-)A: FwUpdateApplyNotify Ok, version (tới handler của app, không tới command)
  loop mỗi 2 giây tới khi Idle
    C->>S: FwUpdateStatus
    S-->>C: FwUpdateStatusReply Ongoing hoặc Idle
  end
  C->>S: getdeviceinfo 0x1401
  S-->>C: 0x2401 fwVersion
  C-->>A: done(Success)
```

Có mất gói:

```mermaid
sequenceDiagram
  participant C as FwUpdateCommand
  participant S as Server
  C->>S: FwDataRequest khối 5 (TID a)
  S--xC: FwDataReply Ok 5 bị mất
  Note over C: hết 2 giây, gửi lại lần 1
  C->>S: FwDataRequest khối 5 (TID b)
  S-->>C: FwDataReply WrongBlock, đang chờ 6
  Note over C: có tiến, nhảy tới khối 6
  C->>S: FwDataRequest khối 6
  S-->>C: FwDataReply Ok 6
  C->>S: FwUpdateApply
  S--xC: reply bị mất, server áp dụng xong, về Idle
  C->>S: FwUpdateApply (gửi lại)
  S-->>C: FwUpdateApplyReply UnknownSession
  C->>S: getdeviceinfo
  S-->>C: fwVersion đúng bản đã gửi
  Note over C: done(Success)
```

**Hạn phiên 5 phút (Lang chốt 28/12):** server tính từ lúc mở phiên, không gói nào làm mới. Ảnh không truyền, kiểm và được yêu cầu apply kịp thì client nhận `UnknownSession`: ở `Data`, `Finish` mở lại tối đa 3 lần rồi `TransferFailed` (khoảng 20 phút); ở `Apply` thì kiểm version và ra `VersionMismatch`.

**Tốc độ truyền và cỡ ảnh.** Mỗi lúc chỉ một khối trên đường truyền, nên tốc độ bằng `block_size` chia cho thời gian một lượt. Đây là giới hạn của giao thức đã duyệt (không có cửa sổ nhiều khối). Đo bằng `app_fw2_upgrade` ngày 28/12/2026 (Long; WSL, `127.0.0.1`, kho ở `/tmp`, ảnh 4 MiB, khối 1024 byte): 266–267 khối mỗi giây ở bản plain và asan, 249 ở bản tsan, tức khoảng 3,7 ms một lượt.

| `block_size` | Truyền được trong 300 giây | Ảnh 128 MiB cần |
|---|---|---|
| 1024 (mặc định) | khoảng 80 MB | khoảng 490 giây: **không kịp** |
| 2020 (tối đa) | khoảng 160 MB | khoảng 250 giây, còn khoảng 50 giây để kiểm CRC và gửi apply |

Dòng 2020 là tính, giả định số khối mỗi giây không đổi theo cỡ khối; chưa đo. Vì vậy `max_image_mb = 128` mặc định của server lớn hơn cỡ ảnh truyền kịp với các mặc định còn lại. Ảnh lớn: đặt `session_timeout_s` theo số khối chia tốc độ đo được trên máy thật, cộng dư cho kiểm CRC và mất gói; hoặc tăng `block_size`. Khối trên khoảng 1440 byte bị cắt mảnh IP khi MTU là 1500.

**3,7 ms đến từ đâu: chưa biết.** Đọc code thì đường đi của một khối không có `sleep`, không polling, không `fsync` (chỉ `pwrite`; `fdatasync` một lần lúc kiểm CRC) và không ghi log. Mỗi khối có sáu lần đánh thức thread: thread nhận, worker, pool, worker của server, rồi thread nhận và worker của client. Bản asan nhanh bằng bản plain, nên thời gian có vẻ nằm ở chờ, không ở tính toán; nghi nhất là độ trễ đánh thức thread trên máy ảo WSL. [CẦN XÁC NHẬN: tốc độ trên máy Linux thật.]

**Hai hạn chờ (S7):** ghi một khối, server cho job 10 giây, client chờ 4 lần × `replyTimeoutMs` 2 giây = 8 giây; kiểm CRC, server cho 300 giây, client chờ 4 lần × `finishTimeoutMs` 60 giây = 240 giây. Đĩa đứng thì client báo `NoReply` trước khi server bỏ cuộc. Không đổi giá trị.

**Notify trong lúc command đang chạy:** command không nhận notify (C8). Notify đi đường riêng: thread nhận, handler đăng ký ở mục 4.5, hàm của app. Mất notify không ảnh hưởng kết luận. Theo chốt của Lang, phiên đã về `Idle` trước khi notify được gửi, nên command **có thể kết luận trước khi notify tới**; app chờ thêm một khoảng ngắn (mục 4.9).

### 4.8 Cấu hình phía client

```cpp
// platform/messaging/FwClientIni.h  -- apart from FirmwareIni.h: no firmwaremgmt header for the client
namespace CCMessaging {
	// [fwupdate] reply_timeout_ms, open_timeout_ms, busy_retries, busy_retry_ms, max_resends,
	// block_size. A missing section or key keeps the value
	// in options. false (options unchanged, reason logged): the file cannot be read or a value is bad.
	bool readFwClientIni(const std::string& path, CCCommand::FwUpdateOptions& options);
}
```

Cách đọc theo khuôn `PerformanceIni.cpp`, cùng kiểu tham số `const std::string&` với `readFirmwareIni` của server. Khóa phía server cùng mục (`enabled`, `dir`, `version`, `max_image_mb`, `session_timeout_s`) bỏ qua không cảnh báo; khóa khác: WARN, bỏ qua. Server cũng bỏ qua không cảnh báo sáu khóa ở bảng dưới.

| Khóa | Mặc định | Khoảng hợp lệ [GIẢ ĐỊNH] |
|---|---|---|
| `reply_timeout_ms` | 2000 | 100 đến 600000 |
| `open_timeout_ms` (**F1**) | 15000 | 100 đến 600000 |
| `busy_retries` | 3 | 0 đến 100 |
| `busy_retry_ms` | 2000 | 100 đến 600000 |
| `max_resends` | 3 | 0 đến 100 |
| `block_size` | 1024 | 1 đến 2020 |

### 4.9 App `client`

```text
client [config.ini] [--fw <file> <major.minor.patch>]
```

- Không có `--fw`: chạy như sau PeerMgmt, thêm `registerFwUpdateClient` để in notify (HLD 4.4: kể cả client không gửi firmware).
- Có `--fw`: chỉ heartbeat và `FwUpdateCommand`; **không** gửi sample, SET_GPIO, không poll performance [GIẢ ĐỊNH, cho gọn và dễ đọc kết quả].

Thứ tự khởi động ở chế độ `--fw`:

1. Kiểm tham số (đủ ba đối số, `parseFwVersion`) trước khi tạo thread nào. Sai thì in `usage: ...`, thoát 1.
2. Log, `WorkerConfig`, tín hiệu như hiện có; `WorkerManagement::Init`, `MessageRouter::Init`. `!WorkerManagement::hasBlockingPool()` thì thoát 1 (command đọc ảnh bằng `runBlocking`).
3. `loadPeerMgmt`; khác `kOn` thì dừng, thoát 1 (không có nó thì không kiểm được version).
4. `registerFwUpdateClient` **trước khi mở cổng**; handler chỉ ghi `status` và `version` vào một `std::atomic<uint64_t>`, `main` đọc ra và in. Hai notify tới sát nhau thì chỉ in cái sau; chấp nhận vì notify chỉ để hiển thị. Sau đó `openUdp("127.0.0.1", 3399)`, `udpPeer(... 3388)`, `startHeartbeat(to)`.
5. `FwUpdateOptions`: `readFwClientIni` (hỏng thì thoát 1). App không kẹp `blockSize` theo `maxMsgSize()`; lưu ý: app hạ `MessageRouter::setMaxMsgSize` thì tự giữ `blockSize <= maxMsgSize() - 28`.
6. `FwUpdateCommand::create(to, file, ver, options, onResult)`; `onResult` chép `FwReport` vào struct chung và đặt cờ `std::atomic<bool>`. `create(...)` trả `false` thì thoát 1.
7. Vòng chờ `usleep(200 ms)` tới khi có cờ hoặc tín hiệu dừng (vòng chờ phải thoát được bằng `SIGINT`, `SIGTERM`, kể cả khi `done` không bao giờ được gọi, C7).
8. Kết quả là `Success` hoặc `VersionMismatch` mà chưa in notify nào: chờ thêm tối đa 2 giây [GIẢ ĐỊNH], thôi chờ khi notify tới hoặc có tín hiệu dừng.
9. **Chốt cờ trước khi dừng** (kết quả `Cancelled` do chính việc dừng sinh ra vẫn là "bị ngắt"), rồi dừng theo thứ tự của PeerMgmt: `Router::Stop`, `stopPeerMgmt`, `Shutdown`, `Close`, `unloadPeerMgmt`, `LogClose`.

Dòng in ra (stdout, `fflush` sau mỗi dòng):

`report.result` là mã **nhận gần nhất** và chỉ có nghĩa khi `hasResult` đúng; không thì in `none`. Dòng kết quả ghi `last code` vì mã này không phải lúc nào cũng là lý do của kết quả.

| Khi | Dòng |
|---|---|
| Bắt đầu | `[client] firmware image <file>, target <ver>` |
| Notify | `[client] firmware notify: <fwResultName>, version <ver>` |
| Kết thúc | `[client] firmware result: <fwOutcomeName> (target <ver>, server <ver hoặc unknown>, step <fwStepName>, last code <fwResultName hoặc none>)` |
| `VersionRefused`, in thêm | `[client] the server already runs this version or a newer one` |
| Bị ngắt | `[client] firmware update interrupted` |

| Mã thoát | Nghĩa |
|---|---|
| 0 | `Success` |
| 1 | Sai tham số, không khởi động được, hoặc `ImageError` |
| 2 | Mọi kết quả thất bại khác (gồm `ServerBusy`, `VersionRefused`, `Rejected`, và `Internal` khi pool từ chối việc đọc ảnh) |
| 3 | `Unverified`: không xác nhận được (**F12**) [GIẢ ĐỊNH] |
| 130 | Bị ngắt trước khi có kết quả |

`client/client.ini` mẫu thêm:

```ini
[fwupdate]
; reply_timeout_ms = 2000
; open_timeout_ms = 15000
; busy_retries = 3
; busy_retry_ms = 2000
; max_resends = 3
; block_size = 1024
```

### 4.10 App `server`

Nội dung `loadFirmware`, `stopFirmware`, `unloadFirmware`, `FirmwareConfig` và cách đọc khóa server: **xem LLD server**. App chỉ làm:

1. `signal(SIGXFSZ, SIG_IGN)` cạnh hai `signal` hiện có.
2. Đọc mục `[fwupdate]` ngay trước khi nạp (bước 3). Đọc hỏng thì không nạp bằng giá trị mặc định, chỉ firmware bị tắt.
3. Sau `loadPeerMgmt`, trước `openUdp`: `loadFirmware(std::move(cfg))`. `kFailed`: `reportOff` như hiện có. `kOff`: in lý do thật, không dùng câu cứng của `reportOff` (Y6): `[server] firmware update: off (enabled = false)` hoặc `[server] firmware update: off (no dir in [fwupdate])`. Nạp được thì in `[server] firmware update: ON, version <ver>`. Hỏng không làm server dừng. `[peer] fw_version` vẫn được đọc làm giá trị ban đầu; `loadFirmware` chỉ ghi đè khi firmware bật (Y1).
4. `stopAll()` theo bảng chung ở HLD firmware mục 5.6 và HLD PeerMgmt mục 5.13 (dừng `stopPerformance` → `stopFirmware` → `stopPeerMgmt`), rồi `LogClose`.

`server/server.ini` mẫu thêm (để `dir` dạng comment, chức năng mặc định tắt vì thiếu `dir`):

```ini
[fwupdate]
enabled = true
; absolute path of the store directory; without it the feature stays off
; dir = /var/lib/nemgmt/fw
version = 1.0.0
; max_image_mb = 128
; session_timeout_s = 300
```

## 5. Thứ tự commit

Theo HLD mục 9; mỗi commit build và qua các ca của nó. Commit 2 (`firmwaremgmt`) thuộc LLD server.

| # | Commit | Phần của LLD này | Kiểm |
|---|---|---|---|
| 0 | PeerMgmt K1 đến K7 | `FwVersion.h` (K3), `sendNotify`, `setFwVersion(uint32_t)` | theo đề xuất PeerMgmt |
| 1 | `Message: firmware update v2 messages` | `FwMsgIds.h`, `FwMessages.*`, `tests/fw2_msg_test.cpp` | ca `fw2_msg_*`, `apps-check` |
| 2 | `Firmware: ...` | không | |
| 3 | `Command, Messaging: server side ...` | `FwUpdateMessages.*` (server load gọi `registerFwMessages`) | ca server |
| 4 | `Command: firmware update client` | `FwUpdateCommand.*`, `FwClientIni.*`, `tests/fw2_client_test.cpp`, `tests/fw2_e2e_test.cpp` | ca `fw2_client_*`, `fw2_end_to_end_slow_open`, asan, tsan |
| 5 | `Apps: firmware update v2` | `client`, `server`, ini, `tests/app_run.sh` | `app-run`, `apps-check` |
| 6 | `Docs: ...` | không (Dũng) | |

Không sửa `Makefile` nào cho phần này: các thư mục đã nằm trong `platform/Makefile` và `PLATFORM_DIRS`.

## 6. Kế hoạch test

Không có "code cũ" để chạy ca đỏ (version 1 đã xóa). Vân làm hỏng tạm một luật (nhảy khối `WrongBlock`; kiểm Length của `decode`) để chắc ca bắt được.

Phần này **14 ca**, LLD server 14 ca, cả chức năng **28 ca**. `fw2_version_text` thuộc K3 của PeerMgmt (file `FwVersion.h` tạo ở đó), không tính ở đây.

### 6.1 `tests/fw2_msg_test.cpp`

| Ca | Kiểm |
|---|---|
| `fw2_msg_roundtrip` | Đủ 11 bản tin: MsgID, loại (request, reply, notify), mã hóa rồi `stampWireLengthAndSeq` rồi giải mã; so **từng byte** với mảng viết tay; giá trị biên (u64 và u32 toàn 1, `status` 200 giữ nguyên, khối 2020 byte, khối 0) |
| `fw2_msg_rejects_bad_sizes` | Mỗi bản tin: thiếu 1 byte, thừa 1 byte, VALUE rỗng, gói 13 byte, Length khai khác số byte thật, MsgID của lớp khác: `-1` và trường về mặc định. `FwDataRequest`: VALUE 13 byte và 14 + 2021 byte bị bỏ; `dataLength` nhỏ hơn, lớn hơn (tới 65535), bằng 0 có dữ liệu: `decode` đạt, `declaredLength()` và `data().size()` đúng như trên dây. `encode` với bộ đệm thiếu 1 byte: `-1`, không ghi |

### 6.2 `tests/fw2_client_test.cpp`

Server giả như `tests/perf_poll_test.cpp`: một `IChannel` giả ghi lại mọi gói gửi ra (giải mã bằng chính lớp bản tin); test dựng reply cùng TID và đưa vào bằng `MessageRouter::onReceive`. Một helper "server theo kịch bản" trả lời đúng mặc định, từng ca chỉ ghi đè chỗ cần. Hạn chờ rút còn 100 đến 200 ms qua `FwUpdateOptions`. Kênh giả phải hiện thực cả hàm loại peer mà PeerMgmt thêm vào `IChannel`.

| Ca | Kiểm |
|---|---|
| `fw2_client_success` | **Mất notify:** đúng thứ tự bản tin, nội dung `length`, `crc`, `session`, từng khối (khối cuối ngắn; ảnh chia hết cho `block_size`); `Ongoing` rồi `Idle`; `done(Success)` đúng một lần; không gửi hủy; **không gửi notify vẫn thành công** |
| `fw2_client_survives_loss` | Mất reply một lần ở khối giữa, **khối cuối** (server trả `WrongBlock` 0, **F7**), khối 0, apply, status, `getdeviceinfo`: vẫn `Success`. Mất reply `CrcMismatch` hoặc `WriteFail` thì lần gửi lại nhận `UnknownSession` và client mở lại (**F12**). Thêm: reply lặp, reply muộn của TID cũ, reply đúng TID nhưng sai lớp (command gửi lại, không treo) |
| `fw2_client_expected_block` | `WrongBlock` nhảy tới (đúng `sent + 1`) và lùi; `e = 0` thì gửi khối 0 (**F7**); lần thứ 4 không tiến trong một phiên thì `TransferFailed` và có hủy, kể cả khi `Ok` cho khối cũ xen giữa các `WrongBlock`. **F6, dữ liệu không tin cậy:** `block` bằng `sent + 2`, `N + 1`, `0xFFFFFFFF`, ở cả bước truyền và khối 0: `TransferFailed`, không gửi khối nào theo giá trị đó, có hủy |
| `fw2_client_open_slow_and_lost` | **F1:** reply mở phiên tới sau `replyTimeoutMs` nhưng trong `openTimeoutMs` (mô phỏng mở kho chậm hơn 2 giây): chỉ một `FwUpdateRequest`, `Success`. **Mất reply mở phiên:** gửi lại, nhận `Ok` cùng `session`, `Success`. `Busy` rồi `Ok` thì thành công; `Busy` mãi thì đúng `busyRetries + 1` gói, `ServerBusy` |
| `fw2_client_errors_and_restarts` | `UnknownSession` ở khối giữa và khối 0: mở phiên mới, gửi lại từ khối 1 bằng `session` mới, không hủy phiên cũ; lần thứ 4 thì `TransferFailed`. Bước mở: `VersionInvalid` cho `VersionRefused`; `WriteFail`, `DataInvalid` và `Ok` với `session` 0 cho `Rejected`; mỗi trường hợp đúng một gói, không thử lại. Bước truyền: `WriteFail`, `DataInvalid`, `CrcMismatch`, mã 200: `TransferFailed`, đúng một `FwUpdateAbort`. `UnfinishImage`: `ApplyFailed` |
| `fw2_client_concludes_by_version` | Apply trả `Ongoing`; apply trả `UnknownSession` thì hỏi version ngay; version cũ (đường `ApplyFail`): `VersionMismatch`; reply `{}` hoặc `getdeviceinfo` im lặng: `Unverified` (**F12**); status mất reply liên tục hoặc `Ongoing` mãi: `ResultTimeout` đúng hạn; status `Receiving`: gửi lại apply, quá số lần thì `ApplyFailed`; **E5:** mất hết reply của apply thì hỏi status, `Ongoing` rồi `Idle` cho `Success` |
| `fw2_client_ends_without_server` | Im lặng từ đầu: đúng `maxResends + 1` gói, `NoReply`; im ở giữa: có hủy. Gửi lỗi: `SendFailed`. File không có, rỗng, là thư mục, là FIFO: `ImageError`, không gói nào. Shutdown giữa lúc truyền: `Cancelled` đúng một lần, có gói hủy |
| `fw2_client_wait_bounded` | **C1:** sau reply apply, kênh giả gửi lỗi liên tục (TID 0): `ResultTimeout` đúng hạn, `done` một lần, command kết thúc. **C2:** kết thúc ở `Wait` (hết hạn, shutdown) có đúng một lần thử gửi `FwUpdateAbort`; lệnh hủy lỗi hoặc ném vẫn báo đúng kết quả (C3) |
| `fw2_client_notify_reaches_app` | `registerFwUpdateClient`: notify đúng gọi hàm của app với `status`, `version`; notify sai cỡ bị bỏ; hàm ném exception không làm hỏng việc nhận; `readFwClientIni` nhận giá trị đúng, từ chối giá trị ngoài khoảng |

`tests/fw2_e2e_test.cpp`:

| Ca | Kiểm |
|---|---|
| `fw2_end_to_end_slow_open` | `FwUpdateCommand` thật với năm command server thật trong **một tiến trình** (`loadPeerMgmt`, `loadFirmware` với kho giả, `registerFwUpdateClient`). Kênh giả đưa gói trở lại `MessageRouter::onReceive` trên một thread giao riêng, **làm rơi** reply mở phiên đầu tiên và vài reply dữ liệu, **nhân đôi** `FwUpdateRequest` và vài khối. Kho mở chậm (cổng chặn, lâu hơn `openTimeoutMs` rút ngắn). Kết quả: `done(Success)` đúng một lần; `begin` và `apply` mỗi thứ một lần; ảnh trong kho đúng từng byte; không có `Busy` |

Các ca chạy `plain`, `asan`, `tsan` (M4).

### 6.3 `tests/app_run.sh`

Chỉ trong hai ca firmware, `server.ini` có thêm mục `[fwupdate]` (`dir = $D/store`, `version = 1.0.0`) và mục `[log]` ghi ra stdout; `client.ini` cũng có `[log]`. Xong hai ca thì trả lại file cũ, nên các ca khác không đổi. Cần `[log]` vì script đọc output trong lúc app còn chạy: không có nó thì stdout chuyển hướng bị đệm. Mỗi ca firmware tạo lại `$D/store` (`mkdir -m 700`), ảnh nhỏ `$D/fw.img` (64 KiB) và ảnh lớn `$D/fw_big.img` (4 MiB) từ `/dev/urandom`. Dòng log của server ở chỗ chờ khởi động lại: `firmware update: restart needed after applying version <ver> (not implemented)` (LLD server mục 4.3).

Khung của ca đầu (bản đủ ở `tests/app_run.sh`):

```bash
begin app_fw2_upgrade
fwSetup      # fresh store, [log] and [fwupdate] in server.ini
clientIni    # [log] in client.ini
check "server is listening" startServer "$D/server.out"
startClient "$D/client.out" --fw "$D/fw_big.img" 1.1.0
finish $CPID 3100     # beyond the 5 min session
check "client exit code 0" exitedWith 0
check "client reports success" has "$D/client.out" "[client] firmware result: success"
check "notify arrived" has "$D/client.out" "[client] firmware notify: ok, version 1.1.0"
check "server reached the restart placeholder" waitFor "$D/server.out" "restart needed after applying version 1.1.0" 50
# measured, not asserted: blocks per second reaching the server within the 5 min session
grep -o "fw: image sent, [0-9]* blocks in [0-9]* ms" "$D/client.out" |
    awk '{ print "app_fw2_upgrade: " int($4 * 1000 / ($7 ? $7 : 1)) " blocks/s (" $4 " blocks, " $7 " ms)" }'
startClient "$D/client2.out" --fw "$D/fw.img" 1.1.0
finish $CPID
check "same version: exit code 2" exitedWith 2
check "same version refused" has "$D/client2.out" "[client] firmware result: version invalid"
check "same version explained" has "$D/client2.out" "already runs this version"
check "server is still running" kill -0 $SPID
interrupt $SPID
check "server exit code 0" exitedWith 0
check "no sanitizer report" clean "$D/client.out" "$D/server.out"
end
```

| Ca | Bước | Kiểm |
|---|---|---|
| `app_fw2_upgrade` | Như trên; số khối mỗi giây đo được ghi vào báo cáo, để biết ảnh lớn nhất truyền kịp trong 5 phút trên `127.0.0.1` | Thành công, notify, chỗ chờ khởi động lại, server còn phục vụ; chạy lại cùng version thì thoát 2, `version invalid` và `already runs this version`, không có thêm dòng khởi động lại |
| `app_fw2_client_killed_midway` | `session_timeout_s = 3`. Client 1: `block_size=16`, `fw_big.img`, 1.1.0; chờ `fw: session opened` rồi `kill -9`. Client 2 ngay sau đó: `busy_retries=0`, **version khác (1.2.0)**, để không trùng luật lặp lần mở (C6). `sleep 8`. Client 3: `fw.img`, 1.1.0, ini thường | Client 2 thoát 2, `server busy`; client 3 thoát 0. Thread dọn thức đúng lúc phiên hết hạn, nên phiên đóng sau khoảng 3 giây; 8 giây là dư. Client 3 dùng ảnh nhỏ để kịp hạn 3 giây |

`client.ini` của ca cuối được ghi đè tạm cho client 1, client 2 rồi trả lại.

### 6.4 Lệnh kiểm layering

```bash
grep -nE '#include .*(messaging|transport|worker|command|firmwaremgmt|peermgmt|utils|log)/' platform/message/Fw*           # không có dòng nào
grep -nE '#include .*(messaging|transport|firmwaremgmt)/' platform/command/FwUpdateCommand.*                                # không có dòng nào
grep -nE '#include .*firmwaremgmt/' platform/messaging/FwUpdateMessages.* platform/messaging/FwClientIni.*                  # không có dòng nào
grep -rnE '0x(12|22|32)0[0-9A-F]\b' platform include server client tests | grep -vE 'Fw(MsgIds|Messages)|fw2_'          # không ai dùng trùng
```

## 7. Chỗ giáp ranh, các LLD khác phải khớp

| # | Với | Cần khớp |
|---|---|---|
| J1 | Server | Dùng đúng tên và offset ở mục 4.2 đến 4.4 (`FwResult::Ok`, `FwMessages.h`, `registerFwMessages()`); không định nghĩa lại bản tin |
| J2 | Server | `FwDataReply.block`: `Ok` là khối vừa nhận (khối 0 trả 0); `WrongBlock` là khối đang chờ, **0 khi đã đủ byte** (**F7**, Quân chốt, kể cả chưa kiểm CRC), không bao giờ N+1 |
| J3 | Server | Server chỉ dùng `declaredLength()` và `data().size()`; lớp bản tin không lọc hai giá trị này |
| J4 | Server | `FirmwareConfig`, `readFirmwareIni(const std::string&, ...)`; dòng log khởi động lại `firmware update: restart needed after applying version <ver> (not implemented)`; `session_timeout_s` nhận giá trị 3; kho nhận `dir` nằm dưới `/tmp` |
| J5 | Server | Server đọc ini ở `FirmwareIni.*` (commit 3), client ở `FwClientIni.*` (commit 4); cùng mục `[fwupdate]`, mỗi bên bỏ qua khóa của bên kia không cảnh báo |
| J6 | PeerMgmt module | `FwVersion.h` đúng mục 4.2 và tự đứng được; `GetDeviceInfoReply` có `uint32_t fwVersion() const`, 0 khi không biết; header `GetDeviceInfoRequest.h`, `GetDeviceInfoReply.h`; `loadPeerMgmt` đăng ký factory của cả hai |
| J7 | PeerMgmt | `startHeartbeat` gửi nhịp đầu ngay khi bắt đầu, để server có client trong danh sách trước khi apply |
| J8 | PeerMgmt worker | `sendRequest` từ `onShutdown` vẫn gửi; `onMessage` hai tham số |
| J11 | Server | **Lang chốt:** apply thành công thì cập nhật version ngay, trước notify, phiên về `Idle`. Version mới phải đặt xong **trước khi** `FwUpdateStatus` trả được `Idle`, nếu không client kết luận nhầm `VersionMismatch` |
| J9 | Server | **F1/D1, Lang chốt:** `FwUpdateRequest` lặp khi đang mở kho thì bỏ; lặp của chính phiên đó (cùng địa chỉ, `version`, `length`, `crc`, chưa nhận khối nào) thì trả `Ok` cùng `session`. Hạn mở kho phải nhỏ hơn 15 giây của client |
| J10 | Server | Version không mới hơn trả `VersionInvalid` (12); quá lớn hoặc `length` 0 trả `DataInvalid`; kho không mở được hoặc hết chỗ trả `WriteFail`; chỉ bận thật trả `Busy` |

## 8. Giả định và điểm cần xác nhận

[GIẢ ĐỊNH] (ngoài các giả định của HLD mục 14 mà LLD dùng nguyên):

1. Ngắt client thì gửi hủy và gọi `done(Cancelled)`.
2. Lần hỏi `FwUpdateStatus` đầu tiên sau một chu kỳ 2 giây.
3. Trần ảnh phía client 1 GiB; hạn đọc ảnh 60 giây.
4. Khoảng hợp lệ của các khóa ini phía client.
5. Chế độ `--fw` không gửi sample, SET_GPIO, không poll performance.
6. `FwDataRequest` có hơn 2020 byte dữ liệu bị `decode` từ chối.
7. `VersionInvalid` mang giá trị 12. Ảnh quá lớn hoặc `length` 0 là `DataInvalid` (giả định của Quân); kho không mở được là `WriteFail` (Dũng). Hạn phiên 5 phút chỉ áp cho giai đoạn Receiving (Quân). E5: mất reply apply thì hỏi status (giả định của Quân). App chờ notify tối đa 2 giây.
8. `Busy` được thử lại 3 lần, cách 2 giây.
9. `Receiving` khi chờ apply thì gửi lại `FwUpdateApply`.
10. `Unverified` có mã thoát 3.

[CẦN XÁC NHẬN: cỡ ảnh firmware thật và RAM của máy chạy client, vì client giữ cả ảnh trong bộ nhớ.]

**Bảo mật (G5, không đổi so với HLD 12.1):** không xác thực; command chỉ ghép reply theo TID, không kiểm bên gửi (F17); notify ai cũng giả được và app chỉ in ra.
