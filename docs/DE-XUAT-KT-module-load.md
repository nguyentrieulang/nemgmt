# Đề xuất kiến trúc hệ thống: mỗi chức năng một hàm load

| | |
|---|---|
| Mã | KT-20261225-03 |
| Người viết | Dũng |
| Ngày | 25/12/2026 |
| Liên quan | Yêu cầu của Lang 25/12/2026 khi đọc `server.cpp`; QĐ-059 (thiết kế theo layer) |
| Code nền | `main` tại `515043f` |
| Mức | M4 |
| Trạng thái | **Lang duyệt 25/12/2026 (QĐ-066). Đã code:** `7d4d49f`, `be3fb1b`, `c72aee6`. `21eb661` (tài liệu). Lang duyệt cuối 25/12/2026 (QĐ-067) |

`[GIẢ ĐỊNH]` là chỗ đội tự chọn, Lang sửa được.

## 1. Bối cảnh

**Yêu cầu của Lang:** `startFwUpdate` và `startPerf` trong `server/server.cpp` "bản chất là hàm Load cho từng mô đun, bao gồm cả thông tin cấu hình". Mỗi chức năng nên có một hàm, đầu vào là cấu hình, hàm tự cài đặt và load luôn.

**Lang đã chốt (25/12/2026):**

1. Hàm load nằm ở layer trên cùng của chức năng, tức `messaging`. Hai module `firmwaremgmt`, `performancemgmt` không include `messaging` hay `command`. Có hàm dừng tương ứng.
2. `FileFirmwareStore` chuyển vào platform làm kho mặc định; app vẫn đưa kho riêng vào được.
3. Đầu vào là struct; đọc file ini là hàm riêng.
4. Callback `requestRestart` là **tùy chọn** (4.5).

### 1.1 Hiện trạng

```mermaid
flowchart TB
  subgraph APP["server/ (app)"]
    M["main"]
    SF["startFwUpdate<br/>mở kho, tính cỡ khối, Init,<br/>đăng ký, Reset khi hỏng"]
    SP["startPerf<br/>Init, đăng ký, Reset khi hỏng"]
    CF["FwAppConfig.h<br/>đọc [fwupdate]"]
    FS["FileFirmwareStore<br/>kèm stub_apply của demo"]
  end
  CP["include/app_perf_config.h<br/>đọc [performance]"]
  subgraph PF["platform"]
    MS["messaging<br/>registerFwSession, registerPerfResponder"]
    FM["firmwaremgmt"]
    PM["performancemgmt"]
  end
  M --> SF
  M --> SP
  M --> CF
  M --> CP
  SF --> FS
  SF --> FM
  SF --> MS
  SP --> PM
  SP --> MS
```

App phải biết cách lắp từng chức năng: tạo gì trước, đăng ký gì, hỏng thì gỡ ra sao. App thứ hai muốn dùng firmware phải chép lại khoảng 35 dòng này cùng cả `FileFirmwareStore`.

### 1.2 Đích

```mermaid
flowchart TB
  subgraph L0["Layer app"]
    M["main: cấu hình, thứ tự dừng,<br/>cách khởi động lại"]
    DS["Kho riêng của app (nếu có)"]
  end
  subgraph L1["Layer messaging"]
    RD["FirmwareIni, PerformanceIni<br/>đọc ini ra struct"]
    LD["FirmwareFeature, PerformanceFeature<br/>load, stop, unload"]
    RT["FwUpdateMessages, PerfMessages<br/>định tuyến, như cũ"]
  end
  L2["Layer command, như cũ"]
  subgraph L3["Layer module"]
    FM["FirmwareMgmt"]
    PM["PerformanceMgmt"]
  end
  subgraph L4["Layer kho lưu, nguồn số liệu"]
    IS["IFirmwareStore"]
    FS["FileFirmwareStore<br/>kho mặc định"]
    CS["ICounterSource và hai nguồn"]
  end
  M --> RD
  M --> LD
  M -->|"restartRequested()"| FM
  LD --> RT
  LD -->|"Init, Stop, Reset"| FM
  LD -->|"Init, Stop, Reset"| PM
  LD -->|"tạo khi app không đưa kho"| FS
  RT --> L2
  L2 --> FM
  L2 --> PM
  FM --> IS
  FS -.-> IS
  DS -.-> IS
  PM --> CS
```

| Layer | Làm | Không làm |
|---|---|---|
| App | chọn cấu hình, gọi load, giữ thứ tự dừng, tự khởi động lại | không gọi `Init`, `register…` của từng chức năng |
| `messaging`, phần load (file riêng) | lắp ráp: chọn kho, `Init` module, đăng ký bản tin, gỡ khi hỏng | không giữ trạng thái nghiệp vụ, không áp luật firmware |
| `messaging`, phần đọc ini (file riêng) | đọc một mục ini, kiểm giá trị, điền struct | không load gì |
| `messaging`, phần định tuyến | như cũ | không include phần load |
| `command` | như cũ | không thấy hàm load |
| `firmwaremgmt`, `performancemgmt` | như cũ; `firmwaremgmt` giữ thêm cờ "cần khởi động lại" | không include `messaging`, `command`; `FirmwareMgmt.cpp` không include `FileFirmwareStore.h` |

### 1.3 Luồng chính

```mermaid
sequenceDiagram
  participant A as main
  participant I as FirmwareIni
  participant L as FirmwareFeature
  participant S as FileFirmwareStore
  participant F as FirmwareMgmt
  participant R as FwUpdateMessages

  A->>I: readFirmwareIni(path, cfg)
  A->>L: loadFirmware(cfg)
  L->>S: tạo, open()
  L->>F: Init()
  L->>R: registerFwSession()
  alt đăng ký hỏng
    L->>F: Reset()
    L-->>A: kFailed
  else
    L-->>A: kOn
  end
  loop vòng chính
    A->>F: restartRequested()
  end
  A->>A: MessageRouter::Stop()
  A->>L: stopFirmware()
  L->>F: Stop()
  A->>A: Shutdown(), Close()
  A->>L: unloadFirmware()
  L->>F: Reset()
```

## 2. Vì sao đây là thay đổi kiến trúc mức hệ thống

- [x] Ranh giới module và phụ thuộc: `messaging` thêm phụ thuộc `performancemgmt`, `ini` và kho file; `firmwaremgmt` thêm phụ thuộc `utils` (CRC-32)
- [x] Thêm/tách thành phần: hai bộ load, hai hàm đọc ini; `FileFirmwareStore` từ app vào platform
- [x] Cấu trúc build: thư viện có thêm file; **`SUBDIRS` không đổi**
- [x] Tài liệu kiến trúc: `ARCHITECTURE.md` §3, §4.7, §4.9, §4.10, §6; `DESIGN-worker-event.md` §5.5. Định nghĩa layer `messaging` rộng hơn: thêm lắp ráp và đọc cấu hình. `AGENTS.md` §3 đang ghi "layer bản tin chỉ phân tích và định tuyến" (câu 5, mục 8)
- [ ] Mô hình luồng, tiến trình, transport, định dạng bản tin: không đổi

## 3. Các phương án

| Phương án | Ưu | Nhược |
|---|---|---|
| (a) Giữ nguyên | Không tốn gì | App nào cũng phải chép phần lắp ráp |
| **(b) Hàm load ở `messaging`** (Lang chốt) | App còn một lời gọi mỗi chức năng; module vẫn sạch theo QĐ-059 | `messaging` thêm vai lắp ráp, nên phải tách file để phần định tuyến không phình |
| (c) `Init` của module tự đăng ký bản tin | Một hàm, đúng chỗ người đọc tìm | Module phải include `messaging`: đảo chiều phụ thuộc, trái QĐ-059 |
| (d) Hàm load ở thư mục riêng phía trên `messaging`, ví dụ `platform/feature/` | Đúng QĐ-059 hơn: `messaging` chỉ còn định tuyến | Thêm một module và đổi `SUBDIRS`. Lang đã chốt đặt ở `messaging`; phần load nằm ở file riêng nên sau này tách ra dễ |
| (e) Như (b), nhưng một cặp `stopFeatures()`, `unloadFeatures()` chung cho mọi chức năng | App bớt hai lời gọi, thêm chức năng không phải sửa phần dừng | Phải có nơi ghi nhớ chức năng nào đang bật, và app không thấy mình đang dừng gì. Mới có hai chức năng nên chưa đáng |

**Khuyến nghị: (b)**, như Lang đã chốt.

## 4. Thiết kế chi tiết

### 4.1 Hàm load

`platform/messaging/FirmwareFeature.h/.cpp`, `PerformanceFeature.h/.cpp`, và `FeatureLoad.h` cho kiểu trả về chung.

```cpp
namespace CCMessaging {
	enum class LoadResult : uint8_t { kOn, kOff, kFailed };   // kOff: enabled is false

	struct FirmwareConfig {
		bool enabled = true;
		CCFirmware::FileFirmwareStoreConfig file;   // the default store; not used if module.store is set
		CCFirmware::FwMgmtConfig module;            // store, random32: filled in by loadFirmware if empty
		CCCommand::FwSessionTiming timing;
		FwRouteLimits limits;
	};
	// Main thread. After WorkerManagement::Init and MessageRouter::Init, before opening an endpoint.
	// Never throws. kFailed (reason logged): this call left no module running. Handlers it had already
	// registered stay in the router and are harmless.
	LoadResult loadFirmware(FirmwareConfig cfg);
	void stopFirmware();      // between MessageRouter::Stop() and WorkerManagement::Shutdown()
	void unloadFirmware();    // after MessageRouter::Close()

	struct PerformanceConfig {
		bool enabled = true;
		CCPerformance::PerfMgmtConfig module;
	};
	LoadResult loadPerformance(PerformanceConfig cfg);   // same rules
	void stopPerformance();
	void unloadPerformance();
}
```

`loadFirmware` làm lần lượt:

1. `enabled = false` thì trả `kOff`.
2. Không có blocking pool thì `kFailed`. App hiện tự kiểm `blockingThreads`; hàm load không thấy cấu hình worker, nên thêm `WorkerManagement::hasBlockingPool()`.
3. `module.random32` trống thì dùng `secureRandom32`. `module.chunkMax` hạ theo `MessageRouter::maxMsgSize()`; dưới mức tối thiểu thì `kFailed`.
4. `module.store` trống thì tạo `FileFirmwareStore` và `open()`. Trần kích thước ảnh chỉ đặt ở `module.maxImageSize`; hàm load chép nó đè lên `file.maxImageSize`, header ghi rõ. Trường sau vẫn còn vì kho dùng độc lập được. App đưa kho riêng thì kho đó phải mở sẵn.
5. Gọi `FirmwareMgmt::Init`, rồi `registerFwSession`. Đăng ký hỏng thì `Reset()`.

**Gọi load hai lần:** `Init` từ chối lần hai và hàm trả `kFailed`, nhưng **không** `Reset()`. Chỉ `Reset()` khi chính lần gọi này đã `Init` được, nếu không sẽ gỡ mất chức năng đang chạy. `loadFirmware` kiểm "đã `Init`" (hàm mới `FirmwareMgmt::initialised()`) **trước** khi tạo kho, để không mở thư mục mà phiên đang chạy dùng.

**Hàm load không ném exception.** Hết bộ nhớ sau `Init` thì bắt lại, `Reset()` rồi trả `kFailed`; `loadPerformance` cũng vậy. Code hiện nay trong `server.cpp` thiếu chỗ này: exception thoát ra `main`.

**Khi `kFailed`,** module không còn chạy, nhưng handler đã đăng ký vẫn nằm trong router vì router không có hàm gỡ. Vô hại: gói firmware được trả lời `kBusy`, gói hỏi counter không được trả lời.

`stop…` và `unload…` khi chưa load thì không làm gì.

### 4.2 Dừng: vẫn hai pha

Không gộp được `stop` và `unload` của firmware:

- `Stop()` phải đứng **trước** `Shutdown()`. `Shutdown()` chờ job đang chạy trong pool, nên phải hủy việc kiểm CRC trước.
- `Reset()` phải đứng **sau** `Shutdown()`. Gọi sớm rồi `Init()` lại thì hai thao tác kho có thể chồng nhau.

Performance gộp được về mặt kỹ thuật, nhưng giữ hai pha cho giống nhau. Thứ tự dừng hiện nay không đổi; app chỉ đổi tên hàm gọi.

### 4.3 Kho file

`FileFirmwareStore.h/.cpp` chuyển vào **`platform/firmwaremgmt/`**, namespace `CCFirmware`. Cách đặt này giống hai nguồn `/proc` nằm trong `performancemgmt`. Không cần thư mục build mới.

- **Phụ thuộc mới:** `utils/crc32.h`, và hàm đọc/ghi version dạng chữ. Hàm này đang ở `include/fw_app_version.h`, chuyển thành `platform/message/FwVersion.h` cạnh `fwVersion()`.
- **Tách phần demo.** `stub_apply` có bốn giá trị:

| Giá trị | Nay ở | Chuyển tới |
|---|---|---|
| `ok` | kho | là hành vi duy nhất của kho |
| `keep_old` | kho | `server/`: một lớp bọc `IFirmwareStore`, `apply()` trả thành công mà không đổi gì |
| `no_restart`, `exit` | `server.cpp` | `server/`: `main` quyết khi thấy cờ cần khởi động lại |

- **Khóa ini:** `stub_apply` rời mục `[fwupdate]`, sang mục riêng của demo `[fwdemo] apply = …`, do `server` tự đọc. File ini cũ còn `stub_apply` trong `[fwupdate]` thì `server` log ERROR, chỉ sang mục mới, và **tắt firmware** `[GIẢ ĐỊNH của Quân]`: không chạy bằng hành vi mà người vận hành không chọn. `readFirmwareIni` của platform không biết khóa này, chỉ coi là khóa lạ (WARN).
- **Thư mục mặc định** `/var/tmp/ccfw` và version 1.0.0 vẫn do `server` đặt. Trong platform, `dir` rỗng là lỗi: thư viện không tự chọn chỗ ghi.
- **Tín hiệu `SIGXFSZ`:** kho dựa vào việc app bỏ qua tín hiệu này. Hàm load không tự đổi tín hiệu của tiến trình, header ghi rõ để app làm.

- **Một tiến trình một thư mục:** header ghi rõ. Khóa thư mục bằng `flock` để backlog.

⚠️ **Kho này chỉ ghi file, không cài gì vào máy.** Thiết bị thật quên đưa kho riêng thì sẽ hỏng theo cách khó thấy:

1. `apply()` chỉ đổi file `running.version`. Khởi động lại xong, server báo version mới và client kết luận **`Upgraded`**, trong khi máy vẫn chạy bản cũ.
2. Gửi lại version đó thì bị từ chối vì trùng, gửi version thấp hơn thì bị từ chối vì cũ. Chỉ còn cách phát hành version cao hơn, hoặc sửa file trên máy.

Vì vậy:

- `loadFirmware` log WARN khi dùng kho mặc định.
- Kho log WARN ở **mỗi** lần `apply()`: "files only, nothing is installed".
- `FileFirmwareStore.h` và `FirmwareConfig` ghi rõ điều này.

### 4.4 Đọc ini

```cpp
// Absent section or key: the value is kept. false (reason logged, nothing changed): the file cannot be
// read or a value is invalid; the caller must not load the feature.
bool readFirmwareIni(const std::string& path, FirmwareConfig& cfg);                          // [fwupdate]
bool readPerformanceIni(const std::string& path, bool& enabled, uint32_t& intervalMs);       // [performance]
```

- File `platform/messaging/FirmwareIni.h/.cpp`, `PerformanceIni.h/.cpp`. Platform đã có tiền lệ là `loadWorkerConfig` trong `platform/worker`.
- Hàm thứ hai nhận hai biến rời vì `client` cũng dùng, với mặc định 60 giây.
- Phần mở file, tìm mục, đọc số và bool đang lặp ở ba nơi. Gom vào `platform/ini/IniSection.h`, chỉ có header. `app_log_config.h` giữ nguyên hành vi, dùng lại các hàm này.

### 4.5 Khởi động lại sau khi nâng cấp (Lang chốt: callback tùy chọn)

**Platform không bao giờ tự khởi động lại**, dù có callback hay không. Thứ tự dừng thuộc `main`, cách khởi động lại thuộc thiết bị. Module chỉ báo "cần khởi động lại" bằng hai cách:

- **Cờ**, luôn có: `static bool FirmwareMgmt::restartRequested()`, gọi từ thread nào cũng được. Nghĩa của cờ: **đã có phiên xin khởi động lại** kể từ `Init`. Header ghi: app phải hỏi thường xuyên và thấy cờ thì khởi động lại ngay, vì để lâu thì cờ có thể còn bật trong lúc một START mới đang ghi ảnh.
- **Callback** `requestRestart`, nếu app đặt: gọi một lần mỗi phiên, trên worker, chỉ được đánh thức hoặc bật cờ của app. Dành cho app có vòng sự kiện riêng.

**Không đặt callback và cũng không hỏi cờ thì không có khởi động lại.** Khi đó, theo code hiện nay với thời gian mặc định:

| Lúc | Chuyện xảy ra |
|---|---|
| APPLY xong | Ảnh mới đã ghi vào kho, client đã nhận OK. Bản đang chạy vẫn là bản cũ |
| khoảng 0,5 giây sau | Module bật cờ, log WARN |
| khoảng 120 giây sau APPLY | Client hỏi STATUS thấy version cũ và `boot_id` cũ, kết luận **`NotRebooted`** (ca `fw_app_udp_no_restart`), `client --fw` thoát mã 2 |
| khoảng 150 giây sau APPLY | Server log ERROR "image applied but no restart happened", phiên chuyển sang lỗi |
| Lần khởi động sau, vì lý do bất kỳ | Với kho file, server chạy với version mới, vì `running.version` đã ghi từ lúc APPLY |

**Cờ được xóa khi nào:** chỉ khi `Reset()`, tức `unloadFirmware()`. Phiên hỏng sau 150 giây hay một START mới đều không xóa, vì ảnh đã ghi vẫn cần khởi động lại. Do đó đây là cờ mới, không dùng lại `restartAsked` có sẵn: cờ đó tính theo phiên và bị xóa khi có START mới. `main` phải đọc cờ trước khi `unloadFirmware()`. Sau `Stop()` thì module không bật cờ và không gọi callback. Code hiện chỉ kiểm điều này ở `release()`; **phải thêm vào `requestRestart()`**, nếu không timer nổ trong lúc dừng vẫn bật được.

**Log:** có, một dòng WARN mỗi phiên khi cần khởi động lại mà không có callback. Code hiện đã có dòng "no restart hook set"; đổi lời thành "restart needed, no callback set: the app must check restartRequested()". App hỏi cờ đúng cách cũng thấy dòng này, chấp nhận được vì mỗi lần nâng cấp chỉ có một dòng.

### 4.6 `server.cpp` sau khi đổi

`server` dùng cờ, không đặt callback. `demo` là cấu hình `[fwdemo]`; `readFwDemoIni` trả false khi giá trị sai hoặc khi thấy `stub_apply` cũ; `report` in dòng ON/off/DISABLED như hiện nay. Lớp bọc `keep_old` được gắn vào `fw.module.store` khi demo cần.

```cpp
CCMessaging::FirmwareConfig fw;
fw.file.dir = "/var/tmp/ccfw";
fw.file.defaultVersion = CCMessage::fwVersion(1, 0, 0);
CCMessaging::PerformanceConfig perf;
const bool fwOk = ini == nullptr || (CCMessaging::readFirmwareIni(ini, fw) && readFwDemoIni(ini, demo));
const bool perfOk = ini == nullptr
	|| CCMessaging::readPerformanceIni(ini, perf.enabled, perf.module.intervalMs);
// ... WorkerManagement::Init, MessageRouter::Init, as before ...
report("firmware update", fwOk ? CCMessaging::loadFirmware(std::move(fw)) : LoadResult::kFailed);
report("performance monitoring", perfOk ? CCMessaging::loadPerformance(std::move(perf)) : LoadResult::kFailed);
// ... openUdp, then:
while (!gStop.load() && !(CCFirmware::FirmwareMgmt::restartRequested() && demo.acceptsRestart())) sleep(1);
const bool restart = !gStop.load() && demo.restarts();   // false for apply = exit
stopAll();        // one function of server.cpp, also used when the port is busy
```

```cpp
void stopAll() {
	CCMessaging::MessageRouter::Stop();
	CCMessaging::stopFirmware();
	CCMessaging::stopPerformance();
	CCWorker::WorkerManagement::Shutdown();
	CCMessaging::MessageRouter::Close();
	CCMessaging::unloadFirmware();
	CCMessaging::unloadPerformance();
	CCLog::LogClose();
}
```

Phần `execv` giữ nguyên, kể cả luật Ctrl+C thắng khởi động lại.

## 5. Ảnh hưởng

- **Tương thích:** không bỏ API công khai nào của platform. `FirmwareMgmt::Init/Stop/Reset`, `PerformanceMgmt::Init/Stop/Reset`, `registerFwSession`, `registerPerfResponder` vẫn public: test dùng trực tiếp, và app cần lắp khác vẫn gọi được. Không đổi bản tin.
- **Cấu hình:** chỉ `stub_apply` đổi chỗ (4.3); sửa mẫu `server/fw.example.ini`.
- **File bị chuyển hoặc bỏ (G4):**

| File cũ | Thành |
|---|---|
| `server/FileFirmwareStore.h/.cpp` | `platform/firmwaremgmt/FileFirmwareStore.h/.cpp` |
| `server/FwAppConfig.h` | `platform/messaging/FirmwareIni.h/.cpp`; phần demo ở `server/FwDemo.h` |
| `include/app_perf_config.h` | `platform/messaging/PerformanceIni.h/.cpp` |
| `include/fw_app_version.h` | `platform/message/FwVersion.h` |

- **Build:** Makefile của từng module tự gom `*.cpp`, không phải sửa. `tests/Makefile`: bỏ `FileFirmwareStore.cpp` ở `APP_SRCS`, `DEMO_SERVER_SRCS` và `apps-check`.
- **`client`:** đổi include và hàm đọc ini. `startPerfPoll` giữ ở app `[GIẢ ĐỊNH: Lang chỉ nói phía server]`.
- **Bảo mật (G5 như cũ):** luật mở thư mục và quyền file của kho giữ nguyên khi chuyển.

### Kế hoạch test

**Sửa, không đổi điều kiểm:** 7 ca `fw_file_*`, 3 ca `fw_app_udp_*` (chuyển sang gọi `loadFirmware`), `perf_config_ini`. Ca `fw_file_store_keep_old` kiểm lớp bọc của demo. `make -C tests app-run` phải đạt với cùng các dòng in ra.

**Thêm 9 ca:**

| Ca | Kiểm |
|---|---|
| `load_fw_default_store` | Chỉ cho `dir`: `kOn`, trả lời STATUS qua UDP, có WARN kho mặc định |
| `load_fw_custom_store` | Kho của app được dùng, không tạo thư mục nào |
| `load_fw_off_and_failures` | `enabled = false`; `dir` rỗng; không có pool; khối quá nhỏ: đúng kết quả, module chưa `Init`, load lại sau đó được |
| `load_fw_twice` | Load lần hai khi phiên đầu đang nhận ảnh: `kFailed`, kho không bị mở lại, phiên đầu vẫn chạy tới xong |
| `load_fw_restart_flag` | Không callback: cờ bật sau APPLY, đúng một WARN, còn nguyên khi phiên hỏng và khi có START mới, tắt sau `unloadFirmware`. Có callback: gọi đúng một lần, cờ vẫn bật. Timer nổ sau `stopFirmware()`: không cờ, không callback |
| `load_fw_stop_during_verify` | Dừng theo thứ tự ở 4.6 khi đang kiểm CRC: xong nhanh |
| `load_perf_on_off_twice` | Ba kết quả của `loadPerformance`; client nhận counter qua UDP |
| `load_stop_without_load` | `stop…`, `unload…` khi chưa load, và gọi hai lần |
| `load_fw_ini` | `[fwupdate]` ra đúng struct; giá trị sai thì struct không đổi. `[fwdemo]` đủ bốn giá trị; `stub_apply` cũ trong `[fwupdate]` thì hàm đọc của demo trả false |

Theo mức M4: chạy plain, asan, tsan 5 lần trên các ca `load_*`, `fw*`, `perf*`; `apps-check`, `demo`, `app-run`; đủ bộ một lượt khi xong.

## 6. Kế hoạch chuyển đổi

Làm trên `main`, mỗi commit build và test được. Quay lui bằng `git revert`.

| # | Nội dung | Ai | Commit |
|---|---|---|---|
| 1 | `git mv` `FileFirmwareStore` và `FwVersion.h` vào platform, tách phần demo, WARN ở `apply()`, `fw.example.ini`, `tests/Makefile` | Long, Vân | `7d4d49f` |
| 2 | Hàm load, hàm đọc ini, `hasBlockingPool()`, `initialised()`, `restartRequested()`, `requestRestart()` kiểm `stopped`; 9 ca mới. App chưa dùng | Long, Hưng, Vân | `be3fb1b` |
| 3 | `server.cpp`, `client.cpp` chuyển sang hàm mới; bỏ header cũ | Long, Vân | `c72aee6` |
| 4 | `ARCHITECTURE.md` (kể cả định nghĩa layer `messaging`), `DESIGN-worker-event.md` | Dũng | commit chứa bản này |

### Chỗ code khác đề xuất

Không chỗ nào đổi thiết kế Lang đã duyệt.

| Chỗ | Đề xuất | Code |
|---|---|---|
| Khóa cũ `stub_apply` | ERROR, tắt firmware | Thêm một dòng WARN "unknown key" từ `readFirmwareIni`. Có `enabled = false` thì vẫn in DISABLED, không phải off |
| Vòng chờ (4.6) | Một dòng `while` trong `main` | Hàm `waitForStop`, để giữ hai dòng log "firmware stub: restart requested…" |
| `keep_old` | Gắn lớp bọc vào `module.store` | `server` tự mở kho file trước khi `loadFirmware` kiểm pool: thiếu pool thì thư mục đã được tạo. Vì là kho do app đưa vào nên không có dòng WARN kho mặc định, cũng không có WARN lúc áp dụng |
| `enabled = false` khi đang chạy | Không nói | Trả `kOff`, chức năng đang chạy không bị đụng tới |
| Load performance lần hai | Không nói | Dựa vào `PerformanceMgmt::Init` từ chối, không cần hàm `initialised()` |
| Load lại sau `stop…` | Không nói | Phải `unload…` trước; header ghi rõ |
| Phần đọc ini dùng chung | Không nêu namespace | `CCIni`, trong `platform/ini/IniSection.h`; vì vậy `ini` phụ thuộc thêm `log` |
| Test | 9 ca mới | Thêm ca `load_perf_ini`: tổng 10 ca |

### Chưa có ca test

Hai nhánh không ép xảy ra được qua API công khai, chỉ đọc code:

- đăng ký handler hỏng sau khi module đã `Init`;
- hết bộ nhớ trong hàm load.

## 7. Review của Tú

**Đạt có điều kiện, 25/12/2026: hai TB, bảy Thấp, không có mức Cao, không cần đọc lại.** Đồng ý và đã sửa cả chín.

| Mã | Mức | Vấn đề | Đã xử lý |
|---|---|---|---|
| T1 | TB | `kFailed` "không để lại gì" chưa đúng: exception sau `Init`, handler sót lại | Hàm load không ném, tự `Reset()`; sửa lời (4.1) |
| T2 | TB | Kho mặc định trên thiết bị thật làm client báo `Upgraded` sai, rồi chặn gửi lại | Nêu hậu quả, WARN mỗi lần `apply()`, ghi ở header (4.3, câu 2) |
| T3 | Thấp | `requestRestart()` không kiểm `stopped` | Thêm vào code ở commit 2 (4.5) |
| T4 | Thấp | Nghĩa của cờ chưa rõ | Định nghĩa lại, header dặn hỏi thường xuyên (4.5) |
| T5 | Thấp | Load lần hai mở kho trước khi bị từ chối | Kiểm `initialised()` trước (4.1) |
| T6 | Thấp | Hai trường `maxImageSize` | Hàm load chép đè, header ghi rõ (4.1) |
| T7 | Thấp | Ini cũ có `stub_apply` mà chạy như `ok` | `server` báo ERROR và tắt firmware (4.3, câu 3) |
| T8 | Thấp | Định nghĩa layer `messaging` không còn khớp | Sửa ở commit 4; câu 5 cho `AGENTS.md` |
| T9 | Thấp | Hai tiến trình dùng chung một thư mục | Header ghi rõ; `flock` để backlog (4.3) |

Mục 3 thêm hai phương án (d), (e).

### Review code

Tú và Dũng, 25/12/2026: đạt, không có mức Cao. Kết quả test tại `c72aee6` (Vân, WSL): 97 ca `fw*`, `load*`, `perf*` plain, asan, tsan 5 lần không ca nào đỏ; `app-run` 11 ca ở ba cấu hình; đủ bộ `test`, `asan`, `tsan` mỗi bản 350 đạt, 0 hỏng.

| Mã | Người | Mức | Vấn đề | Đã xử lý |
|---|---|---|---|---|
| C1 | Tú | Thấp | Header ghi callback "not after Stop()": lời gọi đang dở vẫn có thể kết thúc sau `Stop()` | Header ghi: thứ callback dùng phải sống tới khi `Shutdown()` trả về |
| C2 | Tú | Thấp | WARN "files only" in cả khi `apply()` bị từ chối | Chuyển xuống sau bước kiểm |
| C3 | Tú | Thấp | Comment "never cleared" của cờ dễ hiểu lầm | "cleared only by Reset()" |
| E1 | Tú | Thấp | `readFirmwareIni` chỉ bắt `std::exception` | Thêm `catch (...)` |
| E2 | Tú | Thấp | `kOff` khi load lại với `enabled = false` dễ bị hiểu là đã tắt module đang chạy | Comment ghi rõ: muốn tắt thì `stop…`, `unload…` |
| E3 | Tú | Thấp | Dòng log "chunk size …" thiếu tiền tố "firmware update:" | Thêm tiền tố |
| D1 | Dũng | Thấp | Comment "Never set after Stop()" dễ hiểu là cờ bị xóa | Viết lại comment |
| D2 | Dũng | Thấp | Callback gọi ngoài khóa, có thể chạy xong ngay sau `Stop()` | Ghi rõ ở header và `DESIGN-worker-event.md` §5.5 |
| D3 | Dũng | Thấp | Comment của `requestRestart` thiếu việc callback được làm gì | Bổ sung |
| D4 | Dũng | Thấp | Một dòng comment ở `release()` quá dài | Ngắt dòng |
| F1 | Dũng | Thấp | Header hàm load thiếu luật load lại và không trộn `Init`/`Reset` | Bổ sung |
| F2 | Dũng | Thấp | Cỡ khối tối thiểu viết bằng số | Dùng `kMinChunkSize` |
| F3 | Dũng | Thấp | Hàm đọc ini chưa hứa không ném exception | Header ghi rõ, thêm `catch (...)` |
| H1 | Dũng | Thấp | `server` không in chế độ `[fwdemo]` đang chạy (commit 3) | Giữ: code cũ cũng vậy, chỉ là demo |
| G1 | Tú | Thấp | `keep_old`: hết bộ nhớ lúc `server` tự tạo kho thì exception thoát ra `main` (commit 3) | Giữ: chỉ ở cấu hình demo, code cũ cũng vậy |
| G2 | Tú | Thấp | `no_restart`: dòng "requested and ignored" nay một lần mỗi tiến trình (commit 3) | Giữ: module vẫn WARN mỗi phiên |

## 8. Quyết định của Lang (PO)

**Đã chốt, 25/12/2026:** bốn điểm ở mục 1.

**Lang duyệt cả năm câu dưới đây, 25/12/2026 (QĐ-066): "Duyệt cả 5 câu, bắt đầu code đi".**

| # | Câu hỏi | Khuyến nghị |
|---|---|---|
| 1 | Dừng vẫn hai lời gọi mỗi chức năng, `stop…` trước và `unload…` sau `Shutdown()` (4.2)? | Đồng ý; firmware không gộp được |
| 2 | Đặt `FileFirmwareStore` trong `platform/firmwaremgmt/`, kèm WARN lúc load và mỗi lần áp dụng (4.3)? Hậu quả cần biết: thiết bị thật quên đưa kho riêng thì client báo `Upgraded` dù máy vẫn chạy bản cũ, và không gửi lại được version đó | Đồng ý, với hai WARN này |
| 3 | Đưa hàm đọc ini vào platform; `stub_apply` sang mục `[fwdemo]` của app demo; file ini cũ còn khóa này trong `[fwupdate]` thì server báo ERROR và tắt firmware (4.3, 4.4)? | Đồng ý |
| 4 | Cho phép chuyển năm file cũ ở mục 5 bằng `git mv` (cổng G4)? | Đồng ý; nội dung và lịch sử còn nguyên |
| 5 | Cho sửa câu "layer bản tin chỉ phân tích và định tuyến" trong `AGENTS.md` §3 cho khớp: `messaging` có thêm phần lắp ráp chức năng và đọc cấu hình, ở file riêng? | Đồng ý |
