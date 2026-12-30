# LLD: module `platform/peermgmt`, bản tin và phần `messaging` đi cùng

> Kiến trúc đã được Lang duyệt (Q-013, QĐ-071, 28/12/2026).

| Mục | Giá trị |
|---|---|
| Lịch sử | 1.4 (Lan, 28/12/2026): `startHeartbeat` (4.9) và command `getdeviceinfo` (4.10) theo code đã commit; gỡ câu "chưa có code". 1.3 (Lan, 28/12/2026): sửa cho khớp code sau review của Tú và Dũng, 28/12/2026. 1.2 (Lan, 28/12/2026): sửa theo `BAO-CAO-review-peermgmt-fw-v2-lld.md` mục 3 và 5 (M1–M8, X1, X2, X5, Y1, Y2, Y3, Y10, mục 3.4) |
| Phiên bản | 1.4. Theo HLD tại `3f86d50`. Bản 1.1 (Lan, 28/12/2026): các điểm Tú review HLD và Quân chốt (P1–P6, P8, P10, P11); hai điểm Lang chốt 28/12/2026 (luật thay dòng theo địa chỉ; `setFwVersion` gọi lại khi phiên firmware Idle); khớp `LLD-peermgmt-worker.md` mục 11.3 và `LLD-fw-update-v2-client.md` mục 7 |
| Mức | M4 |
| HLD | `docs/DE-XUAT-KT-peermgmt.md` mục 5.1–5.6, 5.8–5.11, mục 7 |
| Code nền | `main` tại `027dd34` |
| Nhánh thực hiện | `main` (không tách nhánh) |
| Commit của HLD thuộc LLD này | K1, K2, K3, K4, K7 |
| LLD đi cùng | `LLD-peermgmt-worker.md` (K5, K6: nguồn gốc request, `ctx.reply`, `ctx.sendNotify`, `onMessage` mới, `ISender`, đổi `CCCommand::Peer`); `LLD-fw-update-v2-server.md`, `LLD-fw-update-v2-client.md` (bên dùng module này) |
| Tương thích ngược | **Không.** Heartbeat đổi từ 14 sang 18 byte (hai đầu phải nâng cùng lúc); bỏ `PeerMonitor`, `PeerInfo`, `PeerState`, `PeerStatusMsg` và luồng subscribe |

## 1. Bối cảnh cần biết

Đọc từ code tại `027dd34`:

- `PeerMonitor` (`platform/messaging`) giữ bảng peer theo `(channel, addr)`. `Init()` đăng ký factory cho `0x1001`/`0x2001` và handler `answerHeartbeat` chạy trên thread nhận.
- `MessageRouter::onReceive` kiểm `len == 14 + Length`, gọi factory, `decode`, rồi `PeerMonitor::noteReceived`, rồi ghép reply theo TID hoặc gọi handler. `decode` trả số âm thì tăng `droppedBadMessage` và bỏ gói **trước khi** tra TID.
- `MessageRouter` **không có hàm gỡ handler**; chỉ `Reset()` xóa hết.
- `HeartbeatCommand::beat` trả về mà không đặt lại timer khi còn một nhịp đang chờ (`HeartbeatCommand.cpp:43-44`); timer chỉ được đặt trong `finish`.
- Mẫu "nạp chức năng": `PerformanceFeature.*` (cờ đã nạp, `try`/`catch`, đăng ký handler sau khi module đã chạy, gỡ phần đã làm khi hỏng), `PerformanceIni.*`, `PerfMessages.*`.
- Mẫu "module có thread riêng": `PerformanceMgmt.cpp` (`ThreadFactory::createThread(STD_THREAD, ...)`, ngủ trên `ICondition::waitUntil`, `join` ngoài khóa).
- Mẫu "command gửi định kỳ": `PerfPollCommand::poll` (đặt timer trước, gửi sau).
- `CCLog::LogRateLimit` không thread-safe: gọi `allow()` trong khóa, in log ngoài khóa.
- `platform/Makefile` gom mọi object vào **một** thư mục `OBJ_DIR`, nên tên file `.cpp` giữa các module không được trùng.
- `udpAddress` nằm trong `UdpEndpoint.cpp`; `fifoAddress`, `fifoPath` trong `FifoEndpoint.cpp`. `fifoAddress` lấy khóa bảng đường dẫn và đăng ký đường dẫn lạ **không có trần**; trần 4096 chỉ áp cho đường dẫn học từ khung nhận được (quá trần thì địa chỉ 0).
- Parser của nlohmann 3.10.5 coi byte `0` là hết dữ liệu, nên `{}\0rác` vẫn phân tích được.

## 2. Phạm vi

### 2.1 Trong phạm vi

`transport/PeerAddress.h`; `IPeer`, `UdpPeer`, `FifoPeer`; `LocalPeerMgmt` (gồm `setFwVersion`), `RemotePeerMgmt`, `PeerMgmt`; bản tin heartbeat mới và `getdeviceinfo`, `PeerMsgIds.h`, `FwVersion.h`; `HeartbeatCommand`, `GetDeviceInfoCommand`, `GetDeviceInfoResponderCommand`; `PeerMessages`, `PeerFeature`, `PeerIni`; phần thêm vào `MessageRouter` để tạo đối tượng peer; xóa `PeerMonitor`; `server`, `client`, `m2m`; test của các phần trên.

**P1:** module `PeerMgmt` là chủ của `LocalPeerMgmt::setFwVersion`, `Context::sendNotify` và `platform/message/FwVersion.h`. Cả ba làm trong lượt PeerMgmt; LLD firmware chỉ dùng. `sendNotify` được thiết kế trong `LLD-peermgmt-worker.md`.

### 2.2 Ngoài phạm vi

| Việc | Ở đâu |
|---|---|
| Nguồn gốc request trong worker, `createFromRequest`, `ctx.reply`, `ctx.requestPeer`, `ctx.sendNotify` | `LLD-peermgmt-worker.md` |
| `ISender::send`, `Context::sendRequest`, `MessageRouter::send`/`udpPeer`/`fifoPeer`/`RequestHandler`/`registerCommand` đổi kiểu; bỏ `from` của `onMessage`; xóa `struct Peer` (K5, K6) | `LLD-peermgmt-worker.md` |
| Firmware version 2 | hai LLD `fw-update-v2` |
| Cập nhật `ARCHITECTURE.md`, `DESIGN-worker-event.md` (K8) | Dũng |

### 2.3 Chỗ khác HLD / đề nghị sửa HLD

| # | HLD viết | LLD làm | Nguồn, lý do |
|---|---|---|---|
| H1 | 5.5: danh sách chỉ tra theo `peer_id`; D2 để mở | Mỗi địa chỉ tối đa một dòng: luật ở mục 4.5 | **P2/D2, Lang chốt** 28/12/2026 |
| H2 | 5.3: `FifoPeer` giữ đường dẫn, có `setPath`; địa chỉ tính từ trường | `FifoPeer` chỉ dựng từ địa chỉ `transport` đã cấp (`setAddress(u64)`), đường dẫn chỉ để in log | **P5**: đường dẫn thô từ gói không được đi vào `fifoAddress()` vì hàm đó không có trần |
| H3 | 5.3: so địa chỉ bằng `sameAddress` | Trả `false` khi một bên không gửi tới được (kể cả so với chính nó) | **P5** |
| H4 | 5.3: `channel()`, `sendAddress()` công khai | `protected`, `MessageRouter` là friend; thêm `sendable()` công khai | **P8**: trình biên dịch chặn thay cho reviewer |
| H5 | 5.6: handler chạy dở vẫn được `heartbeatSeen` sau `Stop` | Sau `Stop` trả `Ignored`, handler không trả lời. Dữ liệu vẫn chỉ xóa ở bước unload | **P4** |
| H6 | 5.8: reply JSON hỏng thì bỏ gói ở `message` | `decode` chỉ kiểm độ dài và chép chuỗi; command hỏi phân tích trên thread worker, JSON hỏng thì `BadReply` | **P6**: không phân tích JSON trên thread nhận |
| H7 | 5.5: `listOnline` còn trả peer vừa hết hạn tối đa 5 giây | `listOnline`, `find`, `findByAddress` lọc dòng quá hạn; dòng quá hạn mà có heartbeat lại thì tính là vào mới | **P11** |
| H8 | 5.10: không có ràng buộc giữa chu kỳ và hạn chờ | Chu kỳ phải lớn hơn hạn chờ reply 2000 ms: `heartbeat_period_s` 3..3600, `loadPeerMgmt` từ chối chu kỳ ≤ 2000 ms | **P3** |
| H9 | A2: chu kỳ cấu hình ở phía nhận | **Hai đầu phải cấu hình cùng `heartbeat_period_s`.** Phía gửi chậm hơn 3 lần phía nhận thì peer vào ra danh sách liên tục; không có kiểm tra nào phát hiện | **P10** |
| H10 | 5.4 (dòng 31 mục 10): gọi sau apply, ngay trước khi về Idle. Đã khớp HLD | Gọi lại được: module firmware gọi sau khi apply thành công, **ngay trước** khi phiên đổi sang Idle. `peer_id` vẫn nạp một lần | **D1, Lang chốt** 28/12/2026 (phương án B) |
| H11 | 5.7: `fifoPeer` trả null khi đường dẫn rỗng | Gói nhận từ FIFO không có địa chỉ vẫn được giao với một `FifoPeer` không gửi tới được; `from` của gói nhận không bao giờ null | Giữ hành vi hiện nay: request vẫn chạy, chỉ gửi reply thất bại |
| H12 | 5.9: `stopHeartbeat(ref)` | Trả `bool`: `false` khi không giao được để app thử lại | Không còn cơ chế command mồ côi tự dừng |
| H13 | K4: chỗ nối đổi qua lại một dòng; không nói commit nào thêm loại peer vào `IChannel` | K4: `IChannel::peerType()` thuần ảo, `makePeer`, một hàm nối `MessageRouter::peerOf(const CCCommand::Peer&)`; `HeartbeatCommand` giữ cả `PeerPtr` lẫn `Peer`. K6 bỏ hàm nối và `Peer` | Khớp LLD worker H1; do P8, và `command` không được include `messaging` |
| H14 | 5.10: bốn khóa, không có `enabled` | Theo HLD; `loadPeerMgmt` chỉ trả `kOn` hoặc `kFailed` | Đề nghị Dũng ghi rõ: không tắt `PeerMgmt` bằng ini được |
| H15 | Mục 7: `asan`, `tsan` sau K2, K5, K6 | Đề nghị thêm sau **K4** | K4 đưa thread nhận và worker vào cùng gọi danh sách |

## 3. Ràng buộc

| # | Ràng buộc | Kiểm bằng |
|---|---|---|
| C1 | `peermgmt/IPeer.h` chỉ include thư viện chuẩn (khai báo trước `CCMessaging::MessageRouter`, không include) | đọc file |
| C2 | `peermgmt` chỉ include `transport/PeerAddress.h`, và chỉ trong `UdpPeer.cpp`, `FifoPeer.cpp`; không include `message`, `messaging`, `command`, `worker` | `grep -rnE '#include "\.\./(message\|messaging\|command\|worker\|transport)/' platform/peermgmt` chỉ ra hai dòng `PeerAddress.h` |
| C3 | `transport` không include `peermgmt`; `worker` chỉ include `IPeer.h`; `command` không include `messaging` | `grep -rn 'peermgmt' platform/transport platform/worker`; `grep -rn 'messaging/' platform/command` |
| C4 | Chỉ `MessageRouter` gọi được `channel()`, `sendAddress()` | trình biên dịch (`protected` + friend) |
| C5 | Khóa của `RemotePeerMgmt`, `LocalPeerMgmt` là khóa lá: trong khóa không `LogPrint`, không gọi `transport` hay module khác (vì vậy `sameAddress`, `sendable` chỉ so số có sẵn trong đối tượng), không tạo hay hủy đối tượng peer | review |
| C6 | Đối tượng `IPeer` đã đưa vào `PeerPtr` không bị sửa | `shared_ptr<const IPeer>`, không `const_cast` |
| C7 | Dữ liệu từ mạng: kiểm độ dài trước khi đọc; JSON không ném exception, kiểm kiểu trước khi lấy giá trị, không phân tích trên thread nhận | ca 11, 19 |
| C8 | Thread, lock, condition chỉ qua `IThread`/`ILock`/`ICondition`; thời gian đo bằng `steady_clock` | review |
| C9 | `json.hpp` chỉ được include trong `GetDeviceInfoReply.cpp` | `grep -rn 'json.hpp' platform/message platform/command platform/messaging platform/peermgmt` |
| C10 | Không sửa `thirdparty/`, không thêm thư viện; file mới LF; file cũ giữ kiểu xuống dòng | `git diff` |

## 4. Thiết kế chi tiết

### 4.1 Layer và lớp

| Layer | Làm | Không làm |
|---|---|---|
| `transport` | Đổi địa chỉ: `udpAddress`, `udpSplitAddress`, `fifoAddress`, `fifoPath` | Không biết peer, bản tin |
| `peermgmt` | Đối tượng peer; thông tin của mình; danh sách peer online, luật danh sách, giới hạn, thread kiểm tra | Không giải mã bản tin, không mở socket, không đọc file, không sinh số ngẫu nhiên, không biết heartbeat được gửi thế nào |
| `message` | Định dạng và kiểm độ dài bản tin; hàm phân tích JSON của reply; chuỗi version | Không biết danh sách peer, không tự chạy phân tích JSON khi `decode` |
| `command` | Gửi heartbeat định kỳ; hỏi (và phân tích reply) và trả lời `getdeviceinfo` | Không giữ danh sách, không thấy địa chỉ, không quyết online/offline |
| `messaging` định tuyến | Tạo `UdpPeer`/`FifoPeer`; trả lời heartbeat trên thread nhận và báo `RemotePeerMgmt` | Không giữ danh sách, không áp luật |
| `messaging` lắp ráp | Đọc ini, kiểm cấu hình, sinh `peer_id`, nạp, đăng ký, dừng, gỡ | Không giữ trạng thái nghiệp vụ (chỉ cờ "đã nạp") |

```mermaid
classDiagram
  class IPeer {
    <<abstract>>
    +peerId() u32
    +type() PeerType
    +info() string
    +sendable() bool
    +sameAddress(other) bool
    +withPeerId(id) PeerPtr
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
  class MessageRouter {
    <<messaging, friend>>
    -makePeer(type, channel, addr) PeerPtr
    +peerOf(peer) PeerPtr (K4, K6 xóa)
  }
  class PeerMgmt {
    +Init(config) bool
    +Stop()
    +Reset()
  }
  class LocalPeerMgmt {
    +load(info) bool
    +setFwVersion(v)
    +peerId() u32
    +info() LocalPeerInfo
  }
  class RemotePeerMgmt {
    +heartbeatSeen(id, from) SeenResult
    +listOnline() vector
    +find(id) optional
    +findByAddress(peer) optional
    -expire()
  }
  class HeartbeatCommand
  class GetDeviceInfoCommand
  class GetDeviceInfoResponderCommand
  class PeerFeature {
    <<messaging>>
    +loadPeerMgmt(cfg) LoadResult
    +stopPeerMgmt()
    +unloadPeerMgmt()
  }
  IPeer <|-- UdpPeer
  IPeer <|-- FifoPeer
  MessageRouter ..> IPeer
  RemotePeerMgmt o-- IPeer
  PeerMgmt --> RemotePeerMgmt
  PeerMgmt --> LocalPeerMgmt
  PeerFeature --> PeerMgmt
  PeerFeature --> LocalPeerMgmt
  HeartbeatCommand --> RemotePeerMgmt
  HeartbeatCommand --> LocalPeerMgmt
  GetDeviceInfoResponderCommand --> LocalPeerMgmt
  GetDeviceInfoCommand ..> IPeer
```

### 4.2 Luồng heartbeat

```mermaid
sequenceDiagram
  participant HC as Client: HeartbeatCommand (worker)
  participant CRX as Client: thread nhận
  participant SRX as Server: thread nhận, answerHeartbeat
  participant SR as Server: RemotePeerMgmt
  participant ST as Server: thread kiểm tra
  participant CR as Client: RemotePeerMgmt
  Note over HC: onStart hoặc onTimeout: đặt timer intervalMs TRƯỚC
  HC->>SRX: 0x1001, TID t, peer_id client (hạn chờ timeoutMs)
  SRX->>SRX: kiểm 18 byte, peer_id khác 0, tạo UdpPeer
  SRX->>SR: heartbeatSeen(peer_id client, peer)
  Note over SR: khóa lá: cập nhật, thay, thêm, đầy hoặc bỏ qua
  SRX-->>CRX: 0x2001, TID t, peer_id server (không gửi nếu Ignored)
  CRX->>HC: onMessage (worker ghép theo TID)
  HC->>CR: heartbeatSeen(peer_id server, mTo)
  loop 5 giây một lần
    ST->>SR: expire(): xóa dòng quá 3 chu kỳ
  end
```

Thread nhận không tạo command cho heartbeat: **không có "command trả lời heartbeat"** (HLD 1.4).

### 4.3 Địa chỉ và đối tượng peer (K1)

`platform/transport/PeerAddress.h` (mới). Khai báo địa chỉ chuyển khỏi `IEndpoint.h`; `IEndpoint.h` `#include "PeerAddress.h"`.

```cpp
#ifndef PEER_ADDRESS_H_CCPLATFORM
#define PEER_ADDRESS_H_CCPLATFORM
#include <stdint.h>
#include <string>

namespace CCTransport {
	// UDP address: (IPv4 in network order << 16) | port in host order. 0 if ip is not IPv4.
	uint64_t udpAddress(const std::string& ip, uint16_t port);
	// Reverse of udpAddress. false (outputs unchanged): addr has bits above 48 or inet_ntop fails.
	bool udpSplitAddress(uint64_t addr, std::string& ip, uint16_t& port);
	uint64_t fifoAddress(const std::string& path);     // 0 for an empty path
	std::string fifoPath(uint64_t addr);               // "" if unknown
}
#endif
```

`udpSplitAddress` viết trong `UdpEndpoint.cpp`, cạnh `udpAddress`.

`platform/peermgmt/IPeer.h`:

```cpp
#ifndef IPEER_H_CCPLATFORM
#define IPEER_H_CCPLATFORM
#include <stdint.h>
#include <memory>
#include <string>

namespace CCMessaging { class MessageRouter; }      // friend only, no include

namespace CCPeer {
	enum class PeerType : uint8_t { Udp, Fifo };
	class IPeer;
	using PeerPtr = std::shared_ptr<const IPeer>;      // never changed after it is shared

	class IPeer {
		public:
			virtual ~IPeer() = default;
			uint32_t peerId() const { return mPeerId; }     // 0 = unknown
			virtual PeerType    type() const = 0;
			virtual std::string info() const = 0;           // for logs; no control characters
			bool sendable() const { return sendAddress() != 0; }
			// Same type, channel and address, and both sendable(). peerId is not compared. No lock.
			// Compares stored numbers only: never calls into transport.
			virtual bool        sameAddress(const IPeer& other) const = 0;
			virtual PeerPtr     withPeerId(uint32_t id) const = 0;   // a copy that carries the id
		protected:
			explicit IPeer(uint32_t channel) : mChannel(channel) {}
			IPeer(const IPeer&) = default;
			IPeer& operator=(const IPeer&) = delete;
			void setPeerId(uint32_t id) { mPeerId = id; }
			// For MessageRouter only. 0 = cannot be sent to. Takes no lock.
			uint32_t channel() const { return mChannel; }
			virtual uint64_t sendAddress() const = 0;
		private:
			friend class CCMessaging::MessageRouter;
			uint32_t mChannel;
			uint32_t mPeerId = 0;
	};
}
#endif
```

`UdpPeer.h`, `FifoPeer.h`:

```cpp
class UdpPeer : public IPeer {
	public:
		explicit UdpPeer(uint32_t channel);             // address "0.0.0.0", port 0: not sendable
		// Only while the object is being built. false (unchanged): ip is not IPv4.
		// Stores the canonical text (inet_pton then inet_ntop). "0.0.0.0" is valid.
		[[nodiscard]] bool setAddress(const std::string& ip);   // false too: ip has a NUL byte
		void setPort(uint16_t port);
		const std::string& address() const;
		uint16_t port() const;
		PeerType type() const override;                 // Udp
		std::string info() const override;              // "udp 127.0.0.1:3399 channel 1"
		bool sameAddress(const IPeer& other) const override;
		PeerPtr withPeerId(uint32_t id) const override;
	protected:
		uint64_t sendAddress() const override;          // mAddr
	private:
		std::string mIp = "0.0.0.0";
		uint16_t    mPort = 0;
		uint64_t    mAddr = 0;      // udpAddress(mIp, mPort), 0 while mPort is 0; recomputed by both setters
};

class FifoPeer : public IPeer {
	public:
		explicit FifoPeer(uint32_t channel);            // no address: not sendable
		// Only while the object is being built. addr: issued by transport (receive callback or
		// fifoAddress of a configured path). false (unchanged): 0 or unknown address.
		[[nodiscard]] bool setAddress(uint64_t addr);
		const std::string& path() const;                // for logs
		PeerType type() const override;                 // Fifo
		std::string info() const override;              // "fifo /tmp/x channel 2"
		bool sameAddress(const IPeer& other) const override;
		PeerPtr withPeerId(uint32_t id) const override;
	protected:
		uint64_t sendAddress() const override;          // mAddr
	private:
		uint64_t    mAddr = 0;
		std::string mPath;                              // fifoPath(mAddr)
};
```

- **`UdpPeer` với địa chỉ u64:** mọi địa chỉ tới 48 bit đi vòng nguyên vẹn (`udpSplitAddress` rồi `setAddress`/`setPort`), kể cả IP `0.0.0.0`: các địa chỉ nhỏ `1`, `0x1111` của kênh giả thành `0.0.0.0:<port>` và `sendable()`.
- **Cổng 0:** luật nằm ở `UdpPeer`. Cổng 0 thì địa chỉ gửi bằng 0 (không `sendable()`), nhưng IP vẫn được giữ cho `info()`.
- `setAddress` từ chối chuỗi có byte NUL (`inet_pton` sẽ chỉ đọc phần đầu).
- Giá trị `type()` `Udp`, `Fifo` chỉ dành cho `UdpPeer`, `FifoPeer` và lớp con của chúng: `sameAddress` dựa vào đó để `static_cast`. Địa chỉ quá 48 bit giữ 0.0.0.0:0.
- **P5:** `FifoPeer` không có hàm nào nhận đường dẫn. Đường dẫn cấu hình sẵn thì `MessageRouter::fifoPeer(channel, path)` gọi `fifoAddress(path)` rồi `setAddress` (K6). Gói nhận được thì dùng thẳng địa chỉ của callback; `peermgmt` và `messaging` không bao giờ đưa đường dẫn lấy từ gói vào `fifoAddress`.
- `sameAddress`: kiểm `other.type() == type()`, rồi `static_cast` sang lớp cụ thể, rồi mới so `mChannel`, `mAddr` và `mAddr != 0` (M2: `channel()`, `sendAddress()` là `protected` nên không gọi được qua `const IPeer&`). `UdpPeer` tính sẵn `mAddr` lúc dựng (M3), nên `sameAddress` không gọi `inet_pton` trong khóa danh sách.
- `info()` của FIFO thay mọi byte `< 0x20` và `>= 0x7F` bằng `?`.
- `withPeerId`: `auto copy = std::make_shared<UdpPeer>(*this); copy->setPeerId(id); return copy;`

| Ai | Được gọi |
|---|---|
| `MessageRouter` | dựng, `setAddress`/`setPort`, `channel`, `sendAddress` |
| `RemotePeerMgmt` | `withPeerId`, `sameAddress`, `sendable`, `peerId`, `info` |
| `command`, app, module nghiệp vụ | `peerId`, `type`, `info`, `sendable`, `sameAddress` |
| `worker` | không gọi hàm nào, chỉ giữ `PeerPtr` |

**Sở hữu:** `shared_ptr` dùng chung. Thread nhận tạo; worker giữ trong nguồn gốc của command (LLD worker); danh sách giữ một bản; command chủ động gửi giữ `PeerPtr mTo`. Xóa khỏi danh sách không làm hỏng bản đang được cầm.

**Build K1:** `platform/peermgmt/Makefile` chép nguyên `platform/performancemgmt/Makefile` (tên thư viện lấy từ tên thư mục). `platform/Makefile`: thêm `peermgmt` vào `SUBDIRS` (giữ CRLF). `tests/Makefile`: thêm `peermgmt` vào `PLATFORM_DIRS`.

### 4.4 `LocalPeerMgmt` (K2)

```cpp
namespace CCPeer {
	struct LocalPeerInfo {
		uint32_t peerId = 0;           // != 0 once loaded
		uint32_t fwVersion = 0;        // layout of FwVersion.h; 0 = unknown
	};
	class LocalPeerMgmt {
		public:
			static bool          load(LocalPeerInfo info);
			static void          setFwVersion(uint32_t version);
			static uint32_t      peerId();
			static LocalPeerInfo info();
		private:
			friend class PeerMgmt;
			static void reset();       // back to "not loaded"
	};
}
```

| Hàm | Trả về | Thread | Khóa |
|---|---|---|---|
| `load` | `false` (không đổi gì) nếu `peerId == 0` hoặc đã nạp | `main`, trong `loadPeerMgmt` | khóa riêng |
| `setFwVersion` | không; chưa nạp thì log WARN và bỏ qua [GIẢ ĐỊNH] | mọi thread; gọi lại được nhiều lần (**Lang chốt**) | khóa riêng, log ngoài khóa |
| `peerId` | 0 khi chưa nạp | mọi thread | khóa riêng |
| `info` | bản sao; chưa nạp thì toàn 0 | mọi thread | khóa riêng |
| `reset` | không | `main`, qua `PeerMgmt::Reset` | khóa riêng |

Trạng thái: `struct { unique_ptr<ILock> lock; LocalPeerInfo info; }` cấp bằng `new` trong hàm tĩnh, không bao giờ hủy.

`LocalPeerMgmt` **không biết trạng thái phiên firmware**: nó chỉ nhận giá trị, có khóa; `info()` gọi sau đó thấy giá trị mới ngay. Thời điểm gọi là luật của module firmware (**Lang chốt** 28/12/2026, phương án B): sau khi apply thành công, gọi `setFwVersion` **ngay trước** khi phiên đổi sang Idle (LLD server), nên ai thấy phiên `Idle` thì đã thấy version mới. `peer_id` vẫn nạp một lần lúc khởi động.

### 4.5 `RemotePeerMgmt` và `PeerMgmt` (K2)

```cpp
namespace CCPeer {
	struct PeerMgmtConfig {
		uint32_t periodMs = 5000;      // one heartbeat period, for the 3-period rule. 1..3600000
		uint32_t checkMs  = 5000;      // period of the checking thread. 1..3600000; not in the ini file
		size_t   maxPeers = 256;       // 1..4096
	};
	struct RemotePeer {
		PeerPtr peer;                  // carries peer_id and the current address
		std::chrono::steady_clock::time_point lastHeartbeat;
		std::chrono::steady_clock::time_point joinedAt;
	};
	enum class SeenResult : uint8_t { Added, Refreshed, AddressChanged, Full, Ignored };

	class RemotePeerMgmt {
		public:
			static SeenResult heartbeatSeen(uint32_t peerId, const PeerPtr& from);
			static std::vector<RemotePeer>   listOnline();                    // ascending peer_id
			static std::optional<RemotePeer> find(uint32_t peerId);
			static std::optional<RemotePeer> findByAddress(const IPeer& peer);
		private:
			friend class PeerMgmt;
			static bool start(const PeerMgmtConfig& cfg);
			static void stop();
			static void reset();
	};

	class PeerMgmt {
		public:
			// Life cycle: main thread only.
			static bool Init(const PeerMgmtConfig& cfg);   // false (reason logged): bad value, already
			                                               // initialised, no thread
			static void Stop();                            // idempotent; wakes and joins the thread
			static void Reset();                           // Stop, drop the list and LocalPeerMgmt
	};
}
```

`PeerMgmtConfig` khai báo trong `RemotePeerMgmt.h`; `PeerMgmt.h` include file đó. `Init` hỏng giữa chừng thì xóa mọi dòng đã vào danh sách. Sau `Stop`, `Init` bị từ chối tới khi `Reset`. Bộ giới hạn tần suất log không được đặt lại khi `Reset`.

Module nhận chu kỳ nhỏ (test dùng); ràng buộc chu kỳ lớn hơn hạn chờ reply nằm ở hàm load (mục 4.13).

| Hàm | Thread gọi | Khóa | Ghi chú |
|---|---|---|---|
| `heartbeatSeen` | thread nhận, worker | khóa lá | `Ignored`: `peerId == 0`, `from` null hoặc không `sendable()`, module chưa `Init`, đã `Stop` hoặc đã `Reset` (P4). Có thể ném `bad_alloc`, **kể cả sau khi danh sách đã đổi** (lúc dựng dòng log) |
| `listOnline`, `find`, `findByAddress` | mọi thread | khóa lá | Trả bản sao, **không gồm dòng quá hạn** (P11). Sau `Stop` vẫn đọc được. Chưa `Init` thì rỗng. `listOnline` cấp phát nên có thể ném |
| `expire` (nội bộ) | thread kiểm tra | khóa lá | log ngoài khóa |
| `Init`, `Stop`, `Reset` | `main` | khóa lá cho cờ; `join` ngoài khóa | |

`findByAddress(peer)` trả **tối đa một dòng** (mỗi địa chỉ chỉ có một dòng, luật dưới): dòng còn hạn có `sameAddress(peer)`; `nullopt` nếu không có, hoặc `peer` không gửi tới được. Nó không dùng `peer.peerId()`.

**Quá hạn:** `now - lastHeartbeat > 3 * periodMs` (tính 64 bit). Một hàm nội bộ `expired(row, now)` dùng chung cho `expire`, ba hàm đọc và `heartbeatSeen`. Thread kiểm tra chỉ còn việc giải phóng chỗ và log.

**Cấu trúc dữ liệu** (không bao giờ hủy):

```cpp
struct State {
	std::unique_ptr<CCLock::ILock>      lock;
	std::unique_ptr<CCLock::ICondition> cond;       // wakes the thread on stop
	std::map<uint32_t, RemotePeer>      rows;       // key: peer_id            (lock)
	PeerMgmtConfig                      cfg;        //                         (lock)
	bool                                inited = false;   //                   (lock)
	bool                                stopping = false; //                   (lock)
	CCLog::LogRateLimit                 fullLimit;        //                   (lock)
	CCLog::LogRateLimit                 changedLimit;     // moves and replaced rows (lock)
	CCLog::LogRateLimit                 joinedLimit;      //                   (lock)
	std::unique_ptr<CCThread::IThread>  checker;    // main thread only
};
```

**Luật danh sách (P2/D2, Lang chốt).** Bất biến: không có hai dòng cùng `peer_id`, không có hai dòng cùng địa chỉ. Với heartbeat (id A, địa chỉ X):

| Tình huống | Việc làm | Trả về |
|---|---|---|
| Có dòng A, địa chỉ X, còn hạn | cập nhật thời điểm; **không cấp phát** | `Refreshed` |
| Có dòng A, địa chỉ khác; X không thuộc dòng nào | cập nhật dòng A với địa chỉ X | `AddressChanged` |
| Có dòng A, địa chỉ khác; X đang thuộc dòng B | cập nhật dòng A, **xóa dòng B** | `AddressChanged` |
| Không có dòng A; X đang thuộc dòng B | thay dòng B bằng dòng A (không tính vào giới hạn) | `Added` |
| Không có dòng A, X trống, còn chỗ | thêm dòng | `Added` |
| Không có dòng A, X trống, đã đủ `maxPeers` | không nhận | `Full` |
| Có dòng A nhưng quá hạn | như trên, `joinedAt` đặt lại | `Added` |

**`heartbeatSeen`:**

```
if peerId == 0 || !from || !from->sendable()   -> Ignored
{ lock                                                  // hold 1: the common case
    if !inited || stopping                     -> Ignored
    it = rows.find(peerId)
    if it != end && !expired(it) && it->peer->sameAddress(*from):
        it->lastHeartbeat = now                -> Refreshed
}
tagged = from->withPeerId(peerId)                       // allocation, outside the lock
oldA = null, oldB = null                                // destroyed after the lock
{ lock                                                  // hold 2: the whole rule, read again
    if !inited || stopping                     -> Ignored
    now = steady_clock::now()
    a = rows.find(peerId)
    if a != end && !expired(a) && a->peer->sameAddress(*from):   // another thread was first
        a->lastHeartbeat = now                 -> Refreshed
    b = the row, other than a, with peer->sameAddress(*from)     // at most one
    if a == end && b == end && rows.size() >= cfg.maxPeers:
        logFull = fullLimit.allow(now, dropped) -> Full
    if a == end: rows.emplace(peerId, {tagged, now, now}); r = Added
    else:        if expired(a): a->joinedAt = now; r = Added
                 else: r = AddressChanged
                 oldA = move(a->peer); a->peer = tagged; a->lastHeartbeat = now
    replaced = (b != end)
    if replaced: oldB = move(b->peer); rows.erase(b)    // after the insert, so a throw loses nothing
    if r == AddressChanged || replaced: logChange = changedLimit.allow(now, dropped)
    else if r == Added:                 logJoin   = joinedLimit.allow(now, dropped)
}
log outside the lock:
  logJoin    -> INFO "PeerMgmt: peer %u joined, %s (%llu more not logged)"
  logChange, r == AddressChanged
             -> WARN "PeerMgmt: peer %u now at %s (was %s), removed peer %u (%llu more not logged)"
                (the "removed peer" part only when replaced)
  logChange, r == Added
             -> WARN "PeerMgmt: peer %u at %s replaced peer %u (%llu more not logged)"
  logFull    -> WARN "PeerMgmt: peer list is full (%zu), peer %u refused (%llu more not logged)"
```

**Log bị chặn theo tần suất (M1, HLD 5.5).** Một dòng bị thay thì chỉ ghi WARN có giới hạn, không ghi "joined"; "joined" có bộ giới hạn riêng. Nhờ vậy một máy gửi `peer_id` ngẫu nhiên từ một địa chỉ, hay đảo `peer_id` giữa hai địa chỉ, không sinh một dòng log mỗi gói trên thread nhận. Đổi lại, nhiều peer vào cùng lúc trong 5 giây chỉ có một dòng "joined" và số dòng bị bỏ được cộng ở dòng kế.

Tìm `b` là duyệt tuần tự (tối đa 4096 dòng), chỉ chạy khi peer mới hoặc đổi địa chỉ, hoặc khi danh sách đầy bị gửi dồn id mới. `sameAddress` không lấy khóa nên gọi được trong khóa. Dòng quá hạn chưa bị xóa vẫn chiếm chỗ tới lượt kiểm kế tiếp.

**Trạng thái của một dòng** (không lưu trạng thái `Offline`):

```mermaid
stateDiagram-v2
  [*] --> Online : heartbeat, peer_id mới, còn chỗ
  Online --> Online : heartbeat, cập nhật thời điểm và địa chỉ
  Online --> QuaHan : quá 3 chu kỳ (ẩn với listOnline, find)
  QuaHan --> Online : heartbeat lại (tính là vào mới)
  QuaHan --> [*] : thread kiểm tra xóa
  Online --> [*] : địa chỉ bị peer_id khác chiếm, hoặc Reset
```

**Thread kiểm tra:**

```
start():  validate cfg; { lock: if inited -> false }
          checker = ThreadFactory::createThread(STD_THREAD, checkerMain, &state, nullptr, 0)
          if !checker -> log, false
          { lock: cfg = c; stopping = false; inited = true }
          checker->start()          // on throw: drop all rows, inited = false, checker.reset(), false
loop:     { lock: deadline = now + checkMs
              while !stopping && now < deadline: cond->waitUntil(*lock, deadline)
              if stopping: return }
          try { expire(); } catch (...) { LogPrint(WARN_LOG, ...); }
stop():   { lock: stopping = true; cond->notifyAll() }
          if checker: checker->join(); checker.reset()        // outside the lock
reset():  stop(); tmp; { lock: tmp.swap(rows); inited = false }   // tmp destroyed outside the lock
```

`expire` chép dòng quá hạn vào một `vector` rồi mới `erase`, log `INFO "PeerMgmt: peer %u left, %s"` sau khi nhả khóa. `PeerMgmt::Init` gọi `start`; `Stop` gọi `stop`; `Reset` gọi `reset` rồi `LocalPeerMgmt::reset`.

**Khóa và thread:**

| Dữ liệu | Ai chạm | Bảo vệ |
|---|---|---|
| `rows`, `cfg`, cờ, bộ giới hạn log | thread nhận, worker, thread kiểm tra, `main` | một khóa lá |
| `checker` | `main` | không cần |
| `LocalPeerInfo` | hàm load, firmware, mọi thread đọc | khóa lá riêng |
| `IPeer` đã chia sẻ | mọi thread đọc | không đổi |

Hai khóa không bao giờ được giữ cùng lúc. Thread kiểm tra không chạm command, worker, transport.

### 4.6 Định dạng trên dây

Mọi số nguyên big-endian. Header 14 byte giữ nguyên: `MsgID` (0–1), `Length` (2–3, số byte VALUE), `TID` (4–11), `SEQ` (12–13, = 0).

**Heartbeat `0x1001`, 18 byte; heartbeat reply `0x2001`, 18 byte:**

| Offset | Dài | Trường | Giá trị |
|---|---|---|---|
| 0 | 2 | MsgID | `10 01` hoặc `20 01` |
| 2 | 2 | Length | `00 04` |
| 4 | 8 | TID | reply chép TID của request |
| 12 | 2 | SEQ | `00 00` |
| 14 | 4 | peer_id | của bên gửi gói này, 1..4294967295 |

Ví dụ request, `peer_id` = 0x0A0B0C0D, TID = 0x0000000100000002:
`10 01 00 04 00 00 00 01 00 00 00 02 00 00 0A 0B 0C 0D`

**`getdeviceinfo` `0x1401`, 14 byte:** `14 01 00 00 <TID 8> 00 00`. Có VALUE thì bỏ.

**`getdeviceinfo` reply `0x2401`, 16..2048 byte:**

| Offset | Dài | Trường | Giá trị |
|---|---|---|---|
| 0 | 2 | MsgID | `24 01` |
| 2 | 2 | Length | n, 2..2034 |
| 4 | 8 | TID | của request |
| 12 | 2 | SEQ | `00 00` |
| 14 | n | JSON | một object UTF-8, không byte 0. `{"fwVersion":"1.2.3"}` hoặc `{}` |

Ví dụ version 1.2.3: Length = `00 15` (21 byte), tổng 35 byte.

**Kiểm ở thread nhận** (`decode` trả -1, router tăng `droppedBadMessage`, không trả lời, không chạm danh sách; bên chờ reply thì hết hạn):

| Bản tin | Bỏ khi |
|---|---|
| Heartbeat, reply | `len != 18`; `Length != 4`; MsgID khác MsgID của đối tượng; `peer_id == 0` |
| `getdeviceinfo` | `len != 14`; `Length != 0`; MsgID sai |
| `getdeviceinfo` reply | `len < 16` hoặc `len > 2048`; `len != 14 + Length`; MsgID sai |

**Kiểm ở command hỏi, trên worker** (P6; `parseBody` trả `false` thì kết quả `BadReply`): có byte 0 trong VALUE; JSON hỏng (gồm UTF-8 hỏng); không phải object. Object hợp lệ mà thiếu `fwVersion`, không phải chuỗi, hoặc không đúng `major.minor.patch` thì `fwVersion = 0` (không biết) và vẫn là `Ok`. Khóa lạ bỏ qua; khóa trùng lấy khóa sau.

### 4.7 Lớp bản tin heartbeat (K4)

```cpp
#define MSG_HEARTBEAT_ID        0x1001
#define MSG_HEARTBEAT_REPLY_ID  0x2001
// MSG_PEER_STATUS_TYPE is removed.

namespace CCMessage {
	class HeartbeatMsg : public IIPBaseMessage {
		public:
			explicit HeartbeatMsg(uint16_t id = MSG_HEARTBEAT_ID, uint32_t peerId = 0);
			uint32_t peerId() const;
			// 18, or -1: len != 18, wrong id or Length, peer_id 0. A failed decode leaves peerId() 0.
			int decode(uint8_t buf[], uint16_t len) override;
			// 18, or -1 (nothing written): len < 18 or peerId() == 0.
			int encode(uint8_t buf[], uint16_t len) const override;
		private:
			uint32_t mPeerId = 0;
	};
}
```

Dùng `getU16`/`getU32`/`putU32` của `DeviceMsgCodec.h`, `wireValueLength` của `IMessage.h`; theo khuôn `PerfGetReply::decode`.

### 4.8 `getdeviceinfo` và `FwVersion.h` (K3)

`PeerMsgIds.h`:

```cpp
// from 29/12/2026 the id macros are defined in IMessage.h
#define MSG_GET_DEVICE_INFO_ID        (MSG_BASE_REQ_MSK   | 0x0401)   // 0x1401
#define MSG_GET_DEVICE_INFO_REPLY_ID  (MSG_BASE_REPLY_MSK | 0x0401)   // 0x2401
```

`FwVersion.h` (chủ: PeerMgmt, P1; LLD firmware chỉ dùng): đưa lại nội dung tại `a3c0382^`, **bỏ** `#include "FwMsgIds.h"` (file đã xóa) và khai báo ngay trong file. File tự đứng được: chỉ include `<stddef.h>`, `<stdint.h>`, `<string>`; chứa đủ `fwVersion`, `parseFwVersion`, `formatFwVersion`:

```cpp
namespace CCMessage {
	constexpr uint32_t fwVersion(uint8_t major, uint8_t minor, uint16_t patch) {
		return (static_cast<uint32_t>(major) << 24) | (static_cast<uint32_t>(minor) << 16) | patch;
	}
	// "major.minor.patch", digits only, major/minor <= 255, patch <= 65535. false: out unchanged.
	inline bool parseFwVersion(const std::string& text, uint32_t& out);
	inline std::string formatFwVersion(uint32_t ver);
}
```

`0.0.0` trùng giá trị "không biết" (0): coi như không biết.

```cpp
class GetDeviceInfoRequest : public IIPBaseMessage {
	public:
		GetDeviceInfoRequest();                              // MsgID 0x1401
		int decode(uint8_t buf[], uint16_t len) override;    // 14 or -1
};                                                           // base encode() is used

class GetDeviceInfoReply : public IIPBaseMessage {
	public:
		static constexpr uint16_t kMaxSize = 2048;           // header + VALUE; public for a static_assert
		GetDeviceInfoReply();                                // MsgID 0x2401
		void setFwVersion(uint32_t version);                 // builds body()
		// parseBody(), 0 when the version is not known or the body is bad. Parses JSON:
		// call it on a worker, never on a receive thread.
		uint32_t fwVersion() const;
		const std::string& body() const;                     // the raw VALUE: untrusted, do not log as is
		// Parses body(); call it on a worker, never on a receive thread.
		// false: not a JSON object. true with fwVersion 0: the version is not known.
		bool parseBody(uint32_t& fwVersion) const;
		int decode(uint8_t buf[], uint16_t len) override;    // length checks, copies the VALUE
		int encode(uint8_t buf[], uint16_t len) const override;   // -1: len too small
	private:
		std::string mBody = "{}";
};
```

- `body()` là dữ liệu từ mạng, không tin cậy: không in thẳng ra log. `decode` và `encode` kiểm `buf` null (trả -1).
- `kMaxSize` công khai để `PeerMessages.cpp` `static_assert` nó không vượt `MessageRouter::kMaxMsgSize`.
- `setFwVersion`: ghép chuỗi trực tiếp, `"{}"` khi 0, ngược lại `"{\"fwVersion\":\"" + formatFwVersion(v) + "\"}"`. `encode` chép header rồi `mBody`; router đặt `Length`, `SEQ`.
- `parseBody` (chỉ file này `#include "../json/json.hpp"`):

```
fwVersion = 0
if mBody contains a 0 byte -> false
json j = json::parse(mBody, nullptr, false)
if j.is_discarded() || !j.is_object() -> false
it = j.find("fwVersion")
if it != end && it->is_string(): parseFwVersion(it->get_ref<const std::string&>(), fwVersion)
return true
```

Parser và hàm hủy của nlohmann 3.10.5 không đệ quy theo độ sâu, nên JSON lồng tới hết 2034 byte không tràn stack (ca 19 kiểm).

### 4.9 `HeartbeatCommand` (K4, dời sang `platform/command`)

```cpp
namespace CCCommand {
	constexpr uint64_t kHeartbeatReplyTimeoutMs = 2000;
	struct HeartbeatOptions {
		uint64_t intervalMs = 5000;                      // from one send to the next; 0: default
		uint64_t timeoutMs  = kHeartbeatReplyTimeoutMs;  // 0: default; may exceed intervalMs
	};
	class StopHeartbeat : public CCMessage::IMessage {};

	// The first beat is sent at once (in onStart), then every intervalMs.
	// Invalid ref: to is null or !to->sendable(), PeerMgmt is not loaded
	// (LocalPeerMgmt::peerId() == 0), or the command cannot be created. Two calls give two commands.
	CommandRef startHeartbeat(CCPeer::PeerPtr to, HeartbeatOptions opt = {});
	// false: invalid ref or the stop message could not be queued (call again).
	// The row of the peer stays until it expires.
	bool stopHeartbeat(CommandRef ref);

	class HeartbeatCommand : public ICommand {
		public:
			HeartbeatCommand(CCPeer::PeerPtr to, HeartbeatOptions opt);
			int onStart       (CCWorker::Context& ctx, const CCMessage::IMessage* initial) override;
			int onMessage     (CCWorker::Context& ctx, const CCMessage::IMessage& msg) override;
			int onTimeout     (CCWorker::Context& ctx, uint64_t timerId) override;
			int onReplyTimeout(CCWorker::Context& ctx, uint64_t tid) override;
		private:
			int beat(CCWorker::Context& ctx);
			const CCPeer::PeerPtr mTo;
			HeartbeatOptions      mOpt;
	};
}
```

Command có một timer luôn được đặt. Không giữ `mPending`: worker chỉ giao reply cho request đang chờ, mỗi TID một lần. **Không cắt `timeoutMs` theo `intervalMs`** (M4): gọi trực tiếp với chu kỳ ngắn hơn hạn chờ thì có vài request cùng chờ, nhịp vẫn chạy. Ràng buộc chu kỳ lớn hơn 2 giây chỉ kiểm ở `loadPeerMgmt`.

**Giới hạn (M5):** `startTimer` hỏng một lần (hết bộ nhớ), hoặc Event `Start` của command bị rơi vì hàng đợi đầy, thì heartbeat dừng hẳn tới khi khởi động lại tiến trình. Không thêm cơ chế tự chạy lại.

| Sự kiện | Việc | Trả về |
|---|---|---|
| `onStart`, `onTimeout` | `beat` | theo `beat` |
| `onMessage(StopHeartbeat)` | | `CMD_STOP` |
| `onMessage(HeartbeatMsg)` có MsgID `0x2001` | `RemotePeerMgmt::heartbeatSeen(rsp.peerId(), mTo)` trong `try`/`catch` | `CMD_CONTINUE` |
| `onMessage` khác | bỏ qua | `CMD_CONTINUE` |
| `onReplyTimeout` | không làm gì (**phải override**, mặc định là `CMD_STOP`) | `CMD_CONTINUE` |

`beat` (**P3: đặt timer nhịp kế trước mọi nhánh thoát**):

```
timer = ctx.startTimer(mOpt.intervalMs)        // before anything that can leave; try/catch
if timer == 0: log ERROR; return CMD_STOP      // the only way to end without StopHeartbeat/Shutdown
try: ctx.sendRequest(make_unique<HeartbeatMsg>(MSG_HEARTBEAT_ID, LocalPeerMgmt::peerId()),
                     mTo, mOpt.timeoutMs)      // result ignored: the next beat tries again
catch: log ERROR
return CMD_CONTINUE
```

Không để exception thoát ra khỏi callback (exception nghĩa là `CMD_STOP`). Địa chỉ ghi vào danh sách là `mTo`, không phải nguồn của gói reply (HLD 5.5).

**Sau K4 `HeartbeatCommand` giữ cả hai** (worker chưa đổi, H13): `PeerPtr mTo` chỉ để ghi vào danh sách, `CCCommand::Peer mWire` chỉ để `sendRequest`. Chữ ký K4:

```cpp
CommandRef startHeartbeat(CCPeer::PeerPtr to, const CCCommand::Peer& wire, HeartbeatOptions opt = {});
HeartbeatCommand(CCPeer::PeerPtr to, const CCCommand::Peer& wire, HeartbeatOptions opt);
int onMessage(CCWorker::Context&, const CCMessage::IMessage&, const CCCommand::Peer& from);   // from unused
```

Nơi gọi đã có `Peer` sẵn (từ `udpPeer`) và lấy `to = MessageRouter::peerOf(wire)`, nên không cần chiều đổi `PeerPtr` → `Peer`. K6 bỏ `wire`, `mWire`, `from`; chữ ký còn lại đúng như khối khai báo ở trên.

### 4.10 Command `getdeviceinfo` (K7, sau K5 và K6)

```cpp
namespace CCCommand {
	enum class DeviceInfoResult : uint8_t { Ok, Timeout, SendFailed, BadReply };
	struct DeviceInfo { uint32_t fwVersion = 0; };      // 0: the peer does not know or did not say

	// One question, one answer, then CMD_STOP. The callback runs on the worker: short, never blocks.
	class GetDeviceInfoCommand : public ICommand {
		public:
			using ResultCallback = std::function<void(DeviceInfoResult, const DeviceInfo&)>;
			GetDeviceInfoCommand(CCPeer::PeerPtr to, ResultCallback onResult, uint64_t timeoutMs = 2000);
			int onStart       (CCWorker::Context& ctx, const CCMessage::IMessage* initial) override;
			int onMessage     (CCWorker::Context& ctx, const CCMessage::IMessage& msg) override;
			int onTimeout     (CCWorker::Context& ctx, uint64_t timerId) override;
			int onReplyTimeout(CCWorker::Context& ctx, uint64_t tid) override;
	};

	// Server side: registerCommand<GetDeviceInfoResponderCommand>(MSG_GET_DEVICE_INFO_ID).
	class GetDeviceInfoResponderCommand : public ICommand {
		public:
			GetDeviceInfoResponderCommand() = default;
			int onStart  (CCWorker::Context& ctx, const CCMessage::IMessage* initial) override;
			int onMessage(CCWorker::Context& ctx, const CCMessage::IMessage& msg) override;
			int onTimeout(CCWorker::Context& ctx, uint64_t timerId) override;
	};
}
```

| Command | Sự kiện | Việc |
|---|---|---|
| hỏi | `onStart` | `sendRequest(GetDeviceInfoRequest, mTo, timeout)` trong `try`/`catch`; trả 0 (gồm `to` null) hoặc ném thì `ResultCallback(SendFailed)`, `CMD_STOP` |
| hỏi | `onMessage` | là `GetDeviceInfoReply` và `parseBody` được thì `ResultCallback(Ok)`, ngược lại `ResultCallback(BadReply)`; `CMD_STOP` |
| hỏi | `onReplyTimeout` | `ResultCallback(Timeout)`, `CMD_STOP` |
| trả lời | `onStart` | `initial` là `GetDeviceInfoRequest` và module đã nạp (`LocalPeerMgmt::info().peerId != 0`) thì `rsp->setFwVersion(fwVersion); ctx.reply(std::move(rsp))`, gửi không được thì WARN giới hạn tần suất; module chưa nạp (`peerId == 0`) thì **im lặng**, như heartbeat; `CMD_STOP` |

`parseBody` và `ResultCallback` nằm trong `try`/`catch`; `ResultCallback` rỗng thì bỏ qua. `onShutdown` không gọi `ResultCallback`. `ResultCallback` cũng không chạy khi không dựng được command (`create` hỏng, hoặc hệ thống dừng trước lúc command bắt đầu). Bên hỏi chưa đăng ký bản tin reply thì router chỉ giải mã header, kết quả là `BadReply`. Trả lời **mọi bên gửi**, không tra danh sách.

### 4.11 `messaging`: tạo đối tượng peer (K4)

`MessageRouter.h`:

```cpp
class IChannel {
	public:
		virtual ~IChannel() = default;
		virtual int sendBytes(const uint8_t* buf, int len, uint64_t addr) = 0;
		// Which IPeer class the router builds for a sender on this channel.
		virtual CCPeer::PeerType peerType() const = 0;
};
// MessageRouter. The K4 bridge, public until K6 removes it: the IPeer of a CCCommand::Peer.
// Null if the channel is unknown. (Removed by K6.)
static CCPeer::PeerPtr peerOf(const CCCommand::Peer& peer);
```

- `peerType()` là thuần ảo ngay từ K4 (Dũng chốt): mặc định ngầm sẽ dựng sai lớp cho một kênh FIFO tự viết. Bảy kênh giả trong test thêm một dòng `override { return CCPeer::PeerType::Udp; }`: `router_test.cpp` 3, `router_exception_test.cpp` 1, `worker_shutdown_test.cpp` 1, `perf_poll_test.cpp` 1, và kênh giả trong `peer_heartbeat_test.cpp` mới (thay `FakeLink` của file bị xóa).
- `EndpointChannel::peerType()` suy từ `IEndpoint::kind()` (`"udp"`, `"fifo"`). `openEndpoint` kiểm kind trước khi đăng ký kênh: kind lạ thì log ERROR, trả 0.
- `State::channels` giữ `{ shared_ptr<IChannel>, PeerType }`; `addChannel` gọi `peerType()` một lần, ngoài khóa.
- `makePeer` là hàm nội bộ của `MessageRouter.cpp`, nơi duy nhất dựng đối tượng peer từ địa chỉ:

```
PeerPtr makePeer(PeerType type, uint32_t channel, uint64_t addr)
  Udp:  p = UdpPeer(channel); if udpSplitAddress(addr, ip, port): p->setAddress(ip); p->setPort(port)
  Fifo: p = FifoPeer(channel); p->setAddress(addr)      // 0 or unknown: stays not sendable (H11)
```

`makePeer` không trả null. Gói UDP có cổng nguồn 0 cho ra một peer không gửi được (luật ở `UdpPeer`, mục 4.3).

- `peerOf`: tra `PeerType` của `peer.channel` trong khóa router, nhả khóa, rồi `makePeer(type, peer.channel, peer.addr)`. Đây là **chỗ nối duy nhất** `Peer` → `PeerPtr` của K4; K6 xóa hàm này.
- `onReceive`: xóa `#include "PeerMonitor.h"` và lời gọi `noteReceived`. Không tạo đối tượng peer cho reply.

Cho LLD worker (K6): `onReceive` chép `PeerType` trong khối khóa đầu rồi gọi `makePeer` cho request và notify, **ngoài khóa và chỉ khi có handler**; `MessageRouter::send(const IPeer&, ...)` dùng `channel()`, `sendAddress()` (friend); `udpPeer` trả null khi IP sai; `fifoPeer` gọi `fifoAddress(path)` rồi `FifoPeer::setAddress`, trả null khi đường dẫn rỗng. Không có `FifoPeer::setPath`.

### 4.12 `PeerMessages` (K4, K7 thêm)

```cpp
namespace CCMessaging {
	// Factories of heartbeat, getdeviceinfo and their replies. After MessageRouter::Init. Idempotent.
	void registerPeerMessages();
	// registerPeerMessages(), (+ K7: the getdeviceinfo responder), then the heartbeat handler last.
	// false: something was not registered.
	bool registerPeerResponders();
}
```

`answerHeartbeat`, trong namespace ẩn của `PeerMessages.cpp`, chạy trên thread nhận:

```
req = dynamic_cast<const HeartbeatMsg*>(msg); if !req -> return
self = LocalPeerMgmt::peerId();              if self == 0 -> return   // never reply with peer_id 0
peer = MessageRouter::peerOf(from)                                    // K6: the handler receives PeerPtr
if !peer || !peer->sendable() -> return                              // nothing can be sent back
if RemotePeerMgmt::heartbeatSeen(req->peerId(), peer) == Ignored -> return   // P4; Full still answers
rsp = HeartbeatMsg(MSG_HEARTBEAT_REPLY_ID, self); rsp.setTID(req->getTID())
MessageRouter::send(from, rsp)
```

Từ K6 handler nhận sẵn `PeerPtr` và gửi bằng `MessageRouter::send(*peer, rsp)`. `bad_alloc` trên thread nhận (ví dụ từ `heartbeatSeen`) do function try block của `MessageRouter::onReceive` bắt: gói bị bỏ, đếm và log.

`PeerMessages.cpp` có `static_assert` rằng cỡ gói reply `getdeviceinfo` (`kMaxSize`) không vượt trần `MessageRouter::kMaxMsgSize`.

Cả hai phía đều đăng ký handler này. K3 chỉ thêm lớp bản tin; từ K4 `loadPeerMgmt` (qua `registerPeerResponders` → `registerPeerMessages`) đăng ký factory của **cả** `getdeviceinfo` và reply của nó, ở cả client lẫn server.

### 4.13 Cấu hình, load, stop, unload (K4)

```ini
[peer]
peer_id = 1001
; must be the same on both ends
heartbeat_period_s = 5
max_peers = 256
; initial value; loadFirmware overrides it when the firmware feature is on
fw_version = 1.0.0
```

| Khóa | Miền giá trị | Vắng mặt | Sai |
|---|---|---|---|
| `peer_id` | số thập phân 1..4294967295 | ngẫu nhiên mỗi lần khởi động | cả mục bị từ chối |
| `heartbeat_period_s` | 3..3600 (lớn hơn hạn chờ reply 2 giây, P3); **hai đầu phải bằng nhau** (P10) | 5 | như trên |
| `max_peers` | 1..4096 | 256 | như trên |
| `fw_version` | `major.minor.patch`, major/minor 0..255, patch 0..65535 | 0 (không biết) | như trên |

`fw_version` được **giữ lại** sau khi có firmware version 2 (Y1): nó là giá trị ban đầu của `LocalPeerMgmt`; `loadFirmware` ghi đè bằng `setFwVersion` khi chức năng firmware bật. Firmware tắt (ví dụ thiếu `dir`) thì `getdeviceinfo` vẫn trả giá trị này.

`PeerIni.h`:

```cpp
namespace CCMessaging {
	// Section [peer]. An absent section or key keeps the value; an unknown key is ignored with a
	// warning. false (reason logged, cfg unchanged): the file cannot be read or a value is invalid.
	// Never throws.
	bool readPeerIni(const std::string& path, PeerConfig& cfg);
}
```

Viết theo `PerformanceIni.cpp`: gán vào bản sao, chỉ chép ra khi cả mục đúng. `peer_id` **không** dùng `CCIni::parseCount` với giới hạn 4294967295 (trên máy `size_t` 32 bit phép nhân tràn trước khi so); viết `parseU32` riêng trong `PeerIni.cpp`, tính bằng `uint64_t`. `fw_version` dùng `parseFwVersion`. Hai khóa số còn lại dùng `parseCount`, chu kỳ kiểm thêm `>= 3`.

`PeerFeature.h`:

```cpp
namespace CCMessaging {
	struct PeerConfig {
		uint32_t peerId = 0;                   // 0: random
		uint32_t fwVersion = 0;                // 0: unknown
		CCPeer::PeerMgmtConfig module;
	};
	// Main thread only. After WorkerManagement::Init and MessageRouter::Init, before opening an
	// endpoint. Never throws. kOn or kFailed (reason logged; this call left nothing running).
	// A second load is kFailed and leaves the first one running.
	LoadResult loadPeerMgmt(PeerConfig cfg);
	void stopPeerMgmt();      // after MessageRouter::Stop(), before WorkerManagement::Shutdown()
	void unloadPeerMgmt();    // after MessageRouter::Close()
}
```

`loadPeerMgmt`, khuôn `loadPerformance`: **nạp module trước, đăng ký handler sau cùng** vì router không gỡ được handler (P4).

```
if gPeerLoaded: log; return kFailed
if cfg.module.periodMs <= kHeartbeatReplyTimeoutMs: log; return kFailed      // P3
if LocalPeerMgmt::peerId() != 0: log; return kFailed       // enabled by someone else: leave it alone
initialisedHere = false
try:
    id = cfg.peerId, else up to 8 calls of CCWorker::secureRandom32() until != 0, else fail
    if !PeerMgmt::Init(cfg.module) -> fail          // fails too if the module is already on
    initialisedHere = true
    if !LocalPeerMgmt::load({id, cfg.fwVersion}) -> fail
    if !registerPeerResponders() -> fail            // last
    gPeerLoaded = true
    log INFO "PeerMgmt: on, peer_id %u, period %u ms, at most %zu peers"
    return kOn
catch: log
if initialisedHere: PeerMgmt::Reset()   // never turns off what this call did not turn on (M6)
return kFailed
```

`stopPeerMgmt`: nếu `gPeerLoaded` thì `PeerMgmt::Stop()`. `unloadPeerMgmt`: nếu `gPeerLoaded` thì `PeerMgmt::Reset()`, hạ cờ. Đăng ký ở router còn tới `MessageRouter::Reset`; handler thấy module đã gỡ thì không trả lời. Load hỏng thì tiến trình chạy tiếp, không có heartbeat và `getdeviceinfo`.

### 4.14 Thứ tự khởi động và dừng

Thứ tự khởi động và dừng của cả tiến trình: **HLD `DE-XUAT-KT-peermgmt.md` mục 5.13** (một bản duy nhất; X1, Y3). Thứ tự dừng ba chức năng là `stopPerformance` → `stopFirmware` → `stopPeerMgmt`; app không có chức năng nào thì bỏ bước đó.

Phần của PeerMgmt:

- `loadPeerMgmt` sau `MessageRouter::Init`, trước `loadFirmware` và trước khi mở cổng; `startHeartbeat` sau khi mở cổng.
- `stopPeerMgmt` join thread kiểm tra; từ đó `heartbeatSeen` trả `Ignored`, danh sách vẫn đọc được (`onShutdown` vẫn `ctx.reply`, `sendNotify` được).
- `unloadPeerMgmt` sau `MessageRouter::Close`, sau `unloadPerformance` và `unloadFirmware`; xóa danh sách và `LocalPeerInfo`.

### 4.15 Xóa và sửa app

**Xóa trong K4** (cổng G4, duyệt cùng đề xuất): `platform/messaging/PeerMonitor.h`, `.cpp`; `platform/messaging/HeartbeatCommand.h`, `.cpp` (dời); `tests/peer_monitor_test.cpp`. Không còn `PeerStatusMsg`, `subscribe`, `MSG_PEER_STATUS_TYPE`, `noteReceived`. Thư mục build cũ link lỗi thì chạy `make -C tests clean` một lần.

| App | K4 | K7 |
|---|---|---|
| `server/server.cpp` | Bỏ `PeerMonitor::Init`. `readPeerIni` cạnh `readPerformanceIni`; sau `MessageRouter::Init` gọi `loadPeerMgmt` (file ini sai thì coi là `kFailed`), in qua `reportOff("peer management", r)`, thành công in `[server] peer management: ON`. `stopAll` theo thứ tự ở HLD 5.13 | Không đổi mã (responder đi trong `registerPeerResponders`) |
| `client/client.cpp` | `loadPeerMgmt` (giữ `periodMs` trước khi chuyển `cfg` đi); `server = MessageRouter::peerOf(to)`; `startHeartbeat(server, to, {periodMs})`. Heartbeat hỏng chỉ log, **không thoát** (khác hiện nay). Vòng chính in `[client] server is online/offline` theo `RemotePeerMgmt::findByAddress(*server).has_value()`, lúc đầu là `offline`; `PeerMgmt` tắt thì không in. Đường thoát thêm `stopPeerMgmt`, `unloadPeerMgmt` | Mỗi lần chuyển sang online tạo một `GetDeviceInfoCommand(server, ...)`, in `[client] server fwVersion 1.2.3`, `unknown`, hoặc lý do lỗi |
| `m2m/client.cpp` | Xóa `PeerStatusLogger` và `PeerMonitor`. `loadPeerMgmt` (đọc `argv[1]` nếu có), `startHeartbeat`, in online/offline như `client`; thêm `stop`/`unload` | Không đổi |
| `server/server.ini` | thêm `[peer]`, `fw_version = 1.0.0` | |
| `client/client.ini` | thêm `[peer]`, `peer_id` để trong comment | |

Trong K6, app bỏ `peerOf` và tham số `wire`, dùng thẳng `to` (kiểu `PeerPtr`).

## 5. Kế hoạch test

Số `#` là số ca của HLD mục 7.1; `+` là ca chưa có số trong HLD. Các ca 2, 14–17 thuộc `LLD-peermgmt-worker.md`. Cổng UDP lấy qua `testPort()`. Mọi ca chạm module bắt đầu và kết thúc bằng `PeerMgmt::Reset()`. Chờ một việc xảy ra thì dùng `waitUntil`. Mỗi peer giả dùng **một địa chỉ riêng** (nếu không, luật danh sách sẽ thay dòng).

Các ca đếm dòng log chỉ đòi **cận trên** (không đòi số dòng tối thiểu).

Một tiến trình test chỉ có **một** `PeerMgmt`, nên "hai phía" được thử bằng socket thô hoặc channel giả đóng vai đầu kia; hai tiến trình thật do `app-run` kiểm.

### 5.1 Ca mới

| # | Tên ca (file) | Commit | Kiểm gì |
|---|---|---|---|
| 1 | `peer_addresses_round_trip` (`peer_address_test.cpp`) | K1 | `udpAddress`/`udpSplitAddress`; `setAddress("999.1.1.1")` false, không đổi; cùng địa chỉ khác kênh không `sameAddress`; `setAddress("0.0.0.0")` được, địa chỉ `1` và `0x1111` đi vòng nguyên; peer không gửi được thì `sendable()` và `sameAddress` false; `FifoPeer::setAddress(0)` và địa chỉ lạ false; `withPeerId` giữ địa chỉ; `info()` không có ký tự điều khiển. `sendAddress` đọc qua lớp con trong test (`using UdpPeer::sendAddress;`) |
| 3 | `peer_first_heartbeat_adds_online` (`peer_mgmt_test.cpp`) | K2 | `Added`, lần hai `Refreshed` và **cùng đối tượng** `PeerPtr`; `find`, `findByAddress` ra dòng mang `peer_id`; id 0, `from` null, không gửi được, chưa `Init` đều `Ignored` |
| 4 | `peer_same_id_new_address_updates_row` | K2 | `AddressChanged`; một dòng, địa chỉ mới; bản sao cũ giữ địa chỉ cũ; `joinedAt` không đổi |
| 22 | `peer_same_address_new_id_replaces_row` | K2 | Hai `peer_id` cùng địa chỉ: còn một dòng mang id sau, `find` id trước rỗng, thay được cả khi danh sách đầy; heartbeat (id A, địa chỉ của B) cập nhật A và xóa B |
| 5 | `peer_expires_after_three_periods` | K2 | `periodMs` 300, `checkMs` 60000: còn ngay sau heartbeat; `waitUntil` `listOnline` rỗng dù thread chưa chạy; `find`, `findByAddress` rỗng; heartbeat lại là `Added`, `joinedAt` mới |
| 6 | `peer_list_full_refuses_new_keeps_old` | K2 | `maxPeers` 2: peer thứ ba `Full`; hai dòng cũ `Refreshed`; sau khi hết hạn và thread xóa thì nhận lại |
| 7 | `peer_mgmt_stop_wakes_thread` | K2 | `checkMs` 60000: `Stop` trả về dưới 2 giây, gọi hai lần được; sau `Stop` `heartbeatSeen` là `Ignored`, `listOnline` vẫn đọc được; `Reset` xóa; `Init` lại được; `Init` hai lần thì lần hai false |
| 8 | `peer_list_concurrent_access` | K2 | 4 thread `heartbeatSeen` (id và địa chỉ đụng nhau), 1 thread đọc, `periodMs` 5, `checkMs` 1; cuối ca không có hai dòng cùng địa chỉ; sau đó `Stop` rồi `Reset` từ thread chính trong khi 4 thread vẫn gọi `heartbeatSeen` và thread đọc vẫn liệt kê: không treo, chúng nhận `Ignored`, danh sách rỗng (M7a); chạy tsan, asan |
| 9 | `local_peer_loads_once` | K2 | id 0 bị từ chối; nạp lần hai false, giá trị cũ còn; `setFwVersion` trước khi nạp không tác dụng, sau khi nạp đổi được nhiều lần; sau `Reset` nạp lại được |
| 10 | `heartbeat_carries_peer_id` (`message_test.cpp`, thay `heartbeat_is_14_bytes_with_length_zero`) | K4 | đúng 18 byte như ví dụ mục 4.6; `decode` lại đúng; `peerId` 0 thì `encode` -1 |
| 11 | `heartbeat_bad_value_dropped` (`peer_heartbeat_test.cpp`) | K4 | VALUE 0, 3, 5 byte, `peer_id` 0: `droppedBadMessage` tăng, không reply, danh sách rỗng |
| 12 | `heartbeat_both_sides_list_each_other` | K4 | UDP thật: socket thô gửi heartbeat id 111, nhận reply 18 byte mang id của module; `startHeartbeat` tới socket thô thứ hai, socket trả id 222. Danh sách có 111 và 222, đúng địa chỉ |
| 13 | `heartbeat_flood_random_ids_is_bounded` | K4 | 1000 `peer_id` từ 1000 địa chỉ: dừng ở 256, đủ 1000 reply, dòng log "full" không quá 2, dòng "joined" không quá 2 (bắt stdout bằng `StdoutCapture` của `tests/stdout_capture.h`, M8) |
| 25 | `heartbeat_flood_one_address_log_bounded` | K4 | 1000 `peer_id` khác nhau từ **một** địa chỉ: danh sách còn 1 dòng mang id cuối, đủ 1000 reply, dòng "joined" không quá 2, dòng "replaced" không quá 2 (M1) |
| 26 | `heartbeat_fifo_without_address_ignored` | K4 | Kênh giả `peerType() = Fifo`: heartbeat có địa chỉ 0 thì không reply, danh sách rỗng; cùng heartbeat với địa chỉ `fifoAddress(<đường dẫn cấu hình>)` thì được trả lời và vào danh sách là `FifoPeer` (M7b) |
| 23 | `heartbeat_period_shorter_than_timeout_keeps_beating` | K4 | `intervalMs` 50, `timeoutMs` 500 (không bị cắt), đầu kia im: trong 2 giây socket nhận ít nhất 5 heartbeat, tức nhịp kế không đợi reply hay hạn chờ (P3) |
| 18 | `device_info_round_trip` (`device_info_test.cpp`) | K7 | Socket thô chưa gửi heartbeat vẫn nhận `{"fwVersion":"1.2.3"}`; version 0 thì `{}`; `GetDeviceInfoCommand` nhận `Ok` đúng số; đầu kia im thì `Timeout` |
| 19 | `device_info_reply_rejects_bad_json` (`peer_msg_test.cpp`) | K3 | `decode` nhận mọi VALUE đúng độ dài và chép nguyên; `parseBody` false với: cụt, `[]`, `12` (`1` đơn lẻ ngắn hơn gói tối thiểu nên `decode` đã trả -1), `{}` kèm byte 0 và rác, UTF-8 hỏng, 1017 lần `[` rồi 1017 lần `]`; true với version 0: object lồng sâu, `fwVersion` là số, `"1.2"`, `"1.2.3 "`, `"256.0.0"`. Reply ngắn hơn 16 byte, request có VALUE: `decode` -1 |
| + | `fw2_version_text` (`peer_msg_test.cpp`) | K3 | `parseFwVersion` và `formatFwVersion` hai chiều ở biên `255.255.65535`; từ chối chuỗi rỗng, thiếu hoặc thừa phần, chữ, dấu cách, số tràn (Y10, chuyển từ LLD firmware client) |
| 20 | `peer_ini_values_checked` (`peer_feature_test.cpp`) | K4 | Không có mục thì giữ mặc định; mỗi khóa sai (0, chữ, vượt giới hạn, `4294967296`, chu kỳ 2) thì false, `cfg` không đổi; load không `peer_id` cho id khác 0; load lần hai `kFailed`, lần đầu vẫn chạy; `periodMs` 2000 thì `kFailed` |
| 24 | `peer_load_failure_leaves_nothing` | K4 | `maxPeers` 0 (`PeerMgmt::Init` từ chối): `kFailed`, `peerId() == 0`, heartbeat không được trả lời; load đúng ngay sau đó thành `kOn`. Sau `Reset`: `PeerMgmt::Init` gọi trực tiếp rồi `loadPeerMgmt`: `kFailed`, module vẫn bật (`heartbeatSeen` còn `Added`) (M6) |

Tổng: mục 5.1 có **21 ca** (20 ca mang số của HLD và `fw2_version_text`); LLD worker có 6 ca; cộng là **27 ca mới** (26 ca của HLD mục 7.1 và 1 ca chuyển từ LLD firmware client). Ngoài ra 6 ca viết lại ở mục 5.2.

Ca 10, 11: fail hoặc không biên dịch được với code cũ. Các ca còn lại dùng API mới nên không biên dịch được với code cũ.

### 5.2 Ca cũ của `tests/peer_monitor_test.cpp` (16 ca, K4)

| Ca cũ | Xử lý |
|---|---|
| `responder_answers_heartbeat` | Viết lại: `heartbeat_reply_carries_own_id` |
| `watched_peer_goes_online` | Gộp vào ca 12 |
| `peer_goes_offline_after_miss_limit`, `peer_comes_back_online` | Viết lại thành một: `heartbeat_lost_peer_expires_and_returns` (channel giả bỏ gói) |
| `unwatch_stops_heartbeats` | Viết lại: `stop_heartbeat_stops_sending` |
| `send_failure_counts_as_miss` | Viết lại: `heartbeat_send_failure_keeps_beating` |
| `shutdown_with_watched_peers_is_clean` | Viết lại: `heartbeat_shutdown_is_clean` |
| `wrong_reply_id_counts_as_miss_and_keeps_beating` | Viết lại: `heartbeat_wrong_reply_id_ignored` |
| `no_duplicate_notifications_while_stable`, `two_subscribers_each_notified_once`, `unsubscribe_stops_notifications` | Xóa (bỏ subscribe) |
| `watch_twice_returns_same_ref`, `last_seen_updated_on_any_packet`, `unwatched_peer_not_tracked`, `orphan_heartbeat_stops_itself`, `dead_monitor_is_forgotten_and_watch_starts_new` | Xóa (không còn bảng theo dõi, `noteReceived`) |

Sáu ca viết lại nằm trong `tests/peer_heartbeat_test.cpp`.

### 5.3 `app-run` (`tests/app_run.sh`)

K4: trong `app_client_prints_perf` kiểm thêm client in `[client] server is online`, và log server có `PeerMgmt: peer` kèm `joined`. K7: kiểm `[client] server fwVersion` (thêm `[peer] fw_version` vào `server.ini` sinh trong script).

## 6. Thứ tự commit

| Commit | File | Ai | Kiểm sau commit |
|---|---|---|---|
| K1 `Transport,PeerMgmt: peer address header and IPeer classes` | `PeerAddress.h`, `IEndpoint.h`, `UdpEndpoint.cpp`, `peermgmt/{IPeer.h,UdpPeer.*,FifoPeer.*,Makefile}`, hai Makefile, ca 1 | Long | ca 1, `apps-check` |
| K2 `PeerMgmt: local info, remote list and checker thread` | `peermgmt/{LocalPeerMgmt.*,RemotePeerMgmt.*,PeerMgmt.*}`, ca 3–9 và ca thêm của K2 | Hưng | các ca đó: plain, asan, tsan 5 lần |
| K3 `Message: getdeviceinfo messages and firmware version text` | `PeerMsgIds.h`, `FwVersion.h`, `GetDeviceInfo{Request,Reply}.*`, ca 19, `fw2_version_text` | Long | hai ca đó, `apps-check` |
| K4 `Messaging: PeerMgmt feature, heartbeat with peer_id, remove PeerMonitor` | `HeartbeatMsg.*`, `command/HeartbeatCommand.*`, `PeerMessages.*`, `PeerFeature.*`, `PeerIni.*`, `MessageRouter.*` (`peerType`, `makePeer`, `peerOf`), dòng `peerType()` cho kênh giả, app, ini, xóa mục 4.15, `tests/stdout_capture.h` (dời từ `log_test.cpp`, sửa `log_test.cpp`), ca 10–13, 20, ca 23–26, mục 5.2 | Long; Hưng xem command | ca của chức năng, `apps-check`, `app-run`, asan, tsan (H15) |
| K7 `Command: getdeviceinfo ask and answer` | `GetDeviceInfo*Command.*`, `PeerMessages.cpp`, `client.cpp`, ca 18 | Long | đủ bộ `test`, `asan`, `tsan`, `app-run` |

K5, K6 nằm giữa K4 và K7 (LLD worker). Mỗi commit phải build được; test đi cùng commit của nó.

Lệnh một ca: `wsl -e bash -lc 'cd /mnt/c/Works/ccplatform && make -C tests run CFG=plain T=<tên ca>'`.

## 7. Giả định và điểm chờ

| # | Nội dung |
|---|---|
| L1 | **Lang chốt** 28/12/2026: cùng địa chỉ mà `peer_id` mới thì thay dòng cũ (P2/D2, H1) |
| L2 | **Lang chốt** 28/12/2026 (phương án B): `setFwVersion` gọi lại được; module firmware gọi sau khi apply thành công, ngay trước khi phiên đổi sang Idle (D1, H10) |
| L3 | **Dũng chốt**: `IChannel::peerType` thuần ảo từ K4 |
| L4 | [GIẢ ĐỊNH] `max_peers` nhận 1..4096, mặc định 256. Nếu Lang hiểu "tối đa 256" là trần cứng thì đổi giới hạn trên thành 256 |
| L5 | [GIẢ ĐỊNH] `heartbeat_period_s` 3..3600; `timeoutMs` không bị cắt (M4) |
| L6 | [GIẢ ĐỊNH] `setFwVersion` trước `load` bị bỏ qua |
| L7 | [GIẢ ĐỊNH] dòng "joined" và dòng thay/đổi địa chỉ mỗi loại có `LogRateLimit` riêng (5 giây một dòng); dòng "left" không giới hạn (bị chặn bởi `maxPeers` mỗi cửa sổ hết hạn) |
| L8 | [CẦN XÁC NHẬN: máy triển khai thật nghe trên địa chỉ nào, trong mạng nào? Ảnh hưởng rủi ro S1–S3 của HLD mục 8. Với luật mới, gói giả địa chỉ nguồn còn xóa được dòng thật tới heartbeat kế tiếp] |
| L9 | [CẦN XÁC NHẬN: có app ngoài repo đang dùng `PeerMonitor` hoặc `libccplatform.a` không?] |
| L10 | Giới hạn (M5): heartbeat dừng hẳn nếu `startTimer` hỏng hoặc Event `Start` bị rơi (mục 4.9) |
| L11 | Giới hạn của luật thay dòng (luật **Lang chốt**, không đổi). Không cần giả địa chỉ: một tiến trình trên máy gửi heartbeat mang id A rồi id B từ một socket làm dòng A, B lần lượt dời về địa chỉ của nó và mất khỏi danh sách tới heartbeat kế tiếp (khoảng 5 giây, có thể lỡ một notify). Phía client: heartbeat mang id của server gửi tới cổng client làm client in "offline" tới reply kế tiếp. Danh sách peer không phải bằng chứng danh tính; xem lại trước khi mở cổng |
