# LLD — Bước 7: Viết lại transport (UDP, FIFO)

| | |
|---|---|
| Phiên bản | 1.0 (2026-12-11) |
| Nguồn yêu cầu | Chủ dự án: "transport chỉ dùng UDP thường, sau sẽ viết lại (FIFO…)"; các hạn chế đã ghi ở review bước 3 |
| Code nền | nhánh `feature/worker-event-step6` |
| Nhánh thực hiện | `feature/worker-event-step7`, tạo từ `feature/worker-event-step6` |

---

## 1. Vấn đề của transport hiện tại

| # | Vấn đề | Hậu quả |
|---|---|---|
| T1 | `UDPConnection` không có đường đóng; thread nhận chạy tới khi process thoát | `Shutdown` không dừng được thread nhận; test để rò socket |
| T2 | `Bind()` gọi `abort()` khi lỗi | Cổng bận là chết cả process |
| T3 | Callback nhận là con trỏ hàm C không có dữ liệu người dùng | Router phải dùng 8 hàm trampoline: tối đa 8 kênh UDP |
| T4 | Chỉ có UDP | Chưa có FIFO như chủ dự án muốn |
| T5 | `IChannel::sendBytes(buf, len, ip, port)` của router gắn với UDP | Không dùng được cho transport khác |

Các lớp cũ (`IConnection`, `UDPConnection`, `ProxyConnection`, `Connection.cpp`) vẫn được `cmdline/` dùng (ngoài phạm vi; app này đã bỏ khỏi dự án này), nên **giữ nguyên**; chỉ thêm transport mới bên cạnh và chuyển `MessageRouter`, test, app sang dùng nó.

---

## 2. Phạm vi

### 2.1 Trong phạm vi
1. `CCTransport::IEndpoint` mới: mở/đóng được, callback `std::function`, không `abort`.
2. `UdpEndpoint` (socket UDP + thread nhận dừng được).
3. `FifoEndpoint` (named pipe trên Linux, có khung bản tin và địa chỉ người gửi).
4. `MessageRouter`: `IChannel::sendBytes(buf, len, uint64_t addr)`; `openEndpoint(...)` chung; `openUdp`/`openFifo`/`udpPeer`/`fifoPeer`; không còn giới hạn 8 kênh; `Stop()`/`Reset()` đóng endpoint thật.
5. Sửa `tests/transport_test.cpp` sang endpoint mới; test mới cho UDP và FIFO.
6. Cập nhật `DESIGN-worker-event.md` (transport) và §10.

### 2.2 Ngoài phạm vi
- TCP, TLS/DTLS.
- Gỡ các lớp transport cũ (lúc đó còn `cmdline` dùng; app này đã bỏ khỏi dự án này).
- Windows (FIFO dùng API POSIX; UDP dùng socket POSIX như code cũ).

---

## 3. Ràng buộc

| # | Ràng buộc |
|---|---|
| C1 | `platform/transport` **không** include `message`, `command`, `worker`, `messaging` (như cũ). Thread qua `IThread`/`ThreadFactory`, lock qua `ILock`. |
| C2 | `open()` không bao giờ `abort`/`exit`; lỗi → `false` và log ERROR kèm `strerror(errno)`. |
| C3 | `close()`: idempotent; gọi được từ thread bất kỳ **trừ** thread nhận của chính endpoint (phát hiện, log ERROR, chỉ đánh dấu dừng không join); khi `close()` trả về, callback **không** còn đang chạy và sẽ không bao giờ được gọi nữa. Destructor gọi `close()`. |
| C4 | Không giữ lock khi gọi callback nhận. |
| C5 | Thread nhận chờ bằng `poll()` trên {fd dữ liệu, đầu đọc của một self-pipe}; `close()` ghi 1 byte vào self-pipe để đánh thức. Không dùng timeout ngủ định kỳ. |
| C6 | Kích thước một datagram/khung ≤ 1024 byte dữ liệu (bằng `MessageRouter::kMaxMsgSize`); gói lớn hơn bị bỏ phía nhận, `sendTo` trả -1 phía gửi. |
| C7 | FIFO: mỗi lần ghi một khung phải nguyên tử → toàn bộ khung ≤ `PIPE_BUF` (4096). |
| C8 | Line ending như các bước trước; comment tiếng Anh. |

---

## 4. Thiết kế chi tiết

### 4.1 `platform/transport/IEndpoint.h` (mới)

```cpp
namespace CCTransport {
	// Called on the endpoint's receive thread. buf is valid only during the call.
	using RxCallback = std::function<void(const uint8_t* buf, int len, uint64_t fromAddr)>;

	// A local endpoint that sends to and receives from peers named by a uint64_t address
	// whose meaning belongs to the endpoint type.
	class IEndpoint {
		public:
			virtual ~IEndpoint() = default;                 // implementations call close()
			virtual bool open(RxCallback onReceive) = 0;    // bind + start receiving; false on failure
			virtual int  sendTo(const uint8_t* buf, int len, uint64_t addr) = 0;   // >= 0 ok, < 0 failure
			virtual void close() = 0;                       // see C3
			virtual const char* kind() const = 0;           // "udp", "fifo"
	};

	std::unique_ptr<IEndpoint> createUdpEndpoint(const std::string& ip, uint16_t port);
	std::unique_ptr<IEndpoint> createFifoEndpoint(const std::string& path);

	// UDP address: (IPv4 in network order << 16) | port in host order. 0 if ip is not IPv4.
	uint64_t udpAddress(const std::string& ip, uint16_t port);
	// FIFO address: process-wide id of a FIFO path (registered on first use, never reused, != 0).
	uint64_t fifoAddress(const std::string& path);
	std::string fifoPath(uint64_t addr);               // "" if unknown
}
```

### 4.2 Lớp dùng chung: `RxThread` (`platform/transport/RxThread.{h,cpp}`, mới)

Gói phần "thread nhận + self-pipe + poll" dùng cho cả UDP và FIFO:
```cpp
class RxThread {
	public:
		// onReadable is called on the thread when dataFd is readable; it reads and dispatches.
		bool start(int dataFd, std::function<void()> onReadable);   // false if pipe()/thread fails
		void stop();             // idempotent; wakes poll, joins (unless called on the thread itself)
		bool onThisThread() const;
};
```
- Vòng lặp: `poll({dataFd, POLLIN}, {wakeRd, POLLIN}, -1)`; `EINTR` → lặp lại; `wakeRd` sẵn sàng hoặc cờ dừng → thoát; `dataFd` sẵn sàng → `onReadable()`.
- `stop()`: đặt cờ atomic, `write(wakeWr, "x", 1)`, `join` (bỏ qua join nếu `onThisThread()` và log ERROR), đóng hai đầu pipe.

### 4.3 `UdpEndpoint`

- `open`: `socket(AF_INET, SOCK_DGRAM)`, `bind(ip, port)` (không đặt `SO_REUSEADDR`, xem báo cáo bước 7) (`ip` dạng chuỗi IPv4; `"0.0.0.0"` được), đặt fd non-blocking, `RxThread::start`. Lỗi ở bước nào thì đóng những gì đã mở và trả false.
- `onReadable`: lặp `recvfrom(..., MSG_DONTWAIT)` tới `EAGAIN`; mỗi datagram: nếu `n > 1024` (đọc vào buffer 1025 byte để phát hiện) thì bỏ; ngược lại gọi callback với `fromAddr = (uint64_t)sin_addr.s_addr << 16 | ntohs(sin_port)`.
- `sendTo`: `len > 1024` → -1; giải mã addr; `sendto`; trả kết quả.
- `close`: `RxThread::stop()`, `::close(fd)`.

### 4.4 `FifoEndpoint`

**Địa chỉ:** bảng toàn process `path ↔ id` dưới một `ILock` (`fifoAddress`, `fifoPath`).

**Khung trên dây** (một lần `write`):
```text
u16 frameLen (big-endian, = 2 + pathLen + payloadLen)
u16 pathLen  (big-endian)
path bytes   (sender's own FIFO path, so the receiver can answer)
payload      (<= 1024)
```
Tổng ≤ 2 + 2 + 255 + 1024 < 4096 (`PIPE_BUF`). `path` dài hơn 255 byte → `open` trả false.

- `open`: `mkfifo(path, 0600)` (bỏ qua `EEXIST` nếu đó là FIFO; nếu là file thường → false); mở `O_RDONLY | O_NONBLOCK`; mở thêm **một đầu ghi giả** `O_WRONLY | O_NONBLOCK` vào chính FIFO đó và giữ nguyên, để không bao giờ gặp EOF liên tục khi không có người ghi; `RxThread::start`.
- `onReadable`: `read` vào bộ đệm tích luỹ tới `EAGAIN`; tách khung đầy đủ; khung hỏng (`frameLen` < 2, `pathLen` > `frameLen - 2`, payload > 1024) → xoá bộ đệm (mất đồng bộ) và log WARN; mỗi khung hợp lệ: `from = fifoAddress(path)`, gọi callback với payload.
- `sendTo(addr)`: `path = fifoPath(addr)`, rỗng → -1; `open(path, O_WRONLY | O_NONBLOCK)` (không có người đọc → `ENXIO` → -1); dựng khung với **path của chính mình**; `write` một lần; `close` fd; trả `len` nếu ghi đủ.
- `close`: `RxThread::stop()`, đóng fd đọc và fd ghi giả, `unlink(path)` (chỉ khi chính endpoint này đã tạo FIFO).

### 4.5 `MessageRouter` (sửa)

```cpp
class IChannel {          // unchanged role, new signature (T5)
	public:
		virtual ~IChannel() = default;
		virtual int sendBytes(const uint8_t* buf, int len, uint64_t addr) = 0;
};

// Takes ownership, opens it with a callback bound to the new channel id. 0 on failure
// (the endpoint is destroyed). No limit on the number of channels.
static uint32_t openEndpoint(std::unique_ptr<CCTransport::IEndpoint> ep);
static uint32_t openUdp (const char* ip, uint16_t port);   // = openEndpoint(createUdpEndpoint(...))
static uint32_t openFifo(const std::string& path);
static CCCommand::Peer udpPeer (uint32_t channel, const char* ip, uint16_t port);   // as before
static CCCommand::Peer fifoPeer(uint32_t channel, const std::string& path);         // {channel, fifoAddress(path)}
```
- `EndpointChannel : IChannel` giữ `std::unique_ptr<IEndpoint>`; `sendBytes` → `ep->sendTo`.
- `openEndpoint`: cấp id kênh, đăng ký `EndpointChannel` vào bảng **trước** khi `open` (callback có thể tới ngay); `open` thất bại → gỡ khỏi bảng, trả 0.
- **Xoá** các trampoline `udpRx<N>`, `gUdpSlotChannel`, `kMaxUdpChannels`, `UdpChannel`, và include `IConnection.h`.
- *(Đã thay khi làm, xem BAO-CAO-buoc7 §5: `Stop()` chỉ đặt cờ và vẫn cho gửi; việc dưới đây do `Close()` làm.)* `Stop()` (bước 5): ngoài cờ `gStopped`, copy mọi channel ra khỏi bảng (dưới lock), nhả lock, gọi `close()` cho các endpoint (ngoài lock — C4 của router). `Reset()` cũng đóng và xoá mọi channel.
- Kênh do test thêm bằng `addChannel(shared_ptr<IChannel>)` vẫn dùng được (FakeLink).

### 4.6 App

`server`, `m2m` dùng `openUdp` như cũ (API không đổi). Nếu `openUdp` trả 0 (cổng bận) thì log ERROR và thoát với mã 1 thay vì `abort`.

---

## 5. Đặc tả test

### 5.1 `tests/transport_test.cpp` (viết lại)

| Test | Kiểm tra |
|---|---|
| `udp_send_and_receive` | 2 endpoint `127.0.0.1:39021/39022`; gửi 12 byte → nhận đúng 12 byte, `fromAddr == udpAddress("127.0.0.1", 39021)` |
| `udp_open_fails_on_busy_port_without_abort` | mở 39023 hai lần → lần hai `open == false`, process còn sống |
| `udp_close_stops_callbacks_and_joins` | callback đếm; `close()` trả về < 500 ms; gửi thêm tới cổng đó → callback không chạy; `close()` lần hai không treo |
| `udp_oversized_dropped` | `sendTo` 1025 byte → -1; gửi thô 1100 byte bằng socket riêng → callback không chạy |
| `udp_close_from_callback_does_not_deadlock` | callback gọi `close()` → không treo, log ERROR; destructor sau đó không treo |
| `udp_many_endpoints` | mở 20 endpoint (39030–39049) và nhận được trên cả 20 |
| `fifo_send_and_receive_with_sender_address` | 2 FIFO trong `tests/build/` (xoá trước nếu còn); A gửi B → B nhận payload, `fromAddr == fifoAddress(pathA)`; B trả lời về `fromAddr` → A nhận |
| `fifo_send_without_reader_fails` | `sendTo(fifoAddress("/tmp/không-tồn-tại"))` → -1 |
| `fifo_many_frames_in_order` | gửi 200 khung liên tiếp → nhận đủ 200, đúng thứ tự |
| `fifo_close_unlinks_and_stops` | `close()` → file FIFO không còn; callback không chạy nữa |
| `fifo_rejects_regular_file_path` | path là file thường → `open == false` |

### 5.2 `tests/router_test.cpp` (sửa / thêm)

| Test | Kiểm tra |
|---|---|
| (sửa) `udp_request_reply_roundtrip` | dùng `openUdp` mới; cổng 39011/39012 |
| `fifo_request_reply_roundtrip` | `openFifo(pathA)`, `openFifo(pathB)`, `registerCommand<EchoResponder>`; request tới `fifoPeer(chA, pathB)` → `onMessage` với reply cùng TID |
| `more_than_eight_udp_channels` | mở 10 kênh UDP → cả 10 có id ≠ 0 |
| `router_close_closes_endpoints` (tên cũ `router_stop_closes_endpoints`) | `openUdp`; `Stop()` → gói gửi tới cổng đó không còn được đếm/định tuyến; `Reset()` không treo |
| `open_udp_busy_port_returns_zero` | → 0, không abort |

### 5.3 Test có sẵn

Mọi test bước 1–6 phải vẫn qua (FakeLink dùng `addChannel` với chữ ký `sendBytes` mới).

---

## 6. Bàn giao

Như các bước trước, thêm grep:
```bash
grep -rn "abort\|exit(" platform/transport/IEndpoint.h platform/transport/RxThread.* platform/transport/UdpEndpoint.* platform/transport/FifoEndpoint.*   # không ra dòng nào
grep -rn "IConnection\|kMaxUdpChannels\|udpRx" platform/messaging    # không ra dòng nào
```
Commit trên `feature/worker-event-step7`:
1. `Transport: IEndpoint, RxThread, UdpEndpoint, FifoEndpoint`
2. `Messaging: endpoints instead of IConnection; no channel limit; Stop closes endpoints`
3. `Docs: design step 7`

## 7. Checklist review

| # | Mục |
|---|---|
| R1 [B] | Đủ test §5; test/asan/tsan 5/5 |
| R2 [B] | C2, C3: không abort; `close` dừng hẳn callback, join, idempotent, an toàn khi gọi từ callback |
| R3 [B] | C4, C5: không giữ lock khi gọi callback; poll + self-pipe |
| R4 [B] | C7: khung FIFO ghi một lần, ≤ PIPE_BUF; bộ tách khung chịu được khung hỏng |
| R5 | Layering transport; router không còn phụ thuộc lớp cũ |
