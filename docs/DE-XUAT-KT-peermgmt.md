# Đề xuất kiến trúc hệ thống: module `platform/peermgmt` và cách command trả lời request

| Mục | Giá trị |
|---|---|
| Mã | KT-20261226-02 |
| Người viết | Dũng, 28/12/2026, viết lại từ bản nháp thảo luận Lang và Quân 26–28/12/2026 (bản nháp: file này tại commit `ee87f52`) |
| Code nền | `main` tại `ee87f52` (đã xóa firmware version 1 ở `a3c0382`) |
| Sửa lần 2 | 28/12/2026, theo review của Tú (`docs/BAO-CAO-review-peermgmt-fw-v2-hld.md`), hai điểm Lang chốt cùng ngày (dòng 29, 30 ở mục 10) và đề nghị từ LLD (mục 12.2) |
| Sửa lần 3 | 28/12/2026, theo lượt review bốn LLD của Tú (mục 12.3) và chốt mới của Lang (dòng 31 ở mục 10) |
| Mức | M4, thay đổi kiến trúc mức hệ thống. Tài liệu này đóng vai HLD. LLD: `docs/LLD-peermgmt-module.md` (K1–K4, K7), `docs/LLD-peermgmt-worker.md` (K5, K6) |
| Liên quan | `docs/DE-XUAT-KT-fw-update-v2.md` (mục 4.8, 4.9, 4.12; mục số của bản nháp tại `ee87f52`) dùng module này. Bản viết lại của tài liệu đó nêu những gì nó cần ở `PeerMgmt`; mục 5.12 dưới đây đối chiếu từng điểm |
| Trạng thái | **Lang đã duyệt 28/12/2026 (Q-013, QĐ-071).** Tú đã review HLD và LLD, tài liệu đã sửa theo. Được code. |

Cách đọc: **Lang chốt** là điểm đã quyết, bảng đầy đủ ở mục 10. **[GIẢ ĐỊNH]** là chỗ đội tự chọn, Lang sửa được, gom ở mục 11. **[CẦN XÁC NHẬN]** là sự thật đội chưa biết. Chỗ Dũng có ý kiến khác nằm riêng ở mục 9; phần thiết kế vẫn viết đúng theo điểm Lang đã chốt.

## 1. Bối cảnh

### 1.1 Vì sao cần

Firmware version 2 cần hai thứ platform chưa có: server phải biết client nào đang online để gửi notify, và client phải hỏi được thông tin của server (trước hết là firmware version). Lang yêu cầu thiết kế lại phần giám sát peer thành module `PeerMgmt`, đồng thời bỏ `CCCommand::Peer` để command không còn phải cầm địa chỉ.

Đề xuất gồm hai phần, **làm một lượt** (Lang chốt):

1. Module mới `platform/peermgmt`: thông tin của chính tiến trình, danh sách peer đầu xa đang online, lớp trừu tượng của peer.
2. Thay `CCCommand::Peer` trong toàn bộ code. Command trả lời bằng `ctx.reply(rsp)`, không cần biết request đến từ đâu.

### 1.2 Hiện trạng

Hình hiện trạng: `messaging` đang ôm cả trạng thái peer, và địa chỉ đi xuyên qua mọi layer.

```mermaid
flowchart TB
  subgraph APP["Ứng dụng"]
    A1["client: watch, info, subscribe<br/>server: Init"]
  end
  subgraph MSG["messaging"]
    R["MessageRouter<br/>gọi noteReceived cho mọi gói"]
    PM["PeerMonitor<br/>bảng peer, luật Online/Offline,<br/>danh sách subscriber, trả lời heartbeat"]
    HB["HeartbeatCommand<br/>một command cho mỗi peer"]
  end
  subgraph CORE["worker, command"]
    W["Worker, TxLedger, Context<br/>chuyền Peer trong Event"]
    C["Command<br/>tự cất Peer mFrom rồi truyền lại<br/>sendReply(rsp, mFrom, tid)"]
  end
  T["transport<br/>chỉ gửi nhận bytes, địa chỉ là u64"]
  A1 --> PM
  R --> PM
  HB --> PM
  PM --> HB
  R -->|"Peer (channel, addr)"| W
  W -->|"Peer (channel, addr)"| C
  C -->|"Peer (channel, addr)"| W
  R --> T
```

Đọc từ code tại `ee87f52`:

- `PeerMonitor` nằm trong `platform/messaging` và giữ bảng trạng thái dùng chung cho cả tiến trình. Điều này trái luật layer (QĐ-066: `messaging` không giữ trạng thái hay luật nghiệp vụ).
- Theo dõi chỉ có một chiều. Bên gọi `watch(peer)` gửi heartbeat 5 giây một lần, chờ reply 2 giây, trượt 3 lần liên tiếp thì `Offline`. Bên nhận heartbeat trả lời ngay trên thread nhận và **không ghi lại ai đã gửi** (`answerHeartbeat`), nên server không biết client nào online.
- Peer chỉ là địa chỉ: `struct Peer { uint32_t channel; uint64_t addr; }` trong `platform/command/CommandTypes.h`. Không có định danh, không có hàm liệt kê.
- `MessageRouter::onReceive` gọi `PeerMonitor::noteReceived` (lấy khóa của bảng peer) cho mọi gói nhận được, chỉ để cập nhật `lastSeen`.
- Request từ mạng tạo một command mới qua `registerCommand<T>`; `T` được dựng từ `Peer`. Command cất `Peer` rồi trả lời bằng `sendReply(rsp, to, tid)`. Tham số `from` của `onMessage` **không command nào trong `platform/` dùng tới**.
- Reply được ghép với request chỉ bằng TID (`TidTable`, `TxLedger`), không cần địa chỉ.

### 1.3 Kiểm kê nơi dùng `CCCommand::Peer`

Có **85 file** nhắc tới kiểu `Peer` (đếm bằng `grep -rlE '\bPeer\b'` trên `*.h`, `*.cpp` ngày 28/12/2026, sau khi xóa firmware version 1; bản nháp ghi khoảng 100 file là số trước khi xóa).

| Thư mục | Số file | Số lần xuất hiện | Kiểu dùng | Việc phải làm |
|---|---|---|---|---|
| `platform/command` | 50 | 74 | 36 file phía trả lời (15 responder thiết bị, lớp cơ sở `DeviceResponderBase`, `PerfQueryCommand`, `SampleResponderCommand`): constructor nhận `Peer from`. 10 file phía gửi (`PerfPollCommand`, `ReadFlashIdCommand`, `SetGpioCommand`, `SampleRequestCommand`, `SamplePeriodicRequestCommand`): giữ `mTo`. `SampleCommand` (2 file): chỉ có `onMessage`. `ICommand.h`, `CommandTypes.h` | Phía trả lời: bỏ tham số và trường, dùng `ctx.reply`. Phía gửi: đổi kiểu `mTo`. Mọi command: bỏ tham số `from` của `onMessage` |
| `platform/worker` | 8 | 18 | `Context`, `Event`, `ISender`, `TxLedger`, `worker` | Thêm nguồn gốc của request, đổi kiểu nơi gửi |
| `platform/messaging` | 6 | 40 | `MessageRouter`, `PeerMonitor`, `HeartbeatCommand` | Đổi `MessageRouter`; bỏ `PeerMonitor`; dời `HeartbeatCommand` |
| `client` (lúc đếm còn app `m2m`, đã bỏ khỏi dự án này) | 2 | 4 | Lấy `Peer` từ `udpPeer` rồi truyền cho command | Đổi kiểu biến |
| `tests` | 19 | 96 | Hook của `Probe`, sender giả, handler của router | Sửa máy móc theo chữ ký mới |

Ngoài 85 file trên còn phải sửa: `server/server.cpp` (gọi `PeerMonitor::Init`), `platform/message/HeartbeatMsg.*`, `tests/message_test.cpp` (ca heartbeat 14 byte), và các Makefile. Có 8 chỗ `registerCommand<` và 18 chỗ `sendReply(`, tính cả khai báo.

### 1.4 Đích

Hình đích, vẽ theo layer. Mũi tên là "dùng"; mọi phụ thuộc chỉ đi xuống.

```mermaid
flowchart TB
  APP["Ứng dụng: server, client<br/>gọi hàm load, hỏi danh sách peer"]
  subgraph L4["Layer messaging"]
    LOAD["Lắp ráp: PeerFeature, PeerIni<br/>đọc cấu hình, nạp, khởi động, dừng"]
    ROUTE["Định tuyến: MessageRouter, PeerMessages<br/>giải mã, tạo đối tượng peer, trả lời heartbeat"]
  end
  subgraph L3["Layer thực thi"]
    CMD["command<br/>HeartbeatCommand, GetDeviceInfoCommand,<br/>GetDeviceInfoResponderCommand"]
    WRK["worker<br/>giữ nguồn gốc của request,<br/>ctx.reply"]
  end
  subgraph L2["Module peermgmt: trạng thái và luật"]
    LOC["LocalPeerMgmt<br/>peer_id, firmware version của chính mình"]
    REM["RemotePeerMgmt<br/>danh sách peer online, thread 5 giây"]
    PEER["IPeer, UdpPeer, FifoPeer"]
  end
  subgraph L1["Layer dưới"]
    MSGD["message<br/>định dạng heartbeat, getdeviceinfo"]
    TR["transport<br/>endpoint, hàm đổi địa chỉ"]
    JS["json"]
  end
  APP --> LOAD
  APP --> ROUTE
  APP --> REM
  LOAD --> LOC
  LOAD --> REM
  LOAD --> ROUTE
  ROUTE --> REM
  ROUTE --> CMD
  ROUTE --> WRK
  ROUTE --> TR
  CMD --> LOC
  CMD --> REM
  CMD --> MSGD
  WRK -->|"chỉ IPeer.h"| PEER
  REM --> PEER
  PEER -->|"chỉ hàm đổi địa chỉ"| TR
  MSGD --> JS
```

| Layer | Làm | Không làm |
|---|---|---|
| `message` | Định dạng heartbeat (có `peer_id`) và `getdeviceinfo` (JSON), kiểm độ dài gói, có hàm phân tích JSON để command gọi | Không biết danh sách peer; không phân tích JSON trên thread nhận |
| `messaging`, phần định tuyến | Giải mã, tạo `UdpPeer` hoặc `FifoPeer` cho bên gửi, giao request cho worker. Trả lời heartbeat ngay trên thread nhận, kèm một lời gọi ghi nhận xuống `RemotePeerMgmt` | Không giữ danh sách peer, không quyết online hay offline |
| `messaging`, phần lắp ráp | Đọc cấu hình, sinh `peer_id` khi thiếu, nạp `LocalPeerMgmt`, đăng ký bản tin và handler, khởi động và dừng `PeerMgmt` | Không giữ trạng thái nghiệp vụ, không áp luật |
| `command` | Gửi heartbeat định kỳ; hỏi và trả lời `getdeviceinfo` | Không giữ danh sách peer; không xử lý địa chỉ |
| `worker` | Giữ nguồn gốc của từng command (nơi gửi tới và TID), gửi reply về đúng nơi đó | Không biết loại peer, không include `transport` |
| `peermgmt` | Giữ danh sách peer đầu xa, luật 3 chu kỳ, giới hạn 256, thông tin của chính mình, thread kiểm tra | Không giải mã bản tin, không mở socket, không gọi `messaging`, `command`, `worker` hay module firmware |
| `transport` | Gửi nhận bytes, đổi địa chỉ | Không biết peer, bản tin hay command |

Trả lời heartbeat là việc duy nhất chạy trên thread nhận mà không qua command. Lang đã đồng ý giữ như hiện nay để không tạo một command cho mỗi gói heartbeat.

### 1.5 Luồng chính

**Heartbeat hai phía.** Hai bên dùng chung một luật và một loại danh sách.

```mermaid
sequenceDiagram
  participant HC as HeartbeatCommand (client)
  participant CR as RemotePeerMgmt (client)
  participant SM as PeerMessages (server, thread nhận)
  participant SR as RemotePeerMgmt (server)
  loop 5 giây một lần
    HC->>SM: heartbeat 0x1001, peer_id của client
    SM->>SR: heartbeatSeen(peer_id, peer)
    Note over SR: thêm dòng mới, hoặc cập nhật thời điểm và địa chỉ
    SM-->>HC: reply 0x2001, peer_id của server
    HC->>CR: heartbeatSeen(peer_id của server, peer đang theo dõi)
  end
  Note over CR,SR: mỗi bên có thread kiểm tra 5 giây một lần, xóa dòng quá 3 chu kỳ
```

**Một request bất kỳ.** Mỗi bản tin đến tạo một command, worker thực hiện rồi gửi ra luôn (Lang chốt).

```mermaid
sequenceDiagram
  participant N as Mạng
  participant M as MessageRouter (thread nhận)
  participant W as Worker
  participant C as Command
  N->>M: request, TID = t
  M->>M: giải mã, tạo đối tượng peer của bên gửi
  M->>W: createFromRequest(request, peer)
  Note over W: ghi nguồn gốc của command: peer và t
  W->>C: onStart(ctx, request)
  Note over C: thực thi trên module quản lý
  C->>W: ctx.reply(rsp)
  W-->>N: rsp với TID = t, về đúng nơi gửi tới
  C-->>W: CMD_STOP
  Note over W: stopCommand dọn timer, sổ request và nguồn gốc
```

## 2. Vì sao đây là thay đổi kiến trúc mức hệ thống

- [x] Ranh giới module và phụ thuộc: thêm `peermgmt`; `worker`, `command`, `messaging` phụ thuộc module này; `message` phụ thuộc `json`; `peermgmt` phụ thuộc phần đổi địa chỉ của `transport`.
- [x] Mô hình luồng: thêm một thread nền 5 giây; worker giữ thêm nguồn gốc của request.
- [ ] Mô hình tiến trình: không đổi.
- [x] Cơ chế messaging: heartbeat đổi luật; đổi chữ ký `ISender`, `RequestHandler`.
- [x] Định dạng trên dây: heartbeat có thêm 4 byte `peer_id`; bản tin mới `0x1401`/`0x2401`.
- [x] Thêm, bỏ thành phần: thêm `peermgmt`, bỏ `PeerMonitor`, bỏ luồng subscribe.
- [x] Cấu trúc build: thêm `peermgmt` vào `SUBDIRS` của `platform/Makefile` và `PLATFORM_DIRS` của `tests/Makefile`.
- [x] Quyết định đã ghi trong tài liệu: `DESIGN-worker-event.md` §4.2, §4.5, §4.7, §6, §8, §10 bước 6; `ARCHITECTURE.md` §3, §4.3, §4.5, §6.

## 3. Các phương án

| Phương án | Mô tả | Ưu | Nhược, rủi ro |
|---|---|---|---|
| (a) Giữ nguyên | `PeerMonitor` ở `messaging`, `CCCommand::Peer` như cũ | Không tốn công | Server không biết client nào online, firmware version 2 không làm được notify; `messaging` tiếp tục trái luật layer |
| (b) Thêm `PeerMgmt`, giữ `CCCommand::Peer` làm địa chỉ của gói | Quân từng khuyến nghị | Sửa ít file, không đổi API công khai | Hai thứ cùng gọi là "peer"; command vẫn cầm địa chỉ. **Lang không chọn** |
| (c) Thay `CCCommand::Peer` bằng `IPeer` trong tham số `from` và `to` | Chữ ký giữ dạng cũ, chỉ đổi kiểu | Sửa máy móc | Command vẫn phải cất nơi gửi và truyền lại; dễ trả nhầm chỗ |
| (d) Bảng TID chiều nhận ở `messaging` | Router nhớ TID nào đến từ đâu, command gọi `sendReply(rsp, tid)` | Command không cầm địa chỉ | TID do bên gửi chọn nên có thể trùng; phải có hạn xóa và giới hạn số dòng; gói giả làm đầy bảng. **Quân đã rút** |
| (e) Worker giữ nguồn gốc của từng command, command gọi `ctx.reply(rsp)` | Mỗi request một command nên nguồn gốc sống đúng bằng command | Không cần bảng, không có dòng hết hạn, không có chuyện trùng TID, command không thấy địa chỉ | Đổi chữ ký `onMessage`, `Context`; sửa khoảng 85 file. **Lang chọn** |

Về nhịp kiểm tra danh sách: dùng một command với timer trên worker thì không tốn thread, nhưng trạng thái của module sẽ phụ thuộc vào worker. **Lang chọn thread riêng.** Cách này giống `performancemgmt`.

Về nhịp triển khai: (A) làm một lượt, (B) hai bước. **Lang chọn (A).**

## 4. Khuyến nghị

Chọn **(e) + thread riêng + làm một lượt**, đúng như Lang đã chốt. Lý do kỹ thuật:

- Command đã sinh ra cho đúng một request, nên gắn nguồn gốc vào command là chỗ đặt tự nhiên và không thể rò: xóa command là mất nguồn gốc.
- Không command nào dùng tham số `from` của `onMessage`, nên bỏ nó không mất chức năng nào.
- Làm một lượt nhưng chia thành tám commit (mục 7), mỗi commit build được và qua test, nên vẫn soát được từng phần.

## 5. Thiết kế

Chữ ký dưới đây ở mức HLD; Lan chốt chi tiết trong LLD. Tên lớp, hàm và file là [GIẢ ĐỊNH] trừ tên module, `LocalPeerMgmt`, `RemotePeerMgmt` và `ctx.reply`.

### 5.1 File

| File | Nội dung |
|---|---|
| `platform/peermgmt/IPeer.h` | `IPeer`, `PeerType`, `PeerPtr`. Chỉ include thư viện chuẩn, nên `worker` và `command` dùng được mà không kéo theo `transport` |
| `platform/peermgmt/UdpPeer.*`, `FifoPeer.*` | Lớp cụ thể của từng transport |
| `platform/peermgmt/LocalPeerMgmt.*`, `RemotePeerMgmt.*`, `PeerMgmt.*` | Thông tin của mình, danh sách đầu xa, khởi động và dừng cả module |
| `platform/transport/PeerAddress.h` | Tách từ `IEndpoint.h`: `udpAddress`, `fifoAddress`, `fifoPath`, thêm hàm tách ngược địa chỉ UDP. `IEndpoint.h` include lại file này nên code cũ không đổi |
| `platform/message/PeerMsgIds.h`, `GetDeviceInfoRequest.*`, `GetDeviceInfoReply.*`, `HeartbeatMsg.*` (sửa), `FwVersion.h` (đưa lại từ version 1: đổi giữa `1.2.3` và u32) | Bản tin |
| `platform/command/HeartbeatCommand.*` (dời từ `messaging`), `GetDeviceInfoCommand.*`, `GetDeviceInfoResponderCommand.*` | Thực thi |
| `platform/messaging/PeerMessages.*`, `PeerFeature.*`, `PeerIni.*` | Đăng ký bản tin; lắp ráp; đọc cấu hình |

### 5.2 Lớp

```mermaid
classDiagram
  class IPeer {
    <<abstract>>
    +peerId() u32
    +type() PeerType
    +info() string
    +sameAddress(other) bool
    +withPeerId(id) PeerPtr
    +sendable() bool
    #channel() u32
    #sendAddress() u64
  }
  class UdpPeer {
    +setAddress(ip) bool
    +setPort(port)
    +address() string
    +port() u16
  }
  class FifoPeer {
    +setAddress(fifoAddr) bool
    +path() string
  }
  class LocalPeerMgmt {
    +load(info) bool
    +setFwVersion(version)
    +peerId() u32
    +info() LocalPeerInfo
  }
  class RemotePeerMgmt {
    +heartbeatSeen(peerId, from) SeenResult
    +listOnline() danh sách RemotePeer
    +find(peerId) RemotePeer
    +findByAddress(peer) RemotePeer
  }
  class PeerMgmt {
    +Init(config) bool
    +Stop()
    +Reset()
  }
  class Context {
    +reply(rsp) bool
    +requestPeer() PeerPtr
    +sendRequest(req, to, timeoutMs) u64
    +sendNotify(msg, to) bool
  }
  class Worker {
    -command và nguồn gốc theo CmdId
  }
  IPeer <|-- UdpPeer
  IPeer <|-- FifoPeer
  RemotePeerMgmt o-- IPeer
  PeerMgmt --> LocalPeerMgmt
  PeerMgmt --> RemotePeerMgmt
  Context --> Worker
  Worker o-- IPeer
```

### 5.3 `IPeer`, `UdpPeer`, `FifoPeer`

```cpp
namespace CCPeer {
	enum class PeerType : uint8_t { Udp, Fifo };
	class IPeer;
	using PeerPtr = std::shared_ptr<const IPeer>;      // never changed after it is shared

	class IPeer {
		public:
			virtual ~IPeer() = default;
			uint32_t peerId() const;                    // 0 = unknown
			virtual PeerType    type() const = 0;
			virtual std::string info() const = 0;       // for logs, e.g. "udp 127.0.0.1:3399 channel 1"
			virtual bool        sameAddress(const IPeer& other) const = 0;   // takes no lock
			virtual PeerPtr     withPeerId(uint32_t id) const = 0;           // a copy that carries the id
			bool                sendable() const;       // sendAddress() != 0; takes no lock
		protected:
			// For MessageRouter only: which endpoint, and the transport address.
			uint32_t            channel() const;
			virtual uint64_t    sendAddress() const = 0;                     // 0 = cannot be sent to; takes no lock
		private:
			friend class CCMessaging::MessageRouter;    // forward declaration, no include
	};
}
```

- **Mỗi transport một lớp cụ thể với hàm đặc thù** (Lang chốt). `UdpPeer` giữ IP và cổng; địa chỉ gửi được tính ra từ hai trường đó. `FifoPeer` giữ địa chỉ do `transport` cấp, kèm đường dẫn để in log.
- **`FifoPeer` chỉ dựng từ địa chỉ `transport` đã cấp** (P5), không nhận đường dẫn thô lấy từ gói, vì `fifoAddress()` ghi nhớ mọi đường dẫn mới mà không có giới hạn. `sameAddress` trả `false` khi một trong hai bên không gửi tới được.
- **Không đổi sau khi chia sẻ.** `setAddress`, `setPort` chỉ gọi lúc dựng. Sau đó đối tượng chỉ được cầm qua `PeerPtr` (con trỏ tới hằng), trình biên dịch chặn việc sửa. Khi địa chỉ đổi thì thay đối tượng mới.
- **Ai sở hữu:** dùng chung qua `shared_ptr`. Thread nhận tạo; worker giữ một bản trong nguồn gốc của command; danh sách của `RemotePeerMgmt` giữ một bản. Peer bị xóa khỏi danh sách thì command đang cầm vẫn dùng được, chỉ là gửi có thể không tới.
- **Command cầm gì:** command trả lời request không cầm gì. Command chủ động gửi giữ một `PeerPtr mTo`, lấy từ danh sách hoặc từ `MessageRouter::udpPeer` / `fifoPeer` khi địa chỉ được cấu hình sẵn.
- **`channel()` và `sendAddress()` là `protected`, chỉ `MessageRouter` (friend) gọi được** (P8). Command, worker và app gọi thì không biên dịch được. So hai bên gửi thì dùng `sameAddress`, in log thì dùng `info`.
- **`sendable()` công khai** cho biết có địa chỉ để gửi hay không, mà không lộ địa chỉ. `RemotePeerMgmt` dùng hàm này để từ chối peer không gửi tới được, nên không cần thêm friend thứ hai. Hàm chỉ đọc trường của đối tượng, không lấy khóa của `transport`. `true` không bảo đảm gói sẽ tới nơi.
- Gói từ FIFO không kèm đường dẫn vẫn có đối tượng peer (không null), chỉ là `sendable()` bằng `false`: request vẫn chạy như hiện nay, gửi reply thì thất bại.
- `peerId()` bằng 0 ở mọi đối tượng tạo cho một gói thường, vì chỉ heartbeat mang `peer_id`. Bên cần biết thì hỏi `RemotePeerMgmt::findByAddress`.

**Chỗ khác bản nháp:** bản nháp gợi ý đặt `IPeer` ở `platform/command`. Dũng đặt ở `platform/peermgmt/IPeer.h`, vì đặt ở `command` thì `peermgmt` phải include `command`, trong khi `command` lại gọi `peermgmt`, thành vòng phụ thuộc giữa hai thư mục.

### 5.4 `LocalPeerMgmt`

```cpp
struct LocalPeerInfo {
	uint32_t peerId = 0;           // != 0 once loaded
	uint32_t fwVersion = 0;        // same layout as FwVersion.h; 0 = unknown
};
class LocalPeerMgmt {
	public:
		static bool          load(LocalPeerInfo info);   // once, at start-up; a second call is refused
		static void          setFwVersion(uint32_t version);   // any thread, may be called again; see below
		static uint32_t      peerId();                   // 0 before load()
		static LocalPeerInfo info();                     // a copy
};
```

- `peer_id` nạp **một lần lúc khởi động**, do hàm load của `messaging` gọi, và không đổi tới khi tiến trình dừng (Lang chốt). Module không tự đọc file và không gọi module firmware.
- **Firmware version cập nhật lại được khi tiến trình đang chạy.** Module firmware gọi `setFwVersion` **sau khi apply thành công, ngay trước khi phiên đổi sang Idle** (Lang chốt 28/12/2026, dòng 31 ở mục 10). Nhờ vậy, client thấy phiên đã Idle thì `getdeviceinfo` chắc chắn đã trả version mới. `setFwVersion` gọi được nhiều lần, từ mọi thread, dưới khóa lá.
- **Ai bảo đảm đúng lúc:** module firmware, bên duy nhất gọi `setFwVersion`. `LocalPeerMgmt` không biết trạng thái phiên và không kiểm, vì muốn kiểm thì phải phụ thuộc ngược vào module firmware.
- Từ khi xóa firmware version 1, chưa có module nào cấp firmware version. [GIẢ ĐỊNH] `loadPeerMgmt` lấy **giá trị ban đầu** từ khóa `[peer] fw_version`. Không có khóa đó thì reply là `{}`, client hiểu là không biết version. Từ firmware version 2, khóa này **vẫn giữ** (Quân chốt, Y1): `loadFirmware` chạy ngay sau `loadPeerMgmt`, và khi firmware bật thì ghi đè bằng version đọc từ kho qua `setFwVersion`. Firmware tắt (cấu hình mặc định, thiếu `dir`) thì giá trị ban đầu còn nguyên.
- [GIẢ ĐỊNH] Gọi `setFwVersion` khi module chưa nạp thì bị bỏ qua, có log cảnh báo.
- **Chủ của phần này:** `setFwVersion(uint32_t)` thuộc `PeerMgmt`, không phải đề xuất firmware (Quân chốt, P1; xem mục 5.12).

### 5.5 `RemotePeerMgmt`

```cpp
struct PeerMgmtConfig {
	uint32_t periodMs = 5000;      // one heartbeat period, for the 3-period rule
	uint32_t checkMs  = 5000;      // period of the checking thread; not in the ini file
	size_t   maxPeers = 256;
};
struct RemotePeer {
	PeerPtr peer;                                       // carries peer_id and the current address
	std::chrono::steady_clock::time_point lastHeartbeat;
	std::chrono::steady_clock::time_point joinedAt;
};
enum class SeenResult : uint8_t { Added, Refreshed, AddressChanged, Full, Ignored };

class RemotePeerMgmt {
	public:
		static SeenResult heartbeatSeen(uint32_t peerId, const PeerPtr& from);
		static std::vector<RemotePeer>   listOnline();
		static std::optional<RemotePeer> find(uint32_t peerId);
		static std::optional<RemotePeer> findByAddress(const IPeer& peer);
};
```

Luật của danh sách. **Bất biến: mỗi `peer_id` có tối đa một dòng, và mỗi địa chỉ có tối đa một dòng.** Với heartbeat mang `peer_id` A đến từ địa chỉ X:

| Dòng có `peer_id` A | Dòng đang giữ địa chỉ X | Kết quả | Trả về |
|---|---|---|---|
| Có | Chính dòng A | Cập nhật thời điểm | `Refreshed` |
| Có | Không có | Cập nhật thời điểm, thay đối tượng peer bằng địa chỉ X | `AddressChanged` |
| Có | Dòng B khác | Cập nhật dòng A sang địa chỉ X **và xóa dòng B** | `AddressChanged` |
| Không có | Dòng B khác | **Thay dòng B bằng dòng A.** Số dòng không tăng, nên làm được cả khi danh sách đầy | `Added` |
| Không có | Không có, còn chỗ | Thêm dòng mới, online | `Added` |
| Không có | Không có, đã đủ 256 | Không nhận, vẫn trả lời heartbeat. Peer đã có trong danh sách vẫn được cập nhật | `Full` |

- **Một địa chỉ chỉ có một tiến trình**, nên cùng địa chỉ mà `peer_id` mới nghĩa là tiến trình đó đã khởi động lại: thay dòng cũ (Lang chốt 28/12/2026). Nhờ vậy client không cấu hình `peer_id` khởi động lại vẫn chỉ nhận mỗi notify một lần. Phía client cũng đúng như thế khi server khởi động lại.
- **Cả bảng trên chạy trong một lần giữ khóa.** Không bên nào thấy được lúc hai dòng cùng địa chỉ. Đối tượng peer mới được tạo trước khi lấy khóa, đối tượng cũ hủy sau khi nhả khóa.
- **`findByAddress` trả tối đa một dòng**: bản sao của dòng còn hạn đang giữ địa chỉ đó, mang `peer_id` của heartbeat gần nhất. Không có dòng nào, dòng đã quá hạn, hoặc địa chỉ không gửi tới được thì trả rỗng.
- Đổi địa chỉ, thay dòng và danh sách đầy đều có log cảnh báo, giới hạn tần suất.
- `heartbeatSeen` trả `Ignored`, không làm gì, khi: `peer_id` bằng 0; peer không gửi tới được (`sendable()` bằng `false`); module chưa nạp, đã dừng hoặc đã gỡ (P4). Lúc đó handler cũng không trả lời heartbeat.
- Quá 3 chu kỳ không có heartbeat thì thread kiểm tra xóa dòng.
- **Có trong danh sách nghĩa là online.** Không lưu trạng thái `Offline`. Thời hạn là 15 giây, kiểm 5 giây một lần, nên dòng bị xóa trong khoảng 15 đến 20 giây sau heartbeat cuối. Trong khoảng chờ xóa đó, `listOnline`, `find` và `findByAddress` đã bỏ qua dòng quá hạn (P11), nên bên hỏi không nhận peer đã quá hạn. Dòng quá hạn mà có heartbeat trở lại thì tính là vào mới.
- **Cả hai phía dùng một danh sách và một luật.** Phía gửi heartbeat ghi nhận server khi nhận reply. Địa chỉ ghi vào danh sách là địa chỉ nó đang theo dõi, không lấy từ nguồn của gói reply.
- App muốn biết "server của tôi có online không" thì không cần biết `peer_id` của server: gọi `findByAddress(*to)`. `client` dùng cách này thay cho `info` và `subscribe`.
- **Không còn luồng subscribe.** Không có bản tin nội bộ báo peer vào hay ra danh sách.

### 5.6 Khóa và thread

```mermaid
flowchart LR
  RX["Các thread nhận<br/>heartbeat tới (server)"] -->|"heartbeatSeen"| L["Danh sách peer<br/>một khóa lá (ILock)"]
  WK["Thread worker<br/>reply heartbeat (client),<br/>command hỏi danh sách"] -->|"heartbeatSeen, listOnline, find"| L
  TH["Thread kiểm tra<br/>5 giây một lần"] -->|"xóa dòng quá 3 chu kỳ"| L
  MAIN["Thread main<br/>Init, Stop, Reset"] -->|"dừng và chờ thread"| TH
```

| Dữ liệu | Ai chạm | Bảo vệ |
|---|---|---|
| Danh sách peer, cờ dừng, bộ giới hạn log | Thread nhận, worker, thread kiểm tra, `main` | Một khóa lá của `RemotePeerMgmt` |
| `LocalPeerInfo` | `peer_id` ghi một lần lúc khởi động; firmware version do module firmware ghi; mọi thread đọc | Một khóa lá riêng |
| Đối tượng `IPeer` đã chia sẻ | Mọi thread đọc | Không đổi sau khi chia sẻ |
| Nguồn gốc của command | Chỉ thread worker sở hữu command | Không cần |

- **Khóa lá:** trong khóa chỉ so sánh, chép và sửa danh sách. Không gọi `LogPrint`, hàm nào của `transport` có lấy khóa, hay module khác; `sameAddress` và `sendable` không lấy khóa nên gọi được. Quyết trong khóa, nhả khóa rồi mới log, đúng luật `DESIGN-worker-event.md` §6. Đối tượng peer cũ cũng được hủy ngoài khóa.
- **Thread kiểm tra** tạo qua `ThreadFactory`, ngủ trên `ICondition::waitUntil`, dậy ngay khi `Stop()`. Exception trong một lượt được bắt tại chỗ, thread chạy tiếp lượt sau. Thread không chạm command, worker hay transport.
- **Thời gian** đo bằng `steady_clock`, chỉnh giờ hệ thống không ảnh hưởng.
- Trạng thái dùng chung không bị hủy lúc tiến trình thoát, như `PeerMonitor` hiện nay, để lời gọi muộn không chạm vùng nhớ đã giải phóng.

Thứ tự dừng nằm ở bảng chung, mục 5.13. Một handler còn chạy dở sau `stopPeerMgmt()` gọi `heartbeatSeen` thì nhận `Ignored`; dữ liệu chỉ bị xóa ở `unloadPeerMgmt()`, khi mọi thread nhận đã dừng.

### 5.7 Worker và command

```cpp
class Context {
	public:
		// Sends rsp to where the request that created this command came from, with that request's TID.
		// rsp's MsgID must be (request & 0x0FFF) | 0x2000.
		// false: this command was not created from a request, already replied, rsp is not the reply
		// to that request, off the worker thread, no sender, or the send failed.
		bool     reply(std::unique_ptr<CCMessage::IIPBaseMessage> rsp);
		// The sender of that request (peerId() is 0); null if there is none.
		CCPeer::PeerPtr requestPeer() const;
		uint64_t sendRequest(std::unique_ptr<CCMessage::IIPBaseMessage> req,
		                     const CCPeer::PeerPtr& to, uint64_t timeoutMs);   // null to: returns 0
		// One notify message (0x3xxx), sent once with TID 0, no answer expected. false: not a notify, null to, ...
		bool     sendNotify(std::unique_ptr<CCMessage::IIPBaseMessage> msg, const CCPeer::PeerPtr& to);
		// sendReply(rsp, to, tid) is removed.
};

// ICommand: "from" is removed.
virtual int onMessage(CCWorker::Context& ctx, const CCMessage::IMessage& msg) = 0;

// WorkerManagement: used by MessageRouter::registerCommand<T>. T needs no Peer in its constructor.
template <class T, class... Args>
static CCCommand::CommandRef createFromRequest(std::unique_ptr<CCMessage::IIPBaseMessage> req,
                                               CCPeer::PeerPtr from, Args&&... args);

// ISender
virtual int send(const CCPeer::IPeer& to, const CCMessage::IIPBaseMessage& msg) = 0;

// MessageRouter
using RequestHandler = std::function<void(std::unique_ptr<CCMessage::IMessage>, CCPeer::PeerPtr)>;
static CCPeer::PeerPtr udpPeer (uint32_t channel, const char* ip, uint16_t port);   // null if ip is invalid
static CCPeer::PeerPtr fifoPeer(uint32_t channel, const std::string& path);         // null if path is empty
```

- **Nguồn gốc nằm ngay trong mục của command** trong bảng `mCmds` của worker, không phải một bảng thứ hai. Sự kiện `Start` mang nguồn gốc sang worker. `stopCommand` xóa mục đó là dọn luôn nguồn gốc, cùng lúc với timer và sổ request. Đường dừng hệ thống (`destroyAllCommands`) cũng vậy. Không có đường nào để rò.
- **`CommandRef`, `CmdId`, `TidTable` và cách ghép reply giữ nguyên** (Lang chốt). `TxLedger` chỉ đổi kiểu nơi gửi.
- **Mỗi request được trả lời tối đa một lần** [GIẢ ĐỊNH]. `ctx.reply` gọi lần hai sau khi đã gửi được thì trả `false` và log lỗi; gửi thất bại thì được thử lại. Command được trả lời muộn (ví dụ trong `onJobResult` hoặc `onTimeout`) vì nguồn gốc còn tới khi command kết thúc.
- **`ctx.reply` kiểm mã trả lời** (P9): mã của reply phải là `(mã request & 0x0FFF) | 0x2000`. Sai thì không gửi, trả `false` và log lỗi; command vẫn trả lời đúng lại được.
- Command tạo từ một notify (`0x3xxx`) có `requestPeer()` nhưng `reply` luôn trả `false`, vì notify không có reply.
- [GIẢ ĐỊNH] `sendNotify` thêm luôn trong đợt này. Firmware version 2 cần nó để báo kết quả apply cho từng peer online, và đợt này đang sửa đúng các hàm gửi đó. Notify luôn mang TID 0, kể cả khi bên gọi đã đặt khác; bên nhận không được dùng TID của notify. Mỗi lần gọi gửi cho một peer; gửi cho nhiều peer thì command tự chia lô để callback vẫn ngắn.
- Bản tin nội bộ giữa các command (`sendMessage`) không còn tham số `from`.
- Gói reply không cần đối tượng peer, nên router không tạo. Chi phí thêm chỉ ở request và notify: một lần cấp phát mỗi gói, và với FIFO thêm một lần chép đường dẫn. Hiện là chép 16 byte. Chưa đo.
- `IChannel` có thêm `peerType()` cho biết loại peer, và router có một hàm dựng peer từ kênh và địa chỉ, để tạo đúng lớp cụ thể. Cả hai phải có **từ K4**, vì heartbeat đã cần đối tượng peer. `peerType()` là thuần ảo [GIẢ ĐỊNH]: nếu có giá trị ngầm là UDP thì kênh FIFO tự viết quên khai sẽ bị dựng sai lớp mà không ai biết. `openEndpoint` thất bại nếu gặp loại endpoint chưa có lớp peer.

### 5.8 Bản tin

Mọi số nguyên là big-endian, header 14 byte giữ nguyên.

| Bản tin | MsgID | VALUE | Độ dài gói | Gói sai thì |
|---|---|---|---|---|
| Heartbeat | `0x1001` | `peer_id` u32, khác 0 | 18 byte | Bỏ, đếm vào `droppedBadMessage`, không trả lời |
| Heartbeat reply | `0x2001` | `peer_id` u32 của bên trả lời, khác 0 | 18 byte | Như trên; bên gửi coi như không có reply |
| `getdeviceinfo` | `0x1401` | rỗng | 14 byte | Bỏ nếu có VALUE |
| `getdeviceinfo` reply | `0x2401` | Một object JSON UTF-8, không có byte 0 cuối; bản đầu `{"fwVersion":"1.2.3"}` | tối đa 2048 byte | Sai độ dài thì bỏ gói. JSON hỏng hoặc không phải object thì command hỏi nhận kết quả "reply hỏng" |

- **Hai đầu phải nâng cùng lúc.** Bản cũ gửi heartbeat không có `peer_id` sẽ bị bỏ gói. Lang chốt không cần tương thích, vì cả hai đầu đều là code của mình.
- **Thread nhận không phân tích JSON** (P6). `decode` chỉ kiểm độ dài và chép chuỗi; command hỏi gọi hàm phân tích của `message` trên thread worker. Nhờ vậy gói `0x2401` không ai hỏi không làm tốn thời gian của thread nhận.
- **JSON từ mạng là dữ liệu không tin cậy.** Phân tích ở chế độ không ném exception, kiểm kiểu trước khi lấy giá trị, `fwVersion` phải đúng dạng `major.minor.patch` (`parseFwVersion`). Khóa lạ thì bỏ qua; thiếu khóa, sai kiểu hoặc sai dạng thì coi là không biết.
- Phụ thuộc mới `message` → `json`: chỉ `GetDeviceInfoReply.cpp` include `platform/json/json.hpp` (nlohmann 3.10.5, có sẵn trong repo, chỉ có header). Không thêm thư viện và không cần đưa `platform/json` vào bộ build test.
- `getdeviceinfo` trả lời **mọi bên gửi**, kể cả bên chưa có trong danh sách (Lang chốt). Điều kiện đi kèm (P7): xem lại điểm này trước khi thêm trường vào JSON hoặc mở cổng ra mạng, xem mục 8.

### 5.9 `HeartbeatCommand`

- Một command cho mỗi peer cần theo dõi. Bắt đầu bằng `startHeartbeat(to, options)`, nhận về `CommandRef`; dừng bằng `stopHeartbeat(ref)`, trả `false` khi không giao được lệnh dừng để app gọi lại. Không còn bảng "peer nào có command nào": app giữ `CommandRef`, và gọi hai lần thì có hai command.
- **Đặt timer của nhịp kế trước mọi nhánh thoát** (P3): trước khi gửi, và cả khi gửi lỗi hay reply của nhịp trước còn đang chờ. Code hiện nay trả về mà không đặt lại timer khi còn một nhịp đang chờ, nên heartbeat có thể ngừng hẳn.
- **Chu kỳ phải lớn hơn hạn chờ reply** (P3). `loadPeerMgmt` từ chối chu kỳ từ 2000 ms trở xuống.
- Mỗi nhịp gửi `LocalPeerMgmt::peerId()`. Nhận reply hợp lệ thì gọi `heartbeatSeen`. Hết hạn chờ reply hoặc gửi lỗi thì không báo gì, nhịp sau gửi tiếp; việc kết luận offline là của thread kiểm tra.
- `HeartbeatOptions` còn `intervalMs` (5000) và `timeoutMs` (2000); bỏ `missLimit` (Lang chốt). Giữ `timeoutMs` vì `sendRequest` bắt buộc có hạn chờ [GIẢ ĐỊNH].
- [GIẢ ĐỊNH] **Nhịp tính từ lúc gửi**, không phải từ lúc nhịp trước kết thúc như hiện nay. Nếu giữ cách cũ, khi mất reply thì hai heartbeat cách nhau 7 giây, và trong 15 giây chỉ còn hai cơ hội thay vì ba.

### 5.10 Cấu hình và hàm load

Mục `[peer]` trong file ini của app; mục hoặc khóa vắng thì dùng mặc định. Tên khóa là [GIẢ ĐỊNH].

| Khóa | Miền giá trị | Mặc định | Ý nghĩa |
|---|---|---|---|
| `peer_id` | 1 đến 4294967295 | sinh ngẫu nhiên mỗi lần khởi động, không lưu lại | Định danh của tiến trình |
| `heartbeat_period_s` | 3 đến 3600; phải lớn hơn hạn chờ reply 2 giây | 5 | Chu kỳ dùng cho luật 3 chu kỳ, và chu kỳ gửi ở phía gửi |
| `max_peers` | 1 đến 4096 | 256 | Giới hạn danh sách |
| `fw_version` | `major.minor.patch` | không có | Giá trị ban đầu của firmware version; module firmware ghi đè khi firmware bật (mục 5.4) |

- Giá trị ngoài miền thì cả mục `[peer]` bị từ chối và `PeerMgmt` không bật; không tự sửa thành giá trị gần nhất.
- **Hai đầu phải cấu hình cùng `heartbeat_period_s`** (P10). Phía gửi đặt 30 giây mà phía nhận để 5 giây thì peer vào ra danh sách liên tục. Không có kiểm tra tự động cho việc này.
- Không có khóa bật tắt: không tắt `PeerMgmt` bằng file cấu hình được.

```cpp
LoadResult loadPeerMgmt(PeerConfig cfg);   // after MessageRouter::Init, before opening an endpoint; kOn or kFailed
void       stopPeerMgmt();                 // after MessageRouter::Stop, before WorkerManagement::Shutdown
void       unloadPeerMgmt();               // after MessageRouter::Close
```

`loadPeerMgmt` thay cho `PeerMonitor::Init()` ở cả ba app và theo đúng khuôn `loadPerformance`. Nó **nạp module trước, đăng ký handler sau cùng** (P4), vì `MessageRouter` không có hàm gỡ handler. Khi hỏng nó ghi lý do và gỡ hết phần đã làm; tiến trình vẫn chạy các chức năng khác, chỉ không có heartbeat và `getdeviceinfo`. Số ngẫu nhiên lấy từ `secureRandom32()` của `platform/worker` ở hàm load, nên `peermgmt` không phải include `worker`.

### 5.11 Phụ thuộc sau khi đổi

| Phụ thuộc mới | Phạm vi | Trái luật `AGENTS.md` §3 không |
|---|---|---|
| `worker` → `peermgmt` | Chỉ `IPeer.h` | Không: `worker` vẫn không include `transport`, `messaging` |
| `command` → `peermgmt` | `IPeer.h`, `LocalPeerMgmt.h`, `RemotePeerMgmt.h` | Không: các header này không include `transport` |
| `peermgmt` → `transport` | Chỉ `PeerAddress.h`, và chỉ trong `UdpPeer.cpp`, `FifoPeer.cpp` | Không: `transport` không include ngược lại. `peermgmt` không thấy endpoint hay socket |
| `peermgmt` → `lock`, `thread`, `log` | Như `performancemgmt` | Không |
| `message` → `json` | Chỉ `GetDeviceInfoReply.cpp` | Không; là phụ thuộc mới, cần Lang duyệt cùng đề xuất |
| `messaging` → `peermgmt` | `MessageRouter`, `PeerMessages`, `PeerFeature` | Không |

Phụ thuộc bị bỏ: `MessageRouter` → `PeerMonitor`. Không có vòng mới giữa các thư mục. Vòng `worker` ↔ `command` đã có từ trước, không đổi.

### 5.12 Đối chiếu với nhu cầu của firmware version 2

**`PeerMgmt` là chủ của ba thứ mà cả hai đề xuất cùng nhắc tới** (Quân chốt, P1): `LocalPeerMgmt::setFwVersion(uint32_t)` ở K2, `platform/message/FwVersion.h` ở K3, `Context::sendNotify` ở K5. Đề xuất firmware chỉ dùng, không thêm lại và không đổi chữ ký.

| Firmware version 2 cần | Có ở đây |
|---|---|
| Trả lời request | `ctx.reply(rsp)` |
| Biết bên gửi request, để nhớ bên mở phiên | `ctx.requestPeer()` |
| So bên gửi gói sau với bên mở phiên, không kéo theo `transport` | `IPeer::sameAddress`; module firmware chỉ include `peermgmt/IPeer.h` |
| Danh sách peer online dạng bản sao | `RemotePeerMgmt::listOnline()` |
| Gửi notify từ command | `ctx.sendNotify(msg, to)`, thêm ở K5 |
| Nạp firmware version | `LocalPeerMgmt::setFwVersion(uint32_t)`, thêm ở K2. Gọi trong `loadFirmware` khi firmware bật, ghi đè giá trị ban đầu từ `[peer] fw_version`; gọi lại sau khi apply thành công, ngay trước khi phiên đổi sang Idle (mục 5.4) |
| `getdeviceinfo`, `FwVersion.h` | Bản tin và `FwVersion.h` ở K3, command ở K7 |

### 5.13 Thứ tự khởi động và dừng

Một bảng chung cho cả tiến trình. App không có chức năng nào thì bỏ dòng đó. Firmware chỉ có từ version 2; `performance` hiện chỉ có ở `server`.

```mermaid
flowchart LR
  subgraph UP["Khởi động"]
    U1["1. WorkerManagement::Init"] --> U2["2. MessageRouter::Init"] --> U3["3. loadPeerMgmt"] --> U4["4. loadFirmware"] --> U5["5. loadPerformance"] --> U6["6. mở cổng"] --> U7["7. startHeartbeat"]
  end
  subgraph DOWN["Dừng"]
    D1["1. MessageRouter::Stop"] --> D2["2. stopPerformance"] --> D3["3. stopFirmware"] --> D4["4. stopPeerMgmt"] --> D5["5. WorkerManagement::Shutdown"] --> D6["6. MessageRouter::Close"] --> D7["7. unload theo cùng thứ tự"]
  end
```

| Bước | Khởi động | Vì sao ở đây |
|---|---|---|
| 1 | `WorkerManagement::Init` | Mọi chức năng tạo command cần worker |
| 2 | `MessageRouter::Init` | Các hàm load đăng ký bản tin vào router |
| 3 | `loadPeerMgmt` | Firmware cần `LocalPeerMgmt` và danh sách peer |
| 4 | `loadFirmware` (version 2) | Khi firmware bật: đọc version đang chạy từ kho rồi gọi `setFwVersion`, ghi đè giá trị từ `[peer] fw_version` |
| 5 | `loadPerformance` | Không phụ thuộc hai chức năng trên |
| 6 | Mở cổng UDP hoặc FIFO | Từ đây mới có gói đến, nên không gói nào gặp module chưa nạp |
| 7 | `startHeartbeat` và các command định kỳ | Phía gửi cần kênh đã mở |

| Bước | Dừng | Sau bước này |
|---|---|---|
| 1 | `MessageRouter::Stop()` | Không nhận thêm gói |
| 2 | `stopPerformance()` | Thread đo đã dừng |
| 3 | `stopFirmware()` (version 2) | Không nhận việc mới; vẫn đọc được danh sách peer |
| 4 | `stopPeerMgmt()` | Thread kiểm tra đã dừng; danh sách vẫn đọc được, `heartbeatSeen` trả `Ignored` |
| 5 | `WorkerManagement::Shutdown()` | `onShutdown` của command vẫn đọc được danh sách, vẫn `ctx.reply` và `ctx.sendNotify` được; sau bước này không còn command nào. Từ bước 1 không còn heartbeat mới, nên nếu bước này phải chờ hơn 15 giây thì `listOnline` lọc hết dòng quá hạn và trả rỗng (giới hạn, S4) |
| 6 | `MessageRouter::Close()` | Đóng cổng, mọi thread nhận đã dừng |
| 7 | `unloadPerformance()`, `unloadFirmware()`, `unloadPeerMgmt()` | Xóa dữ liệu của từng module, ngược thứ tự nạp |

Khởi động hỏng giữa chừng (ví dụ cổng bận) thì chạy đủ các bước dừng; hàm stop, unload của chức năng chưa nạp không làm gì.

## 6. Ảnh hưởng

**API công khai, không tương thích ngược (G2):**

| Thay đổi | App phải sửa gì |
|---|---|
| Bỏ `CCCommand::Peer` | Dùng `CCPeer::PeerPtr` |
| `ICommand::onMessage` bỏ tham số `from` | Sửa chữ ký ở mọi command |
| `Context::sendReply` bỏ, thay bằng `reply` | Command trả lời: `ctx.reply(rsp)` |
| `Context::sendRequest`, `ISender::send`, `WorkerManagement::sendMessage`, `deliverReply`, `MessageRouter::send`, `udpPeer`, `fifoPeer`, `RequestHandler` đổi kiểu hoặc bỏ tham số | Đổi kiểu biến |
| `registerCommand<T>` đòi `T` dựng được không tham số | Bỏ `Peer` khỏi constructor |
| Bỏ `PeerMonitor`, `PeerInfo`, `PeerState`, `PeerStatusMsg` | Dùng `loadPeerMgmt`, `startHeartbeat`, `RemotePeerMgmt` |

**File bị xóa (G4, cần Lang duyệt cùng đề xuất):** `platform/messaging/PeerMonitor.h`, `PeerMonitor.cpp`; `platform/messaging/HeartbeatCommand.h`, `HeartbeatCommand.cpp` (dời sang `platform/command`); `tests/peer_monitor_test.cpp` (thay bằng `tests/peer_mgmt_test.cpp` và `tests/peer_heartbeat_test.cpp`). Luồng subscribe nằm trong các file này và trong `HeartbeatMsg.h` (`MSG_PEER_STATUS_TYPE`), và `PeerStatusLogger` của app `m2m` (app này đã bỏ khỏi dự án này).

**Build:** `platform/Makefile` thêm `peermgmt` vào `SUBDIRS` (giữ CRLF); `platform/peermgmt/Makefile` mới theo khuôn các module khác; `tests/Makefile` thêm `peermgmt` vào `PLATFORM_DIRS`. Không thêm thư viện ngoài.

**Tài liệu cập nhật sau khi Lang duyệt:** `ARCHITECTURE.md` §3, §4.3, §4.5, §4.7, §5, §6 và thêm một mục cho `peermgmt`; `DESIGN-worker-event.md` §4.2, §4.3, §4.5, §4.7, §5, §6, §8, §10; `AGENTS.md` §1 và §3 (Quân).

## 7. Kế hoạch chuyển đổi

Một lượt, tám commit trên `main`. Mỗi commit build được và qua các ca liên quan. Không commit nào để hai cách trả lời cùng tồn tại: trước K5 chỉ có `sendReply`, từ K5 chỉ có `ctx.reply`.

| Commit | Nội dung | Ai | Vì sao tách được |
|---|---|---|---|
| K1 | `transport/PeerAddress.h`; `IPeer` (gồm `sendable()`, phần `protected` cho router), `UdpPeer`, `FifoPeer`; thư mục và Makefile mới | Long | Chỉ thêm |
| K2 | `LocalPeerMgmt` (gồm `setFwVersion(uint32_t)`), `RemotePeerMgmt`, `PeerMgmt`, thread kiểm tra | Hưng | Chỉ thêm, chưa ai gọi |
| K3 | Bản tin `getdeviceinfo`, `FwVersion.h`, phụ thuộc `message` → `json` | Long | Chỉ thêm |
| K4 | `IChannel::peerType()` và hàm dựng peer trong `MessageRouter`; heartbeat có `peer_id`; `PeerMessages`, `PeerFeature`, `PeerIni`; dời `HeartbeatCommand`; xóa `PeerMonitor` và luồng subscribe; sửa ba app | Long; Hưng xem `HeartbeatCommand` | `CCCommand::Peer` còn trên đường gửi nhận; chỗ nối gom ở router và `startHeartbeat`, K6 xóa |
| K5 | Nguồn gốc trong worker, `createFromRequest`, `ctx.reply`, `ctx.sendNotify`; mọi command trả lời chuyển sang cách mới; xóa `Context::sendReply` | Hưng: `worker`, `command`. Long: `registerCommand`. Vân: `tests` | Nguồn gốc tạm giữ kiểu `Peer` cũ. Ba file test cũ dùng `sendReply` phải sửa cùng commit, nếu không thì không biên dịch được |
| K6 | Thay `CCCommand::Peer` bằng `PeerPtr` ở mọi nơi còn lại, thêm `ctx.requestPeer()`, bỏ `from` của `onMessage`, xóa `struct Peer`. Gồm cả chỗ nối của K4: `platform/messaging/PeerMessages.cpp` và `tests/peer_heartbeat_test.cpp` | Hưng: `worker`, `command` (gồm `HeartbeatCommand` đã dời). Long: `messaging`, app. Vân: `tests` | Sửa máy móc, trình biên dịch chỉ ra chỗ sót |
| K7 | Command hỏi và trả lời `getdeviceinfo`, đăng ký, `client` in version của server | Long | Dùng luôn cách trả lời mới |
| K8 | Cập nhật `ARCHITECTURE.md`, `DESIGN-worker-event.md`; báo cáo | Dũng, Vân | Chỉ tài liệu |

- `ctx.requestPeer()` chỉ có từ K6, vì ở K5 nguồn gốc còn là kiểu `Peer` cũ. Từ K5 tới K6, dòng log của `SampleResponderCommand` tạm không in bên gửi.
- K6 là commit lớn nhất. Ba người sửa ba vùng file khác nhau trên cùng cây làm việc, rồi Quân gom thành một commit, vì chữ ký chung chỉ đổi được cùng lúc.
- Vân viết test từ LLD song song với code. Test của commit nào đi cùng commit đó.
- **Kiểm sau mỗi commit:** `plain` các ca của chức năng và `apps-check`. Sau K2, K4, K5, K6 thêm `asan`, `tsan`. Sau K7 một lượt đủ bộ `test`, `asan`, `tsan`, `app-run`.
- **Quay lui:** `git revert` từ commit cuối ngược lên, vì commit sau dùng chữ ký của commit trước.
- Firmware version 2 bắt đầu sau K7.

### 7.1 Kế hoạch test: khoảng 27 ca mới

Sáu ca 21–26 thêm sau hai lượt review, vượt mức 10–20 của việc M3/M4; giữ vì mỗi ca kiểm một luật mới. Danh sách và tên ca cuối cùng do hai LLD giữ. Ca 2, 14, 15, 16 đi cùng K5; ca 17 và 21 đi cùng K6. Một tiến trình chỉ có một `PeerMgmt`, nên "đầu kia" trong test là socket thô hoặc kênh giả, và mỗi peer giả phải có địa chỉ riêng.

| # | Tên ca | Kiểm gì |
|---|---|---|
| 1 | `peer_addresses_round_trip` | IP, cổng và đường dẫn đổi sang địa chỉ gửi rồi tách ngược đúng; IP sai bị từ chối; cùng địa chỉ khác kênh là khác nhau; peer không gửi được thì `sendable()` và `sameAddress` đều `false` |
| 2 | `ctx_send_notify_checks_kind` | Notify tới đúng peer với TID 0; bản tin không phải notify hoặc peer rỗng thì trả `false`, không gửi |
| 3 | `peer_first_heartbeat_adds_online` | Heartbeat đầu tiên thêm một dòng; tìm được theo `peer_id` và theo địa chỉ |
| 4 | `peer_same_id_new_address_updates_row` | Vẫn một dòng, địa chỉ mới; bản sao lấy trước đó không đổi |
| 5 | `peer_expires_after_three_periods` | Còn khi chưa quá hạn, mất sau khi quá hạn; quay lại là dòng mới |
| 6 | `peer_list_full_refuses_new_keeps_old` | Đầy thì không nhận mới, dòng cũ vẫn cập nhật; hết hạn thì nhận lại |
| 7 | `peer_mgmt_stop_wakes_thread` | `Stop` trả về ngay, gọi hai lần không sao; sau `Stop` thì `heartbeatSeen` trả `Ignored` mà danh sách vẫn đọc được; `Reset` xóa danh sách |
| 8 | `peer_list_concurrent_access` | Nhiều thread ghi nhận, liệt kê trong lúc thread kiểm tra xóa và lúc `Stop`, `Reset` chạy; chạy với tsan |
| 9 | `local_peer_loads_once` | Nạp lần hai bị từ chối; `peer_id` 0 bị từ chối; `setFwVersion` gọi lại nhiều lần được và không đổi `peer_id` |
| 10 | `heartbeat_carries_peer_id` | 18 byte, đúng thứ tự byte (thay ca 14 byte) |
| 11 | `heartbeat_bad_value_dropped` | VALUE dài 0, 3, 5 byte hoặc `peer_id` 0: bỏ gói, đếm, không trả lời, không vào danh sách |
| 12 | `heartbeat_both_sides_list_each_other` | Qua UDP thật với socket thô đóng vai đầu kia: bên nhận heartbeat và bên gửi heartbeat đều ghi được đầu kia vào danh sách |
| 13 | `heartbeat_flood_random_ids_is_bounded` | 1000 `peer_id` giả từ 1000 địa chỉ khác nhau: danh sách dừng ở giới hạn, vẫn trả lời, log có giới hạn |
| 14 | `ctx_reply_goes_to_request_sender` | Hai bên gửi dùng trùng TID, mỗi bên nhận đúng reply của mình |
| 15 | `ctx_reply_only_once_and_only_for_requests` | Lần hai, command thường, command tạo từ notify và reply sai mã đều trả `false`; sau reply sai mã vẫn trả lời đúng được |
| 16 | `ctx_reply_late_and_in_shutdown` | Trả lời từ `onJobResult` và từ `onShutdown` vẫn tới nơi |
| 17 | `request_origin_freed_with_command` | Đối tượng peer được giải phóng khi command dừng, khi callback ném exception, khi dừng hệ thống và khi hàng đợi đầy |
| 18 | `device_info_round_trip` | Bên chưa có trong danh sách vẫn nhận được `fwVersion`; chưa cấu hình thì nhận `{}` |
| 19 | `device_info_reply_rejects_bad_json` | JSON cụt, không phải object, lồng sâu tới hết 2034 byte, UTF-8 hỏng, `fwVersion` sai kiểu hoặc sai dạng |
| 20 | `peer_ini_values_checked` | Giá trị sai thì không load, gồm chu kỳ 2 giây; thiếu khóa thì dùng mặc định, `peer_id` khác 0 |
| 21 | `ctx_reply_after_peer_removed` | Peer bị xóa khỏi danh sách khi command còn cầm: reply vẫn tới đúng địa chỉ |
| 22 | `peer_same_address_new_id_replaces_row` | Cùng địa chỉ, `peer_id` mới: còn một dòng, kể cả khi danh sách đầy. Heartbeat (A, địa chỉ của B): cập nhật A, xóa B; `findByAddress` trả A |
| 23 | `heartbeat_period_shorter_than_timeout_keeps_beating` | Tạo command với chu kỳ ngắn hơn hạn chờ, đầu kia im: nhịp vẫn đều, không ngừng |
| 24 | `peer_load_failure_leaves_nothing` | Load hỏng giữa chừng: module trở về chưa nạp, heartbeat không được trả lời, load đúng ngay sau đó thì chạy |
| 25 | `heartbeat_flood_one_address_log_bounded` | 1000 `peer_id` ngẫu nhiên từ **một** địa chỉ: danh sách còn một dòng, số dòng log có giới hạn (M1) |
| 26 | `heartbeat_fifo_without_address_ignored` (đi cùng K4) | Heartbeat qua kênh FIFO, và gói FIFO không kèm đường dẫn thì không vào danh sách (M7) |
| 27 | `fw2_version_text` (K3, trong `peer_msg_test.cpp`) | `FwVersion.h`: đổi version giữa số và chữ "1.2.3", chuỗi sai bị từ chối (chuyển từ kế hoạch test firmware, Y10) |

Các ca 10, 11, 14 fail trên code cũ hoặc không biên dịch được với code cũ. Dữ liệu mạng không tin cậy: ca 6, 11, 13, 14, 19, 22. Tên ca 21–24 lấy theo LLD.

**Ca cũ trong `tests/peer_monitor_test.cpp` (16 ca):**

| Xử lý | Ca |
|---|---|
| Viết lại theo luật mới (8) | `responder_answers_heartbeat`, `watched_peer_goes_online`, `peer_goes_offline_after_miss_limit`, `peer_comes_back_online`, `unwatch_stops_heartbeats`, `send_failure_counts_as_miss`, `shutdown_with_watched_peers_is_clean`, `wrong_reply_id_counts_as_miss_and_keeps_beating` |
| Xóa vì bỏ subscribe (3) | `no_duplicate_notifications_while_stable`, `two_subscribers_each_notified_once`, `unsubscribe_stops_notifications` |
| Xóa vì không còn bảng theo dõi và `noteReceived` (5) | `watch_twice_returns_same_ref`, `last_seen_updated_on_any_packet`, `unwatched_peer_not_tracked`, `orphan_heartbeat_stops_itself`, `dead_monitor_is_forgotten_and_watch_starts_new` |

Ca viết lại nào trùng với ca mới ở trên (ví dụ 5, 12) thì gộp, nên tổng số ca mới không cộng thêm 8. Các file test còn lại chỉ đổi chữ ký. Riêng `router_test.cpp` có ba ca đọc địa chỉ nguồn trong `onMessage`; chúng chuyển sang kiểm ở handler phía nhận request. `worker_tx_test.cpp`, `worker_ledger_test.cpp`, `worker_shutdown_test.cpp` có ca gọi `sendReply`, chuyển sang `reply`; `ledger_oom_main.cpp` phải soát lại vì sự kiện `Start` mang thêm nguồn gốc.

## 8. Rủi ro và cổng PO

| Cổng | Nội dung | Đề xuất |
|---|---|---|
| G2 (a) | Toàn bộ thay đổi kiến trúc ở mục 2 | Duyệt đề xuất này |
| G2 (b) | Đổi API không tương thích ngược (mục 6) | Duyệt cùng. App trong repo được sửa hết. [CẦN XÁC NHẬN: có app nào ngoài repo này đang dùng `libnemgmt.a` không?] |
| G4 | Xóa năm file ở mục 6 | Duyệt cùng |
| G5 | Bốn rủi ro bảo mật dưới đây (số 3 đến 6) | Tú và Dũng đề nghị chấp nhận trong đúng phạm vi hiện nay (chỉ nghe `127.0.0.1`, kho firmware chỉ ghi file), kèm hai điều kiện dừng bên dưới. [CẦN XÁC NHẬN: máy triển khai thật nghe trên địa chỉ nào, trong mạng nào?] |

**Rủi ro bảo mật.** Tú lập một bảng sáu rủi ro cho cả hai đề xuất (`docs/BAO-CAO-review-peermgmt-fw-v2-hld.md` mục 5). Số 1 (ai cũng nạp được firmware) và số 2 (giữ phiên firmware mãi) thuộc `docs/DE-XUAT-KT-fw-update-v2.md`. Bốn số còn lại thuộc `PeerMgmt`; giữ nguyên số để hai tài liệu khớp nhau. Gốc chung: heartbeat không có xác thực, `peer_id` không phải bí mật.

| # | Kịch bản và hậu quả | Hiện nay | Đang có gì chặn | Phải xử lý trước khi |
|---|---|---|---|---|
| 3 | Kẻ giả gửi heartbeat mang `peer_id` của client thật, hoặc giả được địa chỉ nguồn của client thật kèm `peer_id` khác. Dòng của client thật bị đổi hoặc bị thay, notify đi lạc tới heartbeat kế tiếp của client thật (khoảng 5 giây); gửi dày hơn thì kéo dài được. Hai kịch bản dễ hơn, không cần giả địa chỉ, ở dưới bảng | Thấp; Trung bình khi mở cổng | Notify chỉ mang trạng thái và version; client lỡ notify vẫn hỏi lại được. Có log cảnh báo | Mở cổng |
| 4 | Kẻ giả làm đầy danh sách 256, client thật mới vào không nhận được notify. Luật thay dòng khiến kẻ giả phải có 256 địa chỉ (IP, cổng) khác nhau, nhưng không chặn được; khoảng 17 gói mỗi giây là giữ được danh sách đầy. Danh sách phía client cũng có thể bị làm đầy; khi đó client không ghi được server và báo sai là offline. Trạng thái online chỉ để tham khảo, không dùng làm quyết định an toàn. Phải xử lý trước khi mở cổng ra ngoài `127.0.0.1` | Thấp | Bộ nhớ có giới hạn, dòng cũ không bị đẩy ra, có log cảnh báo | Mở cổng |
| 5 | Địa chỉ nguồn bị giả, server gửi reply hoặc notify tới một máy không liên quan | Thấp | Heartbeat reply bằng cỡ request. `getdeviceinfo` reply hiện khoảng 35 byte cho 14 byte, tức 2,5 lần. Với FIFO, `transport` chỉ ghi vào file đúng là FIFO | Mở cổng, hoặc thêm trường vào `getdeviceinfo` |
| 6 | Bên gửi request không kiểm reply đến từ đâu (F17, đã chấp nhận ở bước 3) | Thấp | Phải đoán đúng TID đang chờ | Mở cổng |

**Rủi ro số 3, hai kịch bản không cần giả địa chỉ nguồn** (Tú, review LLD; hệ quả của luật thay dòng Lang đã chốt, Tú và Dũng đề nghị giữ luật):

- **Xóa dần danh sách từ một socket.** Một chương trình bất kỳ trên máy, biết `peer_id` của các client, gửi lần lượt heartbeat mang id A rồi id B từ cùng một socket. Dòng A dời về địa chỉ của nó; tới gói sau, dòng B dời về đó và dòng A bị xóa. Cứ thế các client biến khỏi danh sách tới heartbeat kế tiếp của từng client (khoảng 5 giây). `peer_id` cấu hình kiểu 1001 thì dễ đoán.
- **Làm client tưởng server offline.** Heartbeat mang `peer_id` của server được gửi tới cổng của client: dòng của server dời sang địa chỉ khác, client in "offline" tới reply heartbeat kế tiếp. `peer_id` của server không cần đoán, vì server trả nó trong mọi heartbeat reply.

Mức: Thấp hiện nay, Trung bình khi mở cổng. **Danh sách peer không phải bằng chứng ai là ai**: chỉ dùng để biết gửi notify đi đâu và hiển thị online, không dùng để cấp quyền. Client lỡ notify vẫn hỏi lại được kết quả.

**Hai điều kiện dừng.** Gặp một trong hai thì phải đưa lại bảng này cho Lang trước khi làm:

1. **Mở cổng ra mạng**, tức nghe trên địa chỉ khác `127.0.0.1`.
2. **Dùng kho cài đặt firmware thật.** Khi đó danh tính của bên gửi mới có giá trị thật, mà `peer_id`, `requestPeer()` và `sameAddress` không phải là xác thực.

**Điều kiện riêng cho `getdeviceinfo` (P7):** reply được phép dài tới 2048 byte, nên nếu JSON lớn dần thì mức khuếch đại có thể tới khoảng 146 lần, cho mọi bên gửi. Phải xem lại quyết định 26 trước khi thêm trường vào JSON hoặc mở cổng.

"Chỉ nghe `127.0.0.1`" không có nghĩa là tin cậy hoàn toàn: mọi tài khoản trên cùng máy đều gửi được gói tới cổng này.

**Rủi ro khác:**

- Hai commit lớn là K5 (48 file) và K6 (55 file: 53 file đếm trong `docs/LLD-peermgmt-worker.md` mục 6, cộng `platform/messaging/PeerMessages.cpp` và `tests/peer_heartbeat_test.cpp` do K4 tạo). Giảm rủi ro bằng cách tách K5 (đổi hành vi) khỏi K6 (chỉ đổi kiểu), nên phần cần đọc kỹ nằm ở K5.
- Hai đầu cấu hình chu kỳ khác nhau quá 3 lần thì peer vào ra danh sách liên tục (P10). Chỉ có log.
- Hai client trùng `peer_id` thì server coi là một peer có địa chỉ đổi qua lại; notify chỉ tới một bên. Chỉ có log cảnh báo.
- Client có `peer_id` cấu hình sẵn khởi động lại giữa lúc truyền firmware thì server không biết; phiên cũ chờ hết 5 phút. Lang đã chấp nhận.

## 9. Ý kiến của Dũng

Thiết kế ở trên viết đúng theo các điểm đã chốt. D1 (cập nhật lại version) và D2 (cùng địa chỉ, `peer_id` mới) đã được Lang chốt ngày 28/12/2026, chuyển sang dòng 29 (dòng 31 thay một phần) và 30 ở mục 10. Còn hai điểm dưới đây; Dũng không đề nghị đổi gì, Tú cũng đồng ý.

| # | Điểm | Mức | Lý do | Đề xuất |
|---|---|---|---|---|
| D3 | Danh sách đầy thì không nhận peer mới | Thấp (loopback), TB nếu mở ra mạng | Kẻ giả giữ danh sách đầy là client thật mất notify | Giữ như đã chốt. Khi mở cổng ra ngoài thì thêm giới hạn số dòng cho mỗi địa chỉ IP |
| D4 | Bỏ `from` khỏi `onMessage` | Thấp | Command không còn cách tự kiểm nguồn của reply. Hiện không command nào làm việc này | Đồng ý bỏ. Nếu sau này xử lý F17 thì làm ở `TxLedger`, một chỗ cho mọi command |

Dũng đồng ý với các điểm còn lại, kể cả làm một lượt và `ctx.reply`.

## 10. Bảng quyết định của Lang

| # | Lang đã chốt | Ngày | Ở mục |
|---|---|---|---|
| 1 | Có module `PeerMgmt` gồm `LocalPeerMgmt` (thông tin của chính mình, nguồn cho `getdeviceinfo`) và `RemotePeerMgmt` (peer đầu xa, nguồn danh sách cho notify) | 26/12/2026 | 1.4, 5.4, 5.5 |
| 2 | Server nhớ bên gửi heartbeat; online khi heartbeat gần nhất còn trong 3 chu kỳ | 26/12/2026 | 5.5 |
| 3 | Notify kết quả apply gửi cho toàn bộ peer online | 26/12/2026 | 5.5; đề xuất firmware version 2 |
| 4 | `PeerMonitor` chuyển về `PeerMgmt` | 26/12/2026 | 6 |
| 5 | Lớp trừu tượng của peer có `peer_id` và `type`; `type` do loại transport quyết định | 26/12/2026 | 5.3 |
| 6 | Dùng lớp trừu tượng ngay từ đầu; mỗi transport một lớp cụ thể có hàm đặc thù (đặt địa chỉ, đặt port, lấy thông tin) | 26/12/2026 | 5.3 |
| 7 | Bỏ `CCCommand::Peer` | 26/12/2026 | 5.7, 6 |
| 8 | Đi theo TID; ở command không cần peer và địa chỉ | 26/12/2026 | 5.7 |
| 9 | Bản tin đến thì tạo command, đẩy vào worker, worker thực hiện rồi gửi ra luôn | 26/12/2026 | 1.5, 5.7 |
| 10 | `peer_id` gộp vai trò của `prs`: mỗi peer một giá trị, để phân biệt các client | 26/12/2026 | 5.5 |
| 11 | `peer_id` cấu hình trước; không cấu hình thì sinh ngẫu nhiên | 26/12/2026 | 5.10 |
| 12 | Heartbeat request mang `peer_id` của client, reply mang `peer_id` của server; client không cần biết giá trị của server | 26/12/2026 | 5.5, 5.8 |
| 13 | Client khởi động lại giữa lúc truyền firmware: chấp nhận chờ hết 5 phút, không thêm luật thay phiên cũ | 26/12/2026 | 8 |
| 14 | Một danh sách peer đầu xa; một thread chạy định kỳ 5 giây kiểm tra online hay offline; offline thì xóa khỏi danh sách | 26/12/2026 | 5.5, 5.6 |
| 15 | Bàn xong `PeerMgmt` rồi mới quay lại firmware version 2 | 26/12/2026 | 7 |
| 16 | Phía gửi heartbeat dùng chung danh sách và luật 3 chu kỳ; bỏ `missLimit` | 26/12/2026 | 5.5, 5.9 |
| 17 | Bỏ luồng subscribe, xóa luôn code | 26/12/2026 | 5.5, 6 |
| 18 | `LocalPeerMgmt` nạp một lần lúc khởi động bởi hàm load của `messaging`; `PeerMgmt` không phụ thuộc module firmware. Dòng 29 và 31 nới phần firmware version | 26/12/2026 | 5.4 |
| 19 | Cách chia việc giữa `message`, `messaging`, command và `PeerMgmt`; heartbeat vẫn trả lời ngay trên thread nhận; `MessageRouter` thôi gọi `noteReceived` | 26/12/2026 | 1.4 |
| 20 | Reply của `getdeviceinfo` là chuỗi JSON; bản đầu `{"fwVersion":"1.2.3"}` | 26/12/2026 | 5.8 |
| 21 | **Tạm đồng ý:** nguồn gốc của request nằm trong worker, dọn trong `stopCommand`; command trả lời bằng `ctx.reply(rsp)`; `CommandRef`, bảng command của worker và `TidTable` giữ nguyên. Lang có thể xem lại khi đọc bản này | 28/12/2026 | 5.7 |
| 22 | Làm một lượt (cách A): `PeerMgmt` và việc thay `CCCommand::Peer` ở toàn bộ code đi cùng nhau | 28/12/2026 | 7 |
| 23 | Bỏ firmware version 1, xóa ngay (đã xóa ở `a3c0382`) | 28/12/2026 | 1.3 |
| 24 | Tối đa 256 peer, cấu hình được; đầy thì không nhận peer mới, vẫn trả lời heartbeat, log có giới hạn tần suất | 28/12/2026 | 5.5 |
| 25 | Không có trường hợp heartbeat thiếu `peer_id`: hai đầu đều là code của mình; không cần tương thích bản cũ | 28/12/2026 | 5.8 |
| 26 | `getdeviceinfo` trả lời mọi bên gửi, không đòi có trong danh sách | 28/12/2026 | 5.8 |
| 27 | MsgID `0x1401`/`0x2401` giữ như bản nháp (chốt ghi ở bản nháp `DE-XUAT-KT-fw-update-v2.md`, mục 4.12 tại `ee87f52`) | 28/12/2026 | 5.8 |
| 28 | Làm luôn: viết HLD và LLD để các bên duyệt | 28/12/2026 | file này |
| 29 | Firmware version được cập nhật thoải mái khi phiên firmware đang Idle, vì sau này khởi động lại thì phiên cũng về Idle. `peer_id` vẫn nạp một lần (trước đây là ý kiến D1). **Phần lúc cập nhật đã được dòng 31 thay cùng ngày** | 28/12/2026 | 5.4 |
| 30 | Cùng địa chỉ mà `peer_id` mới thì thay dòng cũ (trước đây là ý kiến D2; Tú: P2) | 28/12/2026 | 5.5 |
| 31 | Phương án B: module firmware gọi `setFwVersion` sau khi apply thành công, ngay trước khi phiên đổi sang Idle. Lý do: về Idle trước thì client có thể còn đọc phải version cũ. Thay phần lúc cập nhật ở dòng 29 | 28/12/2026 | 5.4, 5.12 |

## 11. Các [GIẢ ĐỊNH] chờ Lang xác nhận

Cột "Nguồn" cho biết ai đặt; "Dũng sửa" là khác với giả định của Quân trong bản nháp.

| # | Giả định | Nguồn | Phương án khác |
|---|---|---|---|
| A1 | `peer_id` kiểu u32, khác 0; heartbeat sai độ dài hoặc `peer_id` bằng 0 thì bỏ gói, không trả lời | Quân | Kiểu u64 |
| A2 | Mục `[peer]`, bốn khóa và miền giá trị ở mục 5.10; chu kỳ mặc định 5 giây, hai đầu phải cấu hình bằng nhau; không có khóa bật tắt | Quân, Dũng thêm tên khóa | Gửi chu kỳ trong heartbeat |
| A3 | Danh sách tra theo `peer_id`; địa chỉ lấy theo heartbeat gần nhất (phần "mỗi địa chỉ một dòng" Lang đã chốt, dòng 30) | Quân | Tra theo địa chỉ |
| A4 | Trùng `peer_id` hoặc đổi địa chỉ: chỉ log cảnh báo. Dũng sửa: mọi lần đổi địa chỉ đều tính, không phân biệt "đổi qua lại liên tục", vì phân biệt thì phải lưu thêm lịch sử | Dũng sửa | Từ chối đổi địa chỉ khi dòng cũ còn hạn |
| A5 | `IPeer` đặt ở `platform/peermgmt`, không ở `platform/command` | Dũng sửa | Đặt ở `platform/command`, chấp nhận vòng phụ thuộc |
| A6 | `peermgmt` dùng thẳng các hàm đổi địa chỉ của `transport`, tách ra `PeerAddress.h` | Dũng chọn (bản nháp để mở) | `messaging` đổi địa chỉ, `peermgmt` chỉ giữ kết quả |
| A7 | Gói thường có `peer_id` bằng 0; cần thì hỏi `findByAddress` | Quân | Đưa `peer_id` vào header chung |
| A8 | Mỗi request trả lời tối đa một lần; reply phải đúng mã của request | Dũng | Cho trả lời nhiều lần |
| A9 | Giữ `timeoutMs`; nhịp heartbeat tính từ lúc gửi | Dũng | Giữ nhịp như hiện nay |
| A10 | Giá trị ban đầu của firmware version đọc từ khóa `[peer] fw_version`, module firmware ghi đè khi bật; không có giá trị nào thì trả `{}`. `setFwVersion` khi module chưa nạp thì bỏ qua | Dũng | Chưa làm `getdeviceinfo` cho tới version 2 |
| A11 | `HeartbeatCommand` dời sang `platform/command` | Dũng | Để ở `messaging` |
| A12 | Thread kiểm tra tạo qua `ThreadFactory`; đo bằng `steady_clock`; hỏi danh sách thì nhận bản sao | Quân | |
| A13 | Heartbeat qua FIFO theo đúng luật như UDP; `platform/node` không đụng tới | Quân | |
| A14 | Tên lớp, hàm, file trong tài liệu này; JSON sai thì command hỏi nhận kết quả "reply hỏng", khóa lạ thì bỏ qua | Quân, Dũng | |
| A15 | Thêm `ctx.sendNotify` trong đợt này; notify luôn mang TID 0 | Dũng; Quân chốt phần "trong đợt này" (P1) | Để firmware version 2 thêm |
| A16 | `IChannel::peerType()` là thuần ảo, mọi kênh phải tự khai | Lan đề nghị, Dũng chọn | Mặc định là UDP |

## 12. Review của Tú

### 12.1 Kết luận và cách xử lý

Tú review vòng 1 ngày 28/12/2026 trên bản `027dd34`; báo cáo đầy đủ ở `docs/BAO-CAO-review-peermgmt-fw-v2-hld.md`. Kết luận: **đạt sau khi sửa P1, P2, P3; không có phát hiện mức Cao.** Cột cuối do Dũng điền.

| Mã | Mức | Tóm tắt | Đã xử lý |
|---|---|---|---|
| P1 | TB | Hai đề xuất ghi trùng và lệch `setFwVersion`, `sendNotify`, `FwVersion.h` | Sửa: `PeerMgmt` là chủ (Quân chốt), mục 5.4, 5.12, 7 |
| P2 | TB | Chưa có luật cho một địa chỉ, hai `peer_id` | Sửa: Lang chốt, bảng luật đủ trường hợp ở mục 5.5, ca 22 |
| P3 | TB | Chu kỳ ngắn hơn hạn chờ thì heartbeat ngừng hẳn | Sửa: luật đặt timer ở mục 5.9, miền giá trị ở mục 5.10, ca 23 |
| P4 | Thấp | Load hỏng giữa chừng, handler còn lại gọi vào module chưa nạp | Sửa: mục 5.5, 5.10, ca 24; chi tiết ở LLD |
| P5 | Thấp | Đường dẫn FIFO thô làm bảng địa chỉ của `transport` phình không giới hạn | Sửa: mục 5.3; chi tiết ở LLD |
| P6 | Thấp | Thread nhận phân tích JSON của gói không ai hỏi | Sửa: mục 5.8; chi tiết ở LLD |
| P7 | Thấp, TB khi mở mạng | `getdeviceinfo` khuếch đại khi JSON lớn dần | Ghi tài liệu: thành điều kiện ở mục 8. Không đổi quyết định 26 của Lang |
| P8 | Thấp | `channel()`, `sendAddress()` công khai, chỉ dựa vào reviewer | Sửa: `protected`, thêm `sendable()`, mục 5.3 |
| P9 | Thấp | `ctx.reply` không kiểm mã trả lời | Sửa: mục 5.7, ca 15 |
| P10 | Thấp | Hai đầu đặt chu kỳ khác nhau | Ghi tài liệu: luật ở mục 5.10, rủi ro ở mục 8. Không thêm kiểm tra tự động, vì phải gửi chu kỳ trong heartbeat |
| P11 | Thấp | Không cần thread, chỉ cần lọc khi hỏi | Giữ thread (Lang chốt, dòng 14); nhận phần lọc dòng quá hạn khi hỏi, mục 5.5 |

### 12.2 Đề nghị từ LLD

Từ `docs/LLD-peermgmt-worker.md` mục 2.3 và 11, Dũng nhận cả mười:

| Mã | Nội dung | Ở mục |
|---|---|---|
| H1 | `IChannel::peerType()` và hàm dựng peer có từ K4 | 5.7, 7 |
| H2, H3 | `requestPeer()` và ca 17 ở K6 | 7, 7.1 |
| H4, H5 | Vân sửa test ở K5; Hưng sửa `HeartbeatCommand` ở K6 | 7 |
| H6 | Notify luôn mang TID 0 | 5.7 |
| H7 | Số file thật: K5 48, K6 53; sau review LLD (X3) K6 là 55 | 7, 8 |
| H8, H9 | Trùng P8, P9 | 5.3, 5.7 |
| H10 | Ca 21 `ctx_reply_after_peer_removed` | 7.1 |
| Mục 11.3 | `RemotePeerMgmt` không gọi được `sendAddress()` nữa: thêm hàm công khai cho biết peer có gửi tới được không. Dũng quyết: nhận, tên là `sendable()`, hai LLD theo tên này (X2); không thêm friend | 5.3 |

Các chỗ khác HLD nêu trong `docs/LLD-peermgmt-module.md` mục 2.3 cũng đã đưa vào đây. Hai điểm Dũng quyết khác bản LLD đó: `peerType()` là thuần ảo (mục 5.7), và thứ tự dừng theo mục 5.13.

### 12.3 Lượt review LLD

Tú review bốn LLD ngày 28/12/2026; báo cáo: `docs/BAO-CAO-review-peermgmt-fw-v2-lld.md`. Kết luận: **không có mức Cao**; hai LLD PeerMgmt đạt sau khi sửa các điểm Trung bình (M1, W1, X1, X2, X3). F1 của đề xuất firmware đã xử lý đủ. Các điểm chạm HLD này:

| Mã | Xử lý ở HLD |
|---|---|
| X1 | Không đổi: thứ tự dừng ở mục 5.13 là bản duy nhất, LLD trỏ tới |
| X2 | Không đổi: giữ tên `sendable()` |
| X3 | Sửa: K6 thêm hai file, thành 55 file (mục 7, 8) |
| X5, Y2 | Sửa theo chốt của Lang, dòng 31 (mục 5.4, 5.12) |
| Y1 | Sửa: giữ khóa `[peer] fw_version` làm giá trị ban đầu (mục 5.4, 5.10, 5.12) |
| M1, M7 | Sửa: thêm ca 25, 26, mở rộng ca 8 (mục 7.1) |
| S4 | Ghi giới hạn (mục 5.13) |
| Mục 3.4 của báo cáo | Ghi hai kịch bản vào rủi ro số 3 (mục 8) |

## 13. Quyết định của Lang (PO)

**Duyệt** (Lang, 28/12/2026, Q-013, QĐ-071): "1. duyệt. 2.Duyệt. 3. Chấp nhận rủi ro bảo mật nhé. 4. Xác nhận. 5. Theo giả định. 6. Trả lời khi có, không chặn code." Câu 1 là đề xuất này: duyệt kiến trúc PeerMgmt. Câu 3: Lang chấp nhận các rủi ro bảo mật ở mục 8 trong phạm vi chỉ nghe `127.0.0.1`; trước khi mở cổng ra mạng phải làm xác thực [điều kiện dừng do Quân đề xuất trong Q-013]. Câu 5: các [GIẢ ĐỊNH] ở mục 11 được dùng như đã chốt.
