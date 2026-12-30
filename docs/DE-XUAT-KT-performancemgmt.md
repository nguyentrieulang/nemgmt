# Đề xuất kiến trúc hệ thống: module `platform/performancemgmt`

| | |
|---|---|
| Mã | KT-20261225-02 |
| Người viết | Dũng |
| Ngày | 25/12/2026 |
| Liên quan | Yêu cầu của Lang 25/12/2026; QĐ-059 (thiết kế theo layer); mẫu: `DE-XUAT-KT-firmwaremgmt.md` |
| Code nền | `main` tại `78df14c` |
| Mức | M4 |
| Trạng thái | Đã qua Tú review và đã sửa theo P1–P8 (mục 7). Lang đã duyệt (QĐ-063) và chốt thêm sáu điểm (mục 8). **Đã hiện thực** trên `main`: `32828b9` (module), `f9ac5da` (bản tin, command, app). Chờ Lang duyệt cuối |

Tài liệu này vừa là đề xuất vừa là LLD; mục 4 và 5 đã đối chiếu với code tại `f9ac5da`. `[GIẢ ĐỊNH]` là chỗ đội tự chọn, Lang sửa được.

## 1. Bối cảnh

**Yêu cầu:** một module ngang mức `firmwaremgmt` `[GIẢ ĐỊNH: "softwaremgmt" trong lời Lang là firmwaremgmt]`; có thread riêng chạy định kỳ 1 phút (cấu hình được), thu thập danh sách counter định nghĩa sẵn; hai counter đầu là CPU và RAM. Client gọi sang server mỗi phút để lấy.

**Lang chốt thêm (25/12/2026):** thu thập mỗi **30 giây**, module giữ **16 chu kỳ** gần nhất, reply chỉ gửi giá trị mới nhất, số liệu tính cho toàn máy, client chỉ in log.

### 1.1 Hiện trạng

```mermaid
flowchart LR
  C["client<br/>heartbeat, SET_GPIO, firmware"] <-->|"0x11xx, 0x12xx"| R["server: MessageRouter"]
  R --> D["command thiết bị"]
  R --> F["command firmware"] --> M["firmwaremgmt"]
  X["Tải CPU, RAM của thiết bị:<br/>chưa ai thu thập"]
```

### 1.2 Đích

```mermaid
flowchart TB
  PC["client: PerfPollCommand<br/>hỏi mỗi 60 s, in kết quả"]
  subgraph SV["Server"]
    subgraph L1["Layer bản tin và định tuyến: message, messaging"]
      R["MessageRouter, PerfMessages"]
    end
    subgraph L2["Layer command"]
      Q["PerfQueryCommand<br/>sống một callback"]
    end
    subgraph L3["Layer performancemgmt"]
      M["PerformanceMgmt<br/>id và danh sách counter,<br/>16 bản chụp gần nhất"]
      T["Thread thu thập<br/>mỗi 30 s"]
    end
    subgraph L4["Layer nguồn số liệu"]
      I["ICounterSource"]
      S1["CpuUsageSource<br/>/proc/stat"]
      S2["MemorySource<br/>/proc/meminfo"]
    end
  end
  PC <-->|"PERF_GET 0x1301 / 0x2301"| R
  R -->|"create"| Q
  Q -->|"latest()"| M
  T -->|"công bố bản chụp"| M
  T -->|"collect()"| I
  I -.-> S1
  I -.-> S2
```

| Layer | Làm | Không làm |
|---|---|---|
| `message`, `messaging` | Mã hóa, giải mã, kiểm độ dài, tạo command cho request | Không giữ số liệu, không dựng nội dung reply, không biết counter nào có nghĩa gì |
| `command` | Server: lấy bản chụp, dựng reply. Client: timer, gửi request, giao kết quả cho app | Không giữ số liệu, không đọc `/proc`, không biết `ICounterSource` |
| `performancemgmt` | Định nghĩa id, tên, đơn vị của counter; giữ danh sách counter, thread và chu kỳ, lịch sử 16 bản chụp | Không biết worker, transport, bản tin |
| Nguồn số liệu | Đọc và tính một nhóm counter | Không biết chu kỳ, ai hỏi, hay định dạng trên dây |

Nguồn số liệu nằm trong thư mục của module vì đọc `/proc` là chung cho mọi máy Linux, không phụ thuộc app như kho firmware.

### 1.3 Luồng chính

```mermaid
sequenceDiagram
  participant K as /proc
  participant T as Thread thu thập
  participant M as PerformanceMgmt
  participant Q as PerfQueryCommand
  participant C as Client

  T->>K: đọc lần 1 (ngay khi Init)
  T->>M: công bố seq 1: có RAM, CPU chưa hợp lệ
  Note over T: chờ 1 s
  T->>K: đọc lần 2
  T->>M: công bố seq 2: đủ RAM và CPU
  loop mỗi 30 s
    T->>K: đọc, tính, ngoài khóa
    T->>M: ghi con trỏ vào lịch sử, trong khóa
  end
  loop mỗi 60 s, lệch pha với server
    C->>Q: PERF_GET
    Q->>M: latest()
    M-->>Q: bản chụp mới nhất
    Q-->>C: seq, tuổi mẫu, danh sách counter
  end
```

Hỏi không làm server đo lại: nhiều client cùng hỏi vẫn chỉ có một lần đọc `/proc` mỗi chu kỳ. Client hỏi mỗi 60 giây `[GIẢ ĐỊNH: Lang chỉ đổi chu kỳ thu thập]`, nên mẫu nhận được cũ nhất khoảng 30 giây, và khoảng một nửa số mẫu không tới client.

## 2. Vì sao đây là thay đổi kiến trúc mức hệ thống

- [x] Ranh giới module và phụ thuộc: `command` phụ thuộc module mới
- [x] Mô hình luồng: **một thread nền mới** (Lang yêu cầu)
- [x] Định dạng bản tin: một cặp bản tin mới, dải `0x13xx`/`0x23xx`. Bản tin cũ không đổi
- [x] Thêm thành phần
- [x] Cấu trúc build: `SUBDIRS` thêm `performancemgmt`
- [x] Tài liệu kiến trúc: thêm vào `ARCHITECTURE.md`, `DESIGN-worker-event.md`; không đổi quyết định cũ
- [ ] Mô hình tiến trình, transport: không đổi

## 3. Các phương án

| Phương án | Ưu | Nhược |
|---|---|---|
| (a) Giữ nguyên | Không tốn gì | Không có chức năng Lang cần |
| **(b) Module riêng, thread riêng** | Đúng lời Lang và QĐ-059; thêm counter chỉ thêm một lớp nguồn | Thêm một thread, gần như luôn ngủ |
| (c) Đặt vào `state` | Không thêm module | `state` là khung máy trạng thái, không liên quan tới đo đạc; một module làm hai việc |
| (d) Command tự đọc `/proc` khi được hỏi | Ít code nhất | Command làm thay layer dưới. CPU cần hai lần đọc nên phải giữ trạng thái giữa các request; nhiều client thì mỗi người một khoảng đo |
| (e) Command sống lâu có timer, đọc qua `runBlocking` | Không thêm thread | Chu kỳ phụ thuộc hàng đợi worker và pool đang bận; trái lời Lang |
| (f) Gắn số liệu vào heartbeat hoặc bản tin sẵn có | Không thêm bản tin | Đổi định dạng bản tin cũ, trộn hai chức năng; heartbeat chạy theo nhịp khác và được trả lời ngay trên thread nhận |

**Khuyến nghị: (b).** Client hỏi (pull) như Lang nêu; server tự đẩy bằng notify không nằm trong đợt này.

## 4. Thiết kế chi tiết

### 4.1 File

| File | Việc |
|---|---|
| `platform/performancemgmt/PerformanceMgmt.h/.cpp`, `PerfTypes.h`, `PerfMgmtConfig.h`, `ICounterSource.h`, `Makefile` | Mới |
| `platform/performancemgmt/PerfCounterIds.h` | Mới: id counter, `kPerfMaxCounters`, hàm tra tên và đơn vị |
| `platform/performancemgmt/CpuUsageSource.h/.cpp`, `MemorySource.h/.cpp` | Mới |
| `platform/message/PerfMsgIds.h`, `PerfGetRequest.h/.cpp`, `PerfGetReply.h/.cpp` | Mới. `PerfMsgIds.h` chỉ có hai mã bản tin `0x1301`, `0x2301` |
| `platform/command/PerfQueryCommand.h/.cpp` (server), `PerfPollCommand.h/.cpp` (client) | Mới |
| `platform/messaging/PerfMessages.h/.cpp` | Mới: `registerPerfMessages()` (cả hai phía), `registerPerfResponder()` (server) |
| `include/app_perf_config.h` | Mới: đọc mục `[performance]`, dùng chung cho hai app |
| `server/server.cpp`, `client/client.cpp`, `server/server.ini`, `client/client.ini`, `platform/Makefile`, `tests/Makefile` | Sửa |

**Phụ thuộc một chiều:** `performancemgmt` chỉ include `lock`, `thread`, `log`, không include gì của `message`. Layer command và app dùng id từ `PerfCounterIds.h`; header này chỉ có hằng số và hàm tra, không include module nào, nên client dùng được mà không kéo theo `PerformanceMgmt`.

**Trần 64 có hai hằng số, mỗi layer một:** `message` không include `performancemgmt`, vì hiện nó chỉ phụ thuộc `log` và không nên biết module quản lý nào.

- `kPerfReplyMaxEntries = 64` trong `PerfGetReply.h`: giới hạn của định dạng trên dây, `decode` dùng.
- `kPerfMaxCounters = 64` trong `PerfCounterIds.h`: giới hạn của module, `Init` dùng.
- `PerfQueryCommand.cpp`, nơi thấy cả hai, có `static_assert(kPerfMaxCounters <= kPerfReplyMaxEntries)`: tăng trần của module mà quên bản tin thì không build được.

`PerfTypes.h` không include `ICounterSource.h`, nên layer command không thấy nguồn số liệu (bài học X24).

### 4.2 Counter

Id nằm trong `performancemgmt/PerfCounterIds.h` (Lang chốt), kèm hàm tra tên và đơn vị để client in. Id đã dùng thì không đổi nghĩa và không cấp lại.

| Id | Tên | Đơn vị | Cách tính |
|---|---|---|---|
| 1 | `cpu_usage` | 0,01 % (0–10000) | Trung bình mọi nhân, trong khoảng giữa hai lần đọc `/proc/stat` |
| 2 | `ram_used` | KiB | `MemTotal − MemAvailable` |
| 3 | `ram_total` | KiB | `MemTotal` |

- **RAM là hai id** để client tự tính phần trăm. Một nguồn trả cả hai từ cùng một lần đọc, nên hai số luôn khớp nhau.
- **CPU:** tổng = 8 cột đầu của dòng `cpu` (`user` … `steal`; `guest` đã nằm trong `user`); rảnh = `idle + iowait`; `cpu_usage = (Δtổng − Δrảnh) × 10000 / Δtổng`. `iowait` có thể giảm theo tài liệu của Linux, nên Δrảnh kẹp về `[0, Δtổng]`. Tính trên số không dấu nên **so trước khi trừ**: tổng không tăng, cộng 8 cột bị tràn, hoặc `Δtổng > UINT64_MAX / 10000` thì không hợp lệ.
- **Lần đọc đầu** chưa có hiệu nên CPU không hợp lệ. Thread đọc lại sau 1 giây rồi mới vào chu kỳ thường `[GIẢ ĐỊNH]`; không làm vậy thì phải chờ thêm 30 giây mới có số CPU đầu tiên. Vì vậy số CPU đầu tiên là trung bình của khoảng 1 giây.
- **Counter chưa lấy được giá trị thì không có mặt trong reply** (Lang chốt). Lượt mới nhất đọc lỗi cũng tính là chưa lấy được: không gửi lại giá trị của lượt trước `[GIẢ ĐỊNH của Quân, đã báo Lang]`. Trong RAM, bản chụp vẫn ghi `valid = false` để lịch sử thấy được chỗ thiếu.
- **Đọc lỗi thì bỏ lần đọc trước:** lượt tốt kế tiếp chưa có CPU, lượt sau nữa mới có. Mất thêm một chu kỳ, đổi lại số CPU luôn là của khoảng giữa hai lượt liền nhau, không âm thầm thành trung bình hai chu kỳ.
  - *Đọc lỗi* là thiếu dòng `cpu`, sai dạng hoặc cộng tràn.
  - *Đọc được nhưng tổng không tăng* thì lượt đó không có CPU, nhưng lần đọc vẫn làm mốc cho lượt sau.
  - Ngoại lệ hiếm: lượt bị bỏ vì hết bộ nhớ trước khi kịp đọc CPU thì mốc cũ còn nguyên, nên số kế tiếp là trung bình hai chu kỳ.
- Thiếu dòng hoặc sai dạng thì counter không hợp lệ, không đoán số thay. RAM là cả hai hoặc không có gì: thiếu `MemAvailable` (nhân cũ), hoặc `MemAvailable` lớn hơn `MemTotal`, thì `ram_total` cũng không hợp lệ.
- Số liệu là của **toàn máy**, không phải riêng tiến trình (Lang chốt).

### 4.3 API

```cpp
namespace CCPerformance {
	struct PerfValue { uint16_t id = 0; bool valid = false; uint64_t value = 0; };   // value: 0 if not valid

	// One round of the collector. Never changes once published.
	struct PerfSnapshot {
		uint32_t seq = 0;                                  // 0: nothing collected yet
		std::chrono::steady_clock::time_point sampledAt;   // meaningless while seq is 0
		uint32_t intervalMs = 0;                           // as configured, not the span measured
		std::vector<PerfValue> values;                     // every counter, fixed order; empty while seq is 0
	};

	// Reads one group of counters. Called on the collector thread only, never twice at once.
	class ICounterSource {
		public:
			virtual ~ICounterSource() = default;
			virtual const char* name() const = 0;               // for the log
			virtual std::vector<uint16_t> ids() const = 0;      // asked once, by Init
			// out has one entry per id, in the order of ids(), set to not valid. Fills valid and value of
			// what it could read; must not resize it, and an id written here is ignored. Must return soon:
			// Stop() waits for it. May throw: the whole group is then not valid.
			virtual void collect(std::vector<PerfValue>& out) = 0;
	};

	struct PerfMgmtConfig {
		uint32_t intervalMs = 30000;                            // 0 is taken as the default
		std::vector<std::unique_ptr<ICounterSource>> sources;   // empty: the built-in list (CPU, RAM)
		uint32_t historySize = 16;                              // rounds kept; 0: the default; at most 1024
	};

	class PerformanceMgmt {                                  // static, like FirmwareMgmt
		public:
			// ---- life cycle: main thread only ----
			// Publishes an empty snapshot (seq 0), then starts the collector; does not wait for the first
			// round. false (reason logged): already initialised, no id or the same id twice, more than
			// kPerfMaxCounters, a null source, no thread. historySize above 1024 is cut to 1024.
			static bool Init(PerfMgmtConfig cfg);
			static void Stop();                             // idempotent; wakes and joins the collector
			static void Reset();                            // implies Stop(), drops everything
			// ---- any thread, never blocks on /proc ----
			static std::shared_ptr<const PerfSnapshot> latest();   // null before Init and after Reset
			// Oldest first, the last one is latest(). At most historySize rounds, without the empty
			// snapshot (seq 0): empty before the first round, before Init and after Reset.
			static std::vector<std::shared_ptr<const PerfSnapshot>> history();
	};
}
```

Danh sách định nghĩa sẵn là một hàm trong `PerformanceMgmt.cpp`. **Thêm counter:** một id kèm tên và đơn vị ở `PerfCounterIds.h`, một lớp nguồn (hoặc thêm id vào nguồn có sẵn), một dòng trong hàm đó. Không đổi định dạng bản tin, command hay module.

**Lịch sử** là một vòng tròn các con trỏ tới bản chụp bất biến, cấp phát đủ chỗ một lần ở `Init`. Thêm một mẫu là đổi một con trỏ và nhích vị trí; đầy thì mẫu cũ nhất bị thay. `latest()` chép một con trỏ, `history()` chép tối đa 16 con trỏ, không chép số liệu. Mặc định giữ được khoảng 8 phút. `historySize` trên 1024 thì cắt về 1024 kèm log WARN, không từ chối `Init`.

**`Init` lại:** sau `Stop()` module vẫn tính là đã khởi tạo, phải `Reset()` rồi mới `Init()` được.

Lịch sử hiện **chỉ đọc được trong tiến trình server** (Lang duyệt): chưa bản tin nào mang nó, và nó mất khi server khởi động lại. Muốn client lấy lịch sử thì thêm một cặp bản tin mới sau này, không đổi `PERF_GET`.

### 4.4 Khóa và thread

| Dữ liệu | Ai chạm | Bảo vệ |
|---|---|---|
| Vòng con trỏ lịch sử, vị trí ghi, cờ dừng | thread thu thập, worker, `main` | `ILock` + `ICondition` của module |
| Nội dung bản chụp | mọi thread đọc | không đổi sau khi công bố |
| Các `ICounterSource`, lần đọc CPU trước | chỉ thread thu thập | không cần |

```text
lặp:
	thu thập mọi nguồn, dựng bản chụp mới         // ngoài khóa, mỗi nguồn bọc try/catch riêng
	[khóa] đổi con trỏ ở ô cũ nhất, nhích vị trí; [nhả]   // bản cũ hủy ngoài khóa
	[khóa] chờ tới hạn kế tiếp hoặc tới khi Stop  // lần đầu min(1 s, chu kỳ), sau đó đúng chu kỳ
	Stop → thoát
```

- Trong khóa chỉ đổi hoặc chép con trỏ, không cấp phát (`history()` cấp chỗ cho kết quả trước khi lấy khóa): khóa lá như `FirmwareMgmt`. Command gọi `latest()` thẳng trên worker, **không cần `runBlocking`**.
- Hạn kế tiếp tính từ hạn trước (`steady_clock`), không trôi; đã trễ thì tính lại từ bây giờ, không chạy bù.
- Module giữ id của mình và chỉ chép `valid`, `value` theo vị trí. Nguồn trả sai kích thước thì cả nhóm đó không hợp lệ.
- Một nguồn lỗi không ảnh hưởng nguồn khác. Log WARN khi một nguồn chuyển từ tốt sang lỗi và INFO khi tốt lại, không log mỗi chu kỳ. Log tính theo nguồn: nguồn đang lỗi mà lỗi thêm counter khác thì không có dòng mới. Lượt đầu không xét, vì CPU chưa có hiệu; nguồn hỏng từ đầu được log ở lượt hai.
- Hết bộ nhớ (hoặc exception khác) khi dựng bản chụp: bỏ lượt đó, thử lại ở chu kỳ sau. Có một dòng WARN khi bắt đầu bỏ và một dòng INFO khi chạy lại. `seq` chỉ tăng khi công bố được, nên trong lịch sử nó luôn liên tục; khoảng cách thời gian thì xem `sampledAt`.
- `Stop()` đặt cờ và báo trong khóa, `join` ngoài khóa; chờ lâu nhất bằng một lượt đọc `/proc`. `Core` giữ bằng `shared_ptr`, destructor tự `join`, như `FwCore`.

### 4.5 Bản tin

Header 14 byte như mọi bản tin, big-endian.

**`PERF_GET` request `0x1301`:** không có VALUE, `Len = 0`; `Len` khác 0 thì `decode` lỗi và router bỏ gói. Hỏi là hỏi mọi counter, không lọc theo id: hiện chỉ có 3, đủ trần 64 cũng chỉ 653 byte VALUE.

**`PERF_GET` reply `0x2301`:** chỉ liệt kê counter **đang có giá trị**. `Len = 13 + 10 × count`, tối đa 653.

| Offset | Trường | Kiểu | Ý nghĩa |
|---|---|---|---|
| 0 | `seq` | u32 | Số thứ tự lần thu thập; 0 = chưa có mẫu nào, khi đó `count = 0` |
| 4 | `age_ms` | u32 | Mẫu lấy cách đây bao lâu, tính lúc dựng reply; kẹp ở giá trị lớn nhất; 0 khi `seq = 0` |
| 8 | `interval_ms` | u32 | Chu kỳ thu thập **cấu hình** ở server; không phải khoảng đo của CPU (số đầu tiên đo trên 1 giây) |
| 12 | `count` | u8 | Số counter trong reply, 0–64 (`kPerfReplyMaxEntries`) |
| 13 + 10i | `id` | u16 | Counter |
| 15 + 10i | `value` | u64 | Giá trị, theo đơn vị của id |

- **Không có cờ hợp lệ:** có mặt trong reply nghĩa là có giá trị. `count = 0` là reply bình thường, server vẫn trả lời (Lang chốt): chưa có mẫu nào (`seq = 0`), hoặc lượt mới nhất mọi nguồn đều lỗi (`seq > 0`). Trong giây đầu, reply chỉ có `ram_used` và `ram_total`.
- Client thấy thiếu counter thì không biết lý do (đọc lỗi hay server không có counter đó); lý do nằm ở log WARN của server.
- **Gửi tuổi mẫu, không gửi giờ của server:** đồng hồ thiết bị có thể sai hoặc nhảy. Client tự suy ra giờ lấy mẫu theo đồng hồ của mình.
- `seq` không đổi: cùng một mẫu. `seq` nhỏ đi: server đã khởi động lại. `age_ms` lớn hơn hai chu kỳ: thread thu thập đang kẹt.
- **Kiểm khi giải mã:** `count ≤ 64` (0 hợp lệ), `Len` đúng bằng công thức, không có id lặp; sai thì `decode` lỗi và router bỏ gói. Id lạ không phải lỗi: client bỏ qua, nhờ vậy server mới có thêm counter vẫn chạy với client cũ. Giá trị do `PerfPollCommand` kiểm (4.6), không phải `decode`.

### 4.6 Command và định tuyến

**Server, `PerfQueryCommand`:** `onStart` gọi `latest()`, đưa các mục `valid` vào reply, `CMD_STOP`. Trước mẫu đầu, `latest()` là bản `seq = 0` và vẫn được trả lời, với `count = 0`. `latest()` chỉ null khi module chưa `Init` hoặc đã `Reset`; khi đó không trả lời. Tính năng tắt thì server không đăng ký handler, client nhận timeout.

Đăng ký bằng `MessageRouter::registerCommand<PerfQueryCommand>` như các lệnh thiết bị, **không thêm trần riêng**: command chỉ sống một callback, không giữ gì, và số command chờ đã bị chặn bởi hàng đợi worker (10 000). `SlotPool` của firmware nằm trong `FwUpdateMessages.cpp`; muốn dùng chung phải tách ra file riêng. Nên để thành việc khác, áp cho cả lệnh thiết bị, nếu Tú thấy cần.

**Client, `PerfPollCommand(to, PerfPollConfig{periodMs = 60000, replyTimeoutMs = 2000}, callback)`:** theo mẫu `SamplePeriodicRequestCommand`.

| Sự kiện | Việc |
|---|---|
| `onStart`, `onTimeout` | **Đặt timer chu kỳ trước**, rồi gửi request trong try/catch. Gửi ném exception (hết bộ nhớ): báo `SendFailed`, chờ chu kỳ sau. Không đặt được timer, kể cả do exception: log ERROR, `CMD_STOP` |
| `onMessage` | Đúng kiểu reply: kiểm giá trị (dưới) rồi giao cho callback. Sai kiểu: báo `BadReply` |
| `onReplyTimeout`, gửi lỗi | Báo `Timeout` / `SendFailed`. Không gửi lại ngay, chờ chu kỳ sau |

`replyTimeoutMs` kẹp không quá nửa `periodMs` và không dưới 1 ms, nên mỗi lúc chỉ có một request chờ trả lời. Để 0 ở trường nào thì trường đó lấy mặc định.

Callback nhận `(PerfPollResult, const PerfPollSample&)`. `PerfPollResult` là `Ok`, `Timeout`, `SendFailed` hoặc `BadReply`; `PerfPollSample` có `seq`, `ageMs`, `intervalMs` và `values` (danh sách `CCMessage::PerfEntry{id, value}`), rỗng khi không phải `Ok`.

**Kiểm giá trị từ mạng** chỉ ở một chỗ này, trước khi gọi callback: giá trị vô lý thì bỏ khỏi danh sách, coi như counter vắng mặt. Đó là `cpu_usage` trên 10000; `ram_total = 0` hoặc `ram_used > ram_total` thì bỏ cả hai. App vì vậy chia lấy phần trăm được ngay khi có đủ hai số RAM.

Callback chạy **trên worker**: phải ngắn, không được chặn. Exception từ callback bị bắt và ghi log, để việc hỏi định kỳ không dừng âm thầm. App `client` chỉ in log (Lang chốt), mỗi lần một dòng qua `LogPrint`, nên có tiền tố của logger và vào cả file log nếu bật. Có số thì mức INFO, ví dụ `perf #12 (age 8 s): cpu 13.25 %, ram 812/3920 MiB`; không có thì mức WARN, ví dụ `perf: timeout`. Counter vắng mặt in `n/a`, ví dụ `cpu n/a, ram 812/3920 MiB`; RAM thiếu một trong hai số thì in `ram n/a`.

### 4.7 App và cấu hình

Cùng mục và cùng khóa trong file ini của từng app:

```ini
[performance]
enabled = true
interval_s = 30     ; server: chu kỳ thu thập, mặc định 30
                    ; client: chu kỳ hỏi, mặc định 60. Cả hai: 1..86400
```

Không có file ini hoặc không có mục này thì dùng mặc định: **bật** (Lang duyệt), server 30 giây, client 60 giây. Số chu kỳ lưu (16) nằm trong `PerfMgmtConfig`, chưa đưa ra file ini. Giá trị sai, hoặc **truyền file ini mà không đọc được**, thì log ERROR và tắt riêng chức năng này, app vẫn chạy (như `[fwupdate]`). `client --fw` không chạy phần hỏi counter và không đăng ký bản tin này.

Chu kỳ ngắn nhất qua file ini là 1 giây. `PerfMgmtConfig::intervalMs` tính bằng ms và không có trần dưới: ai gọi `Init` trực tiếp phải tự chọn số hợp lý.

**Thứ tự trong `server.cpp`:** `Init` sau `MessageRouter::Init`, trước `openUdp`. Dừng, cả ở nhánh thoát sớm:

`MessageRouter::Stop` → `FirmwareMgmt::Stop` → **`PerformanceMgmt::Stop`** → `WorkerManagement::Shutdown` → `MessageRouter::Close` → `FirmwareMgmt::Reset` → **`PerformanceMgmt::Reset`** → `LogClose`.

Client không có module, thứ tự dừng không đổi: `Shutdown()` hủy command.

## 5. Ảnh hưởng

- **Tương thích:** chỉ thêm. Client cũ không bị ảnh hưởng; client mới với server cũ thì chỉ thấy timeout mỗi phút.
- **Build:** thêm vào `SUBDIRS` và `PLATFORM_DIRS`. Tên file `.cpp` mới không trùng module khác, vì mọi `.o` nằm chung một thư mục.
- **Hiệu năng:** bốn lần đọc file `/proc` mỗi phút; lịch sử 16 bản chụp với 3 counter ước tính vài KB. Chưa đo.
- **Bảo mật (G5 như cũ):** không xác thực. Ai gửi được gói tới server đều đọc được tải CPU, RAM. Hiện chỉ nghe `127.0.0.1`. Reply tối đa 667 byte cho request 14 byte: khi mở cổng ra ngoài thì có thể bị lợi dụng để khuếch đại lưu lượng qua địa chỉ giả, phải xử lý cùng G5.
- **Tài liệu:** `ARCHITECTURE.md` §2, §3, §4.5, §4.7, mục mới §4.10, §6; `DESIGN-worker-event.md` §5.5, §6, §7.

### Kế hoạch test: 19 ca

Không phụ thuộc `/proc` thật: hai nguồn nhận đường dẫn file ở constructor, test đưa file mẫu; module nhận nguồn giả qua `sources` và chu kỳ ngắn, test chờ `seq` tăng.

| Ca | Kiểm |
|---|---|
| `perf_cpu_from_two_reads` | Lần đầu không hợp lệ; lần hai đúng số; `guest` không bị tính hai lần |
| `perf_cpu_odd_input` | `iowait` giảm, bộ đếm không tăng hoặc lùi, tổng tràn và hiệu quá lớn, đọc lỗi rồi tốt lại, file thiếu hoặc sai dạng |
| `perf_mem_values` | Đúng hai số; thiếu `MemAvailable` hoặc lớn hơn `MemTotal` thì không hợp lệ |
| `perf_real_proc_smoke` | Đọc `/proc` thật: hợp lệ, trong khoảng cho phép |
| `perfmgmt_init_rejects_bad_config` | Trùng id, quá 64, `Init` hai lần; `latest()` rỗng trước `Init` và sau `Reset` |
| `perfmgmt_collects_periodically` | `seq` tăng, thứ tự counter cố định, lần hai đến sớm |
| `perfmgmt_source_failure_isolated` | Một nguồn ném exception, nguồn kia vẫn đúng; tốt lại thì hợp lệ lại. Nguồn đổi kích thước hoặc id: cả nhóm không hợp lệ, hoặc id của module giữ nguyên |
| `perfmgmt_snapshot_immutable` | Bản chụp đang giữ không đổi khi có mẫu mới và sau `Reset` |
| `perfmgmt_history_keeps_last_16` | Sau hơn 16 lượt: còn đúng 16, bản cũ nhất bị bỏ, từ cũ tới mới, `seq` liên tục, bản cuối là `latest()` |
| `perfmgmt_history_size_and_empty` | Rỗng trước mẫu đầu, trước `Init`, sau `Reset`; chưa đủ thì trả đúng số đang có; cỡ 1 và cỡ 0 (mặc định) |
| `perfmgmt_stop_is_fast` | Chu kỳ 30 s, `Stop()` xong dưới 1 s, kể cả gọi ngay sau `Init`; gọi hai lần được; `Init` lại được |
| `perfmgmt_latest_while_collecting` | Nguồn bị giữ: `latest()` và `history()` trả ngay. Nhiều thread đọc (cho tsan) |
| `perf_msg_roundtrip` | Đúng từng byte; 0, 3 và 64 counter; id lạ không làm lỗi |
| `perf_msg_rejects_bad_length` | Thiếu, thừa byte, `count` 65, `count` không khớp `Len`; id lặp; request có `Len` khác 0 |
| `perf_query_replies_latest` | Qua UDP: đúng số, `age_ms` tăng; trước mẫu đầu thì `seq = 0`, `count = 0`; lượt đầu có RAM, chưa có `cpu_usage`; không còn command nào sống |
| `perf_query_omits_failed_counter` | Nguồn từ tốt sang lỗi: counter vắng mặt, không phải giá trị cũ; mọi nguồn lỗi: `seq > 0`, `count = 0`; tốt lại thì có mặt lại |
| `perf_query_off_no_reply` | Tính năng tắt: client nhận `Timeout` |
| `perf_poll_periodic` | Hỏi đúng chu kỳ; server im rồi có lại thì vẫn hỏi tiếp; callback ném exception không làm dừng; gửi lỗi rồi hồi phục; reply sai kiểu; giá trị vô lý bị bỏ khỏi danh sách; `Shutdown` khi đang chờ reply |
| `perf_config_ini` | Mặc định, giá trị đúng, giá trị sai, không có mục |

**Kết quả tại `f9ac5da`** (Vân chạy trong WSL, theo thân commit):

| Lượt | Kết quả |
|---|---|
| 19 ca `perf*` | plain 19/19, asan 19/19, tsan 5 lần không lỗi |
| Đủ bộ `test`, `asan`, `tsan` | mỗi bản 339 đạt, 0 lỗi |
| `apps-check`, `demo` | đạt |
| Chạy tay `demo_server`, `demo_client`, chu kỳ 2 s | dòng đầu `cpu n/a`, sau đó đủ số; tắt ở server thì `perf: timeout` |

**Chưa có ca tự động:** thứ tự `Init` và dừng trong `server.cpp`; `client --fw` không hỏi counter.

## 6. Kế hoạch chuyển đổi

Làm trên `main`, mỗi commit build và test được. Quay lui bằng `git revert`.

| # | Nội dung | Ai | Commit |
|---|---|---|---|
| 1 | Module (gồm `PerfCounterIds.h`), hai nguồn, Makefile; 12 ca đầu. Chưa ai gọi | Hưng, Vân | `32828b9` |
| 2 | Bản tin (gồm `PerfMsgIds.h`), hai command, `PerfMessages`, cấu hình, `server.cpp`, `client.cpp`; 7 ca sau | Long, Vân | `f9ac5da` |
| 3 | `ARCHITECTURE.md`, `DESIGN-worker-event.md`, tài liệu này | Dũng | commit chứa bản này |

**Chỗ Tú nên soi:**

1. Thread thu thập: mọi đường ra khi exception hoặc hết bộ nhớ; `Stop()` trước mẫu đầu; `Core` bị hủy khi `Init` lỗi giữa chừng.
2. Khóa: có chỗ nào đọc file, ghi log hoặc hủy bản chụp cũ khi đang giữ khóa không.
3. Phép tính CPU: tràn số, chia cho 0, bộ đếm lùi.
4. Giải mã reply: `count` và `Len` từ mạng. Không có trần riêng cho `PERF_GET` có chấp nhận được không.
5. `PerfPollCommand`: có đường nào làm nó dừng âm thầm không.

## 7. Review

### 7.1 Thiết kế (Tú)

**Đạt có điều kiện, 25/12/2026, P1–P8, không có mức Cao, không cần đọc lại.** Đồng ý và đã sửa cả tám.

| P# | Mức | Vấn đề | Đã xử lý |
|---|---|---|---|
| P1 | TB | `PerfPollCommand` dừng âm thầm khi gửi ném exception | Đặt timer trước, gửi trong try/catch (4.6) |
| P2 | Thấp | Thời hạn bằng chu kỳ thì có hai request cùng chờ | Kẹp ở nửa chu kỳ (4.6) |
| P3 | Thấp | Phép tính CPU trên số không dấu có thể lùi hoặc tràn | So trước khi trừ; tràn thì không hợp lệ (4.2) |
| P4 | Thấp | Nguồn có thể đổi kích thước hoặc id | Module chỉ chép `valid`, `value`; sai kích thước thì cả nhóm không hợp lệ (4.3, 4.4) |
| P5 | Thấp | Chưa rõ `latest()` trước mẫu đầu | `Init` công bố bản `seq = 0`, `values` rỗng; reply có `count = 0` (4.3, 4.6) |
| P6 | Thấp | Request có `Len` khác 0 | Bỏ gói (4.5) |
| P7 | Thấp | Giá trị trong reply không tin cậy; callback chạy ở đâu | `PerfPollCommand` kiểm trước callback, giá trị vô lý thì bỏ counter đó; callback chạy trên worker (4.6) |
| P8 | Thấp | `interval_ms` không phải khoảng đo CPU; đọc lỗi thì sao | Ghi rõ nghĩa (4.5); đọc lỗi thì bỏ lần đọc trước (4.2) |

### 7.2 Code (Tú: H, J; Dũng: G, L)

Cả hai commit **Đạt**, không có mức Cao. Commit 2 đạt sau khi sửa L1.

| Mã | Commit | Vấn đề | Xử lý |
|---|---|---|---|
| H1 | 1 | Bỏ lượt mà không có log | Sửa: WARN khi bắt đầu bỏ, INFO khi chạy lại (4.4) |
| H2 | 1 | Module không có trần dưới cho chu kỳ | File ini nhận từ 1 giây (4.7) |
| H3, G2 | 1 | Lượt bị bỏ trước khi đọc CPU thì số kế tiếp trải hai chu kỳ | Ghi tài liệu (4.2) |
| G1 | 1 | Header chưa nói `Init` lại phải sau `Reset()` và chỗ gọi khi dừng | Sửa comment |
| J1, L1 | 2 | Client dùng `printf`, không vào file log | Sửa: `LogPrint` (4.6) |
| J2 | 2 | App hạ `setMaxMsgSize` dưới cỡ reply thì `encode` lỗi, server im lặng, chỉ có log DEBUG (`PerfQueryCommand.cpp`); hiện không gặp (reply tối đa 667 byte, trần mặc định 2048) | Giữ, backlog X29 |
| L2 | 2 | Tắt ở client thì không có dòng nào | Sửa: một dòng INFO |
| L3 | 2 | Thiếu ca `perf_poll_periodic` lúc review | Đã có |

## 8. Quyết định của Lang (PO)

**Đã chốt, 25/12/2026:**

1. CPU và RAM tính cho toàn máy.
2. Lưu 16 chu kỳ gần nhất; chu kỳ thu thập 30 giây.
3. Reply gửi client chỉ mang giá trị mới nhất.
4. Phía client tạm thời chỉ in log.
5. Counter chưa lấy được giá trị thì không có trong reply. Server vẫn trả lời, reply có thể rỗng (`count = 0`).
6. Id counter tách khỏi `PerfMsgIds.h`, chuyển vào `performancemgmt` (chốt khi xem sơ đồ lớp): "Đồng ý tách, id counter chuyển vào performancemgmt".

Kèm điểm 5, `[GIẢ ĐỊNH của Quân, đã báo Lang]`: lượt mới nhất đọc lỗi thì counter vắng mặt, không gửi lại giá trị cũ.

**Lang duyệt cả bốn câu, 25/12/2026 (QĐ-063):** "Duyệt cả 4 câu, Dũng sửa xong thì bắt đầu code". Sau đó: "Sửa xong chưa code vội nhé, đưa tôi xem class diagram": Lang đã xem sơ đồ lớp, chốt điểm 6 rồi cho code.

| # | Đã duyệt |
|---|---|
| 1 | Module riêng, thread riêng và cặp bản tin mới `0x1301`/`0x2301`, phương án (b) |
| 2 | CPU là trung bình trong chu kỳ 30 giây; RAM đang dùng là `MemTotal − MemAvailable` |
| 3 | Mặc định bật ở cả server và client, kể cả khi không có file ini. Hệ quả đã nêu: client mới gặp server cũ in một dòng timeout mỗi phút; ai gửi được gói tới server đều đọc được tải của máy |
| 4 | Client hỏi mỗi 60 giây; lịch sử 16 chu kỳ chưa gửi cho client |
