# Đề xuất kiến trúc hệ thống: tích hợp spdlog, gói sau lớp `ILog`

| | |
|---|---|
| Mã | KT-20261223-01 |
| Người viết | Dũng (tech lead) |
| Ngày | 23/12/2026 |
| Liên quan | Yêu cầu của Lang 23/12/2026 (QĐ-037), phiếu `00_quan-ly/giao-viec/20261223-01-log-spdlog.md`, hộp thư PO Q-007. Code nền `main` tại `e3ebe0c`. Làm trên `main` (QĐ-030) |
| Trạng thái | Bản 2, đã sửa theo review của Tú (T1–T13, N1–N7; kết luận ở mục 7), **Lang đã duyệt 23/12/2026 (QĐ-038, mục 8)** |

Đánh dấu: **[ĐÃ ĐO]** = Dũng đã chạy thử, lệnh và kết quả ở mục 9. **[GIẢ ĐỊNH]** = Dũng chọn, Lang lật lại được. **[CẦN XÁC NHẬN]** = sự thật phải hỏi, không đoán.

**Tóm tắt:** giữ nguyên macro `LogPrint` kiểu `printf` nên không phải sửa chỗ gọi nào. Bên dưới macro thêm interface `ILog` và lớp `SpdLog`. Chỉ một file `.cpp` trong `platform/log` biết tới spdlog. Ghi đồng bộ, không thêm thread. App gọi `LogInit` để bật spdlog; chưa gọi thì log vẫn ra stdout như hôm nay. Khi ghi file lỗi, log chuyển ra stdout. Bảy câu Lang cần chọn ở mục 4.2.

## 1. Bối cảnh

Lang yêu cầu dùng `ILog` để gói thư viện log mã nguồn mở `thirdparty/spdlog-1.17.0/`. Code platform và app chỉ gọi qua lớp gói, không gọi spdlog trực tiếp. Test chỉ kiểm chức năng log của lớp gói.

### 1.1 Hình 1: hiện trạng

```mermaid
flowchart TB
  subgraph goi["Nơi gọi log"]
    app["App: server, client, m2m"]
    plat["platform: worker, transport, messaging, command, message"]
  end
  macro["platform/log/ILog.h: chỉ có 5 số mức và macro LogPrint. Tham số mức bị bỏ qua"]
  out["stdout, qua 3 lệnh printf cho mỗi dòng"]
  spd["thirdparty/spdlog-1.17.0: chưa ai dùng, chưa vào git"]
  app --> macro
  plat --> macro
  macro --> out
  spd ~~~ out
```

- **Hôm nay chưa có interface `ILog`.** File `platform/log/ILog.h` (22 dòng) chỉ có năm hằng mức và macro `LogPrint(LEVEL, fmt, ...)`.
- Mức bị bỏ qua: dòng nào cũng in (`docs/ARCHITECTURE.md` dòng 274, tồn tại số 14). Dòng in ra không có thời gian, không có mức, không có thread.
- Mỗi dòng là ba lệnh `printf` rời, nên hai thread ghi cùng lúc có thể xen chữ vào nhau.
- **Số chỗ gọi:** tìm chữ `LogPrint` ra 106 dòng, nhưng chỉ **98 là lời gọi thật** (66 ERROR, 14 WARN, 11 INFO, 7 DEBUG). Tám dòng còn lại: một dòng là chính định nghĩa macro, bảy dòng nằm trong comment (`node_management.cpp` 5, `nix_thread.cpp` 1, `Context.h` 1).
- `docs/DESIGN-worker-event.md` dòng 505 dựa vào "`LogPrint` là `printf`" để nói phần platform chạy trên thread worker không cấp phát. Thay `printf` bằng spdlog thì câu này phải sửa (mục 3.6).

### 1.2 Hình 2: đích (phương án khuyến nghị)

```mermaid
flowchart TB
  subgraph goi["Nơi gọi log: không sửa"]
    app["App: server, client, m2m"]
    plat["platform: worker, transport, messaging, command, message"]
  end
  subgraph logmod["platform/log"]
    macro["ILog.h: macro LogPrint giữ cú pháp cũ"]
    facade["Log.cpp: logWrite lọc mức, định dạng vào bộ đệm trên stack, không ném exception"]
    ilog["ILog: interface, gồm write, flush, close"]
    std["StdoutLog: mặc định, và là đường dự phòng khi spdlog lỗi"]
    spdw["SpdLog.cpp: file duy nhất include spdlog. Giữ sink stdout và sink file, dùng một khóa ILock"]
  end
  lock["platform/lock: ILock"]
  lib["thirdparty/spdlog-1.17.0/include: chỉ dùng các sink"]
  o1["stdout"]
  o2["file xoay vòng"]
  app --> macro
  plat --> macro
  app -->|"LogInit, LogClose"| facade
  macro --> facade
  facade --> ilog
  ilog -.->|"hiện thực"| std
  ilog -.->|"hiện thực"| spdw
  spdw --> lib
  spdw --> lock
  std --> o1
  lib --> o1
  lib --> o2
```

`platform/log` chỉ phụ thuộc thêm `platform/lock`; `platform/lock` không ghi log nên không có vòng phụ thuộc. Muốn thay spdlog bằng thư viện khác thì chỉ viết lại `SpdLog.cpp`.

### 1.3 Hình 3: luồng một lần ghi log

```mermaid
sequenceDiagram
  participant T as Thread gọi (worker, thread nhận, main)
  participant F as logWrite (Log.cpp)
  participant S as SpdLog
  participant L as Sink của spdlog
  participant D as StdoutLog (dự phòng)
  T->>F: LogPrint(ERROR_LOG, "worker %u: ...", ...)
  F->>F: mức này có được ghi không?
  alt mức bị lọc
    F-->>T: trả về ngay
  else được ghi
    F->>F: vsnprintf vào bộ đệm 1024 byte trên stack, thay ký tự điều khiển
    alt chưa LogInit hoặc đã LogClose
      F->>D: ghi một dòng ra stdout
    else đã LogInit
      F->>S: write(mức, file, dòng, chuỗi đã định dạng)
      S->>S: lấy khóa
      opt toStdout bật
        S->>L: sink stdout: log
      end
      S->>L: sink file: log rồi flush
      alt ghi file được
        S-->>F: true
      else sink file ném exception: đĩa đầy, xoay file lỗi, hết bộ nhớ
        S->>S: bắt exception, ngừng dùng file, hẹn giờ thử mở lại
        S-->>F: false nếu dòng chưa ra được stdout, true nếu đã ra
        opt nhận false
          F->>D: ghi dòng đó ra stdout
        end
      end
    end
    F-->>T: trả về, errno giữ nguyên
  end
```

Toàn bộ chạy trên thread gọi. Không có hàng đợi, không có thread log. Mỗi dòng ra stdout nhiều nhất một lần.

## 2. Vì sao đây là thay đổi kiến trúc mức hệ thống

- [x] Ranh giới module: `platform/log` lần đầu phụ thuộc `thirdparty` và `platform/lock`. Các module khác không đổi phụ thuộc.
- [ ] Mô hình luồng: **không đổi** với phương án khuyến nghị. Phương án (d) bất đồng bộ thì có.
- [ ] Mô hình tiến trình, transport/IPC/messaging, định dạng bản tin: không đổi.
- [x] Thêm thư viện: spdlog 1.17.0, kèm fmt 12.1.0 (cổng G4; Lang đã đặt vào và yêu cầu tích hợp).
- [x] Cấu trúc build: thêm đường include cho một file, `libccplatform.a` có thêm hai file đối tượng.
- [x] Quyết định đã ghi: `docs/DESIGN-worker-event.md` dòng 505 (cấp phát), dòng 547 (thứ tự khóa) và §7 (callback ngắn).

## 3. Các phương án

### 3.0 Phương án tổng thể

| Phương án | Mô tả | Ưu | Nhược / rủi ro |
|---|---|---|---|
| (a) Giữ nguyên | Vẫn macro `printf` | Không tốn công | Không đáp ứng yêu cầu của Lang; không lọc mức, không thời gian, không file |
| **(b) `ILog` + spdlog đồng bộ (khuyến nghị)** | Hình 2. Macro giữ kiểu `printf`, spdlog nằm trong một file `.cpp` | Không sửa 98 chỗ gọi; không thêm thread; thay thư viện dễ | Ghi file chạy trên thread gọi (mục 3.5) |
| (c) Đổi `LogPrint` sang macro của spdlog, kiểu `{}` | Mọi file include spdlog | Ít lớp trung gian | Trái ý Lang; sửa 98 chỗ gọi; phá tương thích app (G2 b); mọi file biên dịch chậm |
| (d) Như (b) nhưng bất đồng bộ | spdlog tự tạo một thread ghi | Thread gọi không chờ đĩa | Thêm thread ngoài `IThread`, đổi mô hình luồng; có thể mất dòng cuối khi crash |
| (e) Bất đồng bộ bằng hàng đợi riêng trên `IThread` | Hàng đợi có trần, đầy thì bỏ dòng và đếm | Đúng quy ước thread của repo; đĩa treo không kéo theo worker | Vẫn thêm một thread; tự viết và tự test hàng đợi; mất dòng khi đầy hoặc crash. **Chưa chọn** vì chưa có số đo trên thiết bị thật cho thấy cần. Nếu cần thì đây là hướng nên đi, thay cho (d) |
| (f) Như (b) nhưng chỉ flush ngay từ WARN trở lên | Dòng INFO nằm lại trong bộ đệm | Bớt lệnh ghi | **Chưa chọn:** không có thread nào flush phần còn lại, nên INFO có thể không hiện trong file rất lâu và mất khi crash; trên WSL này chỉ bớt khoảng 4 micro giây một dòng |

Mục 3.1 đến 3.10 trả lời 10 điểm của phiếu, mục 3.11 thêm sau review của Tú. Mỗi mục nêu phương án rồi khuyến nghị.

### 3.1 Hình dạng `ILog`

- **Giữ nguyên:** chỉ có macro. Không có chỗ để gói spdlog.
- **Chỉ thêm hàm, không có interface:** gọn hơn, nhưng test không thay được phần ghi và trái ý "dùng `ILog` để gói".
- **Khuyến nghị: interface `ILog` nằm sau macro.** Phác thảo, tên chính xác do LLD chốt:

```cpp
namespace CCLog {
	class ILog {
	public:
		virtual ~ILog() = default;
		// msg is already formatted. Returns false if the line could not be written.
		virtual bool write(int level, const char* file, int line, const char* msg, size_t len) noexcept = 0;
		virtual void flush() noexcept = 0;
		virtual void close() noexcept = 0;      // later write() calls return false
	};

	// Both return false if a log is already open, or if the new one cannot be opened.
	bool LogInit(const LogConfig& cfg);         // spdlog backend
	bool LogInit(std::unique_ptr<ILog> custom); // tests, or another library
	void LogClose() noexcept;
	void setLogLevel(int level) noexcept;       // filtering happens before ILog
	void logWrite(int level, const char* file, int line, const char* fmt, ...) noexcept
		__attribute__((format(printf, 4, 5)));
}
#define LogPrint(LEVEL, ...) \
	do { CCLog::logWrite((LEVEL), __FILE__, __LINE__, __VA_ARGS__); } while (0)
```

`SpdLog` tự dựng các sink của spdlog và gọi thẳng chúng. Không include `spdlog/spdlog.h`, không dùng registry, hàm factory hay lớp `logger` của spdlog (lý do ở mục 3.6). Sink dùng bản không khóa (`_st`), còn khóa là một `ILock` của `SpdLog`, đúng quy ước của repo.

Chỉ `platform/log/SpdLog.cpp` được include spdlog. `apps-check` biên dịch app không có đường include của spdlog, nên header nào để lộ spdlog sẽ bị báo lỗi ngay.

### 3.2 `LogPrint`: kiểu `printf` hay kiểu `fmt`

- **Kiểu `fmt` (`{}`):** an toàn kiểu hơn, nhưng phải sửa 98 chỗ gọi và code app bên ngoài (G2 b).
- **Khuyến nghị: giữ `printf`.** Đã thử thay macro mới vào bản sao của repo: toàn bộ file mà `tests/Makefile` biên dịch, cùng `server`, `client`, `m2m`, đều qua, **không lỗi, không cảnh báo** [ĐÃ ĐO].
- Trình biên dịch vẫn kiểm chuỗi định dạng nhờ thuộc tính `format(printf)`.
- Chuỗi đã định dạng được đưa sang spdlog như dữ liệu thuần, spdlog không diễn giải lại. Dòng chứa `{}` hay `%s` lấy từ mạng ra file đúng nguyên văn [ĐÃ ĐO].
- **Khác hôm nay:** một dòng dài tối đa 1024 byte, dài hơn thì cắt và thêm `...`. Ký tự điều khiển (0x00–0x1F và 0x7F, kể cả xuống dòng) bị thay, để dữ liệu từ mạng không giả được một dòng log mới [GIẢ ĐỊNH]. Nếu `vsnprintf` báo lỗi (trả số âm) thì ghi nguyên chuỗi định dạng gốc, không bỏ dòng.

### 3.3 Mức log

Số hiện tại không xếp theo độ nặng: INFO là 2, WARN là 3. So sánh trực tiếp các số này sẽ lọc sai.

- **Đánh số lại:** gọn, nhưng đổi giá trị hằng công khai. App biên dịch với header cũ sẽ ghi sai mức.
- **Khuyến nghị: giữ số, tra bảng độ nặng bên trong `platform/log`.**

| Hằng hiện có | Số | spdlog | Độ nặng |
|---|---|---|---|
| `FATAL_LOG` | 0 | `critical` | nặng nhất |
| `ERROR_LOG` | 1 | `err` | |
| `WARN_LOG` | 3 | `warn` | |
| `INFO_LOG` | 2 | `info` | |
| `DEBUG_LOG` | 4 | `debug` | nhẹ nhất |

- Lọc lúc chạy bằng một biến `std::atomic<int>`, đổi được bằng `setLogLevel`. Số mức lạ được coi là ERROR để không mất dòng.
- **Mức mặc định:** sau `LogInit` là `INFO_LOG`, 7 dòng DEBUG bị ẩn. Chưa `LogInit` thì in tất cả như hôm nay.
- `FATAL_LOG` chỉ ghi và flush, không dừng chương trình.

### 3.4 Đích ghi và nơi cấu hình

| Lựa chọn | Nhận xét |
|---|---|
| Chỉ stdout | Giống hôm nay; mất log khi không ai hứng stdout |
| File thường | Đầy đĩa theo thời gian |
| **File xoay vòng + stdout (khuyến nghị)** | Dung lượng có trần |

- **`LogConfig`** [GIẢ ĐỊNH]: `level = INFO_LOG`, `toStdout = true`, `filePath` rỗng (không ghi file), `maxFileSize = 10 MB`, `maxFiles = 3`, `fileMode = 0640`, `retryMs = 10000`.
- **Dung lượng tối đa khoảng 40 MB:** `maxFiles = 3` là số file cũ được giữ, cộng với file đang ghi là bốn file 10 MB.
- **Nơi cấu hình:** app điền `LogConfig` rồi gọi `LogInit`. Đọc từ `ini` cũng được (`loadWorkerConfig` đã làm vậy), nhưng `platform/log` sẽ phụ thuộc thêm `platform/ini`. Khuyến nghị bước này chỉ làm API.
- **App không gọi `LogInit`:** `StdoutLog` in đúng khuôn dòng cũ. Test và app hiện có không phải sửa.
- **Mở file thất bại:** `LogInit` trả `false`, log tiếp tục ra stdout.
- **Dòng log mới:** `[2026-12-23 08:59:35.332] [error] [36507] [worker.cpp:301] nội dung`.
- **Hai tiến trình không được dùng chung một file xoay vòng.** Client và server phải đặt hai đường dẫn khác nhau.

**An toàn khi mở file (cổng G5).** Để mặc định, spdlog đi theo symlink, treo nếu đường dẫn là FIFO không có bên đọc, tự tạo thư mục cha và giữ nguyên quyền của file có sẵn. Khuyến nghị:

- Thư mục cha phải có sẵn. `LogInit` không tạo thư mục.
- Trước mỗi lần mở, kể cả khi xoay file, `SpdLog` tự mở thử với `O_NOFOLLOW` và `O_NONBLOCK`. Đường dẫn phải là file thường thuộc user đang chạy; file mới được tạo với `fileMode`, file cũ được đặt lại đúng quyền đó. Sai một điều kiện thì từ chối.
- Việc này gắn vào điểm móc `before_open` có sẵn của spdlog, không sửa thư viện. Đã thử: symlink và FIFO bị từ chối ngay, cả ba file sau khi xoay đều là 0640 [ĐÃ ĐO].
- File log không để tiến trình con thừa kế (cờ `SPDLOG_PREVENT_CHILD_FD` của spdlog).
- **Thư mục log không được cho user khác ghi.** Giữa lần mở thử và lần spdlog mở thật có một khoảng hở; chỉ thư mục riêng mới bịt được. Nếu thư mục cho người khác ghi, `LogInit` in một dòng WARN chứ không từ chối, vì thư mục trên `/mnt/c` luôn hiện quyền 0777 và từ chối thì không chạy thử được trên máy này. Nếu app chạy bằng root trên thiết bị thì đổi cảnh báo này thành từ chối.
- Trên `/mnt/c` quyền file không có tác dụng: đặt 0640 vẫn hiện 0777 [ĐÃ ĐO].
- Đường dẫn file do app đặt, không bao giờ lấy từ dữ liệu mạng.

**Quyền file** là câu 6 cho Lang: 0600 chỉ user chạy app đọc được, giống FIFO của repo; **0640 (khuyến nghị)** cho thêm nhóm đọc, để người vận hành xem log mà không cần quyền ghi; 0644 thì mọi user trên máy đọc được địa chỉ peer và lỗi nội bộ.

[CẦN XÁC NHẬN: app chạy bằng user nào, thư mục log ở đâu, ai cần đọc log?]

### 3.5 Đồng bộ hay bất đồng bộ

| | Đồng bộ (khuyến nghị) | Bất đồng bộ |
|---|---|---|
| Thread | Không thêm | spdlog tự tạo `std::thread`, ngoài `IThread` |
| Thread worker | Chờ ghi xong | Chỉ chờ đưa vào hàng đợi 8192 chỗ. Mặc định của spdlog là **chờ khi đầy**; chế độ kia thì bỏ dòng cũ nhất |
| Khi crash | Đã ghi tới dòng cuối | Mất phần còn trong hàng đợi |
| Dừng hệ thống | Đơn giản | Thêm một thread phải dừng sau cùng |

**Chi phí đồng bộ, flush từng dòng [ĐÃ ĐO]**, trên WSL của máy này:

| Đích ghi | Một dòng |
|---|---|
| File trong `/tmp` | 22 micro giây |
| File trong `/tmp` + stdout ra file | 24 micro giây |
| File trong `/tmp` + stdout ra pipe | 56 micro giây |
| **File trên `/mnt/c`** | **4,7 mili giây** |

- Khoảng 17 micro giây trong ba dòng đầu là việc đọc đồng hồ, vốn rất chậm trên WSL này.
- Ở ổ Linux, mục tiêu callback dưới 1 ms (`DESIGN-worker-event.md` §7) giữ được. **Trên `/mnt/c` thì không:** một dòng log đã vượt mục tiêu. Khi chạy thử phải đặt file log ở ổ Linux, ví dụ thư mục riêng trong `$HOME` của WSL.

**Rủi ro còn lại khi ghi đồng bộ:**

1. **Khóa dùng chung.** Một thread kẹt vì đĩa thì mọi thread có ghi log đều phải chờ: các worker, thread nhận, và cả thread giám sát worker bị kẹt (`worker.cpp:620`).
2. **Ghi log khi đang giữ khóa endpoint:** `UdpEndpoint.cpp:115`, `FifoEndpoint.cpp:289, 295, 300, 308`. Đĩa chậm ở đây chặn luôn mọi thread đang gửi qua endpoint đó. LLD phải đưa năm lời gọi này ra ngoài khóa, theo cách `worker.cpp` đã làm (dòng 66–67).
3. **spdlog ngủ trong khóa khi gặp lỗi:** mở file thất bại thì thử 5 lần, mỗi lần ngủ 10 ms; đổi tên thất bại thì ngủ 100 ms. Đã đo một lần xoay file lỗi: 103 ms. Vì có `retryMs`, việc này xảy ra nhiều nhất khoảng 10 giây một lần.
4. **Số đo chưa đại diện cho thiết bị thật.** `printf` ra một pipe đầy hôm nay cũng chặn, nhưng ghi file thêm một nguồn chậm mới.

§7 của DESIGN cần ghi rõ log là ngoại lệ được phép.

**Flush:** từng dòng ở mọi mức được ghi. Không dùng `flush_every` của spdlog vì hàm đó tạo thread riêng.

Nếu đo trên thiết bị thật thấy chậm thì chuyển sang (e) bằng một đề xuất riêng. Lớp `ILog` không phải đổi.

[CẦN XÁC NHẬN: file log trên máy triển khai nằm ở loại đĩa nào (eMMC, SD, tmpfs, ổ mạng)?]

### 3.6 Cấp phát, ngoại lệ và lỗi ghi file

Kết quả chạy thử [ĐÃ ĐO]:

| Tình huống | Gọi qua lớp `logger` của spdlog | Gọi thẳng sink |
|---|---|---|
| Dòng ngắn, và nội dung 150 ký tự | Không cấp phát | Cùng đường định dạng |
| Nội dung 999 ký tự | 2 lần `malloc` (bộ đệm sẵn là 250 byte) | Cùng đường định dạng |
| Hết bộ nhớ, dòng 999 ký tự | **`bad_alloc` thoát ra ngoài** | Ném một lần, bắt được; dòng sau ghi bình thường |
| **Ghi file lỗi (giả lập đĩa đầy)** | **Không báo gì cho nơi gọi, dòng log mất** | Ném exception, bắt được |

Lớp `logger` vì vậy sai ở cả hai chiều. Khi hết bộ nhớ, nó ném vào đúng nhánh xử lý `bad_alloc` của worker (X12–X14). Khi đĩa đầy, nó nuốt lỗi nên đường dự phòng không bao giờ chạy.

| Cách | Nhận xét |
|---|---|
| Giữ `logger`, đặt cờ `thread_local` trong hàm xử lý lỗi | Vẫn phải bắt `bad_alloc` riêng; không biết sink nào lỗi |
| **Gọi thẳng từng sink, mỗi sink một `try` (khuyến nghị)** | Biết đúng sink nào lỗi; ít lớp hơn; không cần cờ |

**Cách xử lý:**

- `logWrite` và `ILog::write` là `noexcept`.
- **Mọi exception từ sink file đều coi là file hỏng**, kể cả hết bộ nhớ. Không phân loại, vì hết bộ nhớ đúng lúc xoay file cũng để lại sink không còn file. Cái giá là một lần hết bộ nhớ ở dòng dài làm log tạm ra stdout tối đa khoảng `retryMs`.
- **Khi file hỏng:** `SpdLog` ngừng dùng file, log ra stdout, và sau mỗi `retryMs` (10 giây) thử mở lại một lần. Khi hỏng và khi dùng lại được, mỗi lần ghi một dòng báo kèm số dòng đã chuyển hướng.
- **`toStdout = false`:** lúc file lỗi, log vẫn ra stdout, vì đó là đường cuối cùng còn lại.
- **Không in trùng:** nếu sink stdout đã ghi dòng đó thì không gọi dự phòng nữa.

**Vì sao phải tự mở lại:** spdlog đóng file trước khi xoay. Nếu mở lại không được, sink không còn file: dòng ngắn bị bỏ im lặng, tới khi có dòng làm file vượt trần mới lại báo lỗi.

**Mất dữ liệu cũ, chấp nhận:** nếu đổi tên file thất bại hai lần, spdlog cắt trắng file đang ghi. Đã thử với thư mục chỉ đọc: file về 0 byte. Không sửa thư viện nên chỉ tránh được bằng cách đặt đúng quyền thư mục log. Lúc ghi lỗi, file cũng có thể còn một mẩu dòng dở.

Câu thay cho dòng 505 sau khi Lang duyệt: "`LogPrint` định dạng vào bộ đệm trên stack và không bao giờ ném exception. Sink của spdlog có thể cấp phát khi dòng log dài hơn khoảng 250 byte; nếu cấp phát hoặc ghi file thất bại, dòng đó được ghi ra stdout." Bảo đảm ở dòng 169 và 397 giữ nguyên.

### 3.7 Build

| Cách | Ưu | Nhược |
|---|---|---|
| **Header-only, chỉ `SpdLog.cpp` include (khuyến nghị)** | Không thêm file nguồn của thư viện; chỉ một file biên dịch chậm | File đó biên dịch lâu |
| Biên dịch sẵn 7 file trong `src/` | Hợp khi nhiều file include spdlog, điều ta không cho phép | Thêm 7 file đối tượng, phải thêm luật build |

Thời gian biên dịch [ĐÃ ĐO], g++ 15.2.0, `-std=c++17 -g`:

| Việc | Repo trên `/mnt/c` | Ổ Linux của WSL |
|---|---|---|
| Một file include spdlog | 72 s | 13,5 s |
| Như trên, bật asan + ubsan | chưa đo | 25 s |
| Như trên, bật tsan | chưa đo | 13,5 s |
| 7 file `src/`, biên dịch tuần tự | chưa đo xong | 23 s |

Vì vậy **mỗi cấu hình (`test`, `asan`, `tsan`) sẽ chậm thêm hơn một phút ở lần build đầu** trên `/mnt/c`. Các lần sau không biên dịch lại, trừ khi sửa `SpdLog.cpp` hoặc `ILog.h`.

- **`platform/log/Makefile`:** thêm `-isystem $(ROOT_DIR)/thirdparty/spdlog-1.17.0/include`.
- **`tests/Makefile`:** thêm `log` vào `PLATFORM_DIRS`; đường include chỉ gắn cho file đối tượng của `SpdLog.cpp`.
- **`Makefile.inc`, `platform/Makefile`, Makefile của app:** không đổi. `log` đã có sẵn trong `SUBDIRS`.
- **`libccplatform.a`:** thêm `Log.o` và `SpdLog.o`.
- **Các đích khác của `tests/Makefile`:** `run_ledger_oom` và `demo` cũng link hai file đối tượng này. `run_ledger_oom` không gọi `LogInit` nên vẫn ghi bằng `StdoutLog`, không qua spdlog.
- **Lưu ý:** app nào tự link một bản spdlog khác sẽ đụng ký hiệu. Hiện không có app nào như vậy.
- X1 (`make` ở thư mục gốc hỏng) không thuộc việc này.

### 3.8 Vòng đời

- **Để app tự lo flush, đóng:** dễ quên. **Đóng tự động khi thoát:** phụ thuộc thứ tự hủy biến tĩnh, không an toàn.
- **Khuyến nghị: gọi rõ ràng từ `main`.**

```text
LogInit(cfg);                 // before any platform thread exists
WorkerManagement::Init(...);  MessageRouter::Init();
...
MessageRouter::Stop();  WorkerManagement::Shutdown();  MessageRouter::Close();
LogClose();                   // last: every platform thread has been joined
```

- **Ghi từ nhiều thread:** được, mỗi dòng ghi trọn. Khóa log luôn là khóa cuối cùng: trong khi giữ nó không gọi ngược ra platform, nên không tạo vòng chờ khóa.
- **Ghi trước `LogInit` hoặc sau `LogClose`:** ra stdout.
- **Con trỏ backend hiện hành** là `std::atomic<ILog*>`, ghi bằng release, đọc bằng acquire.
- **`LogClose`** đổi con trỏ về `StdoutLog`, rồi lấy khóa của backend cũ, flush và đóng file. Thread nào còn cầm con trỏ cũ sẽ nhận `false` từ `write`, và dòng đó ra stdout.
- **Đối tượng backend cũ không bao giờ bị hủy**, kể cả khi thoát chương trình. Nó nằm trong một danh sách giữ lại mà biến toàn cục còn trỏ tới, nên không có truy cập vùng nhớ đã giải phóng và LeakSanitizer không coi là rò. Đó là danh sách liên kết, đầu danh sách là con trỏ thô, thêm phần tử không cần cấp phát; không dùng smart pointer hay `std::vector` tĩnh vì chúng bị hủy khi thoát. Chi phí là một đối tượng nhỏ cho mỗi lần `LogInit`; file đã đóng nên không tốn descriptor.
- **`StdoutLog` cũng không bao giờ bị hủy**, và con trỏ hiện hành được khởi tạo hằng. Nhờ vậy `LogPrint` gọi trước `main` hoặc từ destructor tĩnh vẫn chạy đúng.
- **`LogInit` khi đang mở** trả `false`, không đổi gì. Muốn đổi cấu hình thì `LogClose` trước.
- Các luật trên áp dụng cho cả `LogInit(std::unique_ptr<ILog>)`.
- `LogInit` và `LogClose` chỉ gọi từ `main`. Gọi `LogClose` hai lần vô hại. App phải gọi `LogClose` ở cả các nhánh `return 1`; quên thì không mất dòng nào vì đã flush từng dòng.
- Không gọi `LogPrint` trong signal handler (hôm nay cũng vậy).

**Ghi cho LLD:**

- Chỉ báo "file dùng lại được" sau khi đã ghi và flush xong một dòng. Đĩa đầy thì mở lại vẫn thành công, nên mở được chưa đủ.
- Khóa của `SpdLog` là `STD_MUTEX_LOCK`, không phải spin lock. Lấy khóa bên trong `try`, vì `lock()` có thể ném.
- `StdoutLog` ghi mỗi dòng bằng một lệnh `fwrite`, gồm cả ký tự xuống dòng.
- `LogClose` trả mức lọc về "in tất cả".
- Giới hạn tần suất trong `sendTo` (mục 3.11): cập nhật trạng thái khi còn giữ khóa endpoint, in sau khi nhả khóa.

### 3.9 Phạm vi test

Mười ca cho lớp gói, đặt ở `tests/log_test.cpp`. Không kiểm việc của spdlog (thuật toán xoay file, khuôn thời gian).

| # | Tên ca | Điều kiểm |
|---|---|---|
| 1 | `log_default_goes_to_stdout` | Chưa `LogInit`: dòng ra stdout đúng khuôn cũ |
| 2 | `log_init_writes_to_file` | File có nội dung, tên file nguồn, số dòng; quyền đúng `fileMode` |
| 3 | `log_level_filter_and_runtime_change` | Mức `WARN_LOG`: ghi FATAL, ERROR, WARN; bỏ INFO, DEBUG. Đổi mức có hiệu lực ngay |
| 4 | `log_level_mapping` | Năm mức ra đúng năm nhãn trong file |
| 5 | `log_text_is_not_reinterpreted` | `{}` và `%s` ra nguyên văn; ký tự xuống dòng không tạo dòng mới |
| 6 | `log_long_line_is_truncated` | Dòng quá 1024 byte bị cắt, có `...`, không tràn bộ đệm |
| 7 | `log_init_rejects_unsafe_path` | Thư mục không có, symlink, FIFO: `LogInit` trả `false`, không treo, log vẫn ra stdout |
| 8 | `log_file_write_error_falls_back` | Ghi file lỗi thật: dòng ra stdout đúng một lần; hết lỗi thì ghi lại vào file |
| 9 | `log_lifecycle` | `LogInit` lần hai trả `false`; đóng, mở lại, đóng hai lần đều đúng; `ILog` giả trả `false` thì dòng ra stdout |
| 10 | `log_threads_and_close` | Bốn thread đang ghi thì gọi `LogClose`: tổng số dòng ở file và stdout đủ, không dòng nào vỡ |

- **Ca 8** chạy trong tiến trình con: đặt `RLIMIT_FSIZE`, bỏ qua `SIGXFSZ`, `retryMs` ngắn. stdout của tiến trình con phải là pipe, vì giới hạn này áp cho cả stdout nếu stdout là file.
- File log của test nằm trong thư mục tạm ở ổ Linux, không ở `/mnt/c` (quyền file không có tác dụng ở đó).
- Ca 3 chắc chắn hỏng trên code cũ vì mức bị bỏ qua. `test_main` chỉ lọc theo đúng một tên ca, nên Vân chạy từng tên. Chỉ chạy các ca này (QĐ-025).
- **Xin Lang cho chạy thêm riêng ca 9 với asan và ca 10 với tsan** (câu 7). Hai ca này kiểm vòng đời và đồng thời của lớp gói; chạy thường khó thấy lỗi.
- Nếu Lang chọn làm giới hạn tần suất trong đợt này (mục 3.11) thì thêm ca `log_rate_limit`.

### 3.10 Đưa spdlog vào git

| Cách | Số file | Nhận xét |
|---|---|---|
| Cả cây | 177 | Có cả test, ví dụ, logo không dùng tới |
| **`include/` + `LICENSE` (khuyến nghị)** | 106 | Đủ để build header-only, đủ giấy phép MIT; giấy phép của fmt nằm sẵn trong `include/` |
| Không đưa vào git | 0 | Máy khác lấy repo về không build được |

Phần không đưa vào git vẫn nằm trên máy của Lang, không ai xóa. Nội dung thư viện giữ nguyên bản, không sửa.

### 3.11 Giới hạn tần suất

Bên ngoài có thể làm một số chỗ ghi log liên tục: `UdpEndpoint.cpp:90` (datagram quá cỡ), `FifoEndpoint.cpp:248, 256` (khung hỏng), và các dòng báo gửi lỗi khi trả lời một địa chỉ hỏng (`UdpEndpoint.cpp:115`, `FifoEndpoint.cpp:289, 295, 300, 308`). Hôm nay các dòng này đã in ra stdout. Khi ghi ra file xoay vòng thì có thêm hai tác hại:

- Kẻ gửi rác đẩy hết log hữu ích ra khỏi 40 MB, tức là xóa được dấu vết.
- Mỗi dòng tốn một lần ghi đĩa trong khóa chung (mục 3.5).

Ngoài ra `sample_msg.cpp:8, 11, 16, 23` ghi INFO mỗi lần tạo, hủy, giải mã, mã hóa một bản tin.

| Phương án | Nhận xét |
|---|---|
| Giới hạn chung trong `logWrite` | Sửa một chỗ, nhưng rác từ một nơi làm mất dòng lỗi quan trọng ở nơi khác |
| Để backlog | Đợt này nhỏ hơn; rủi ro trên còn mở |
| **Giới hạn tại từng chỗ gọi, làm trong đợt này (khuyến nghị)** | Tám chỗ kể trên: mỗi chỗ tối đa một dòng mỗi 5 giây, kèm số dòng đã bỏ [GIẢ ĐỊNH]. Bốn dòng của `sample_msg.cpp` hạ xuống DEBUG |

Khuyến nghị làm luôn vì năm trong tám chỗ này đằng nào cũng phải sửa để đưa ra ngoài khóa. Cách làm giống `worker.cpp:95`; LLD quyết viết tại chỗ hay thành một hàm dùng chung trong `platform/log`.

## 4. Khuyến nghị

### 4.1 Phương án

Chọn **(b)**, với các lựa chọn ở mục 3.1 đến 3.11. Lý do: đáp ứng đúng yêu cầu của Lang, không sửa chỗ gọi nào, không đổi mô hình luồng, giữ được bảo đảm X12–X14 và quay lui dễ.

### 4.2 Lang cần chọn

| # | Câu hỏi | Khuyến nghị | Lựa chọn khác |
|---|---|---|---|
| 1 | Duyệt kiến trúc: giữ `LogPrint` kiểu `printf`, thêm `ILog` phía sau, spdlog chỉ nằm trong một file, `platform/log` phụ thuộc thêm `platform/lock`? | Duyệt (b) | (a) giữ nguyên; (c) đổi sang kiểu `{}` |
| 2 | Ghi đồng bộ hay qua một thread riêng? | Đồng bộ | Thread riêng: (e), hoặc (d) |
| 3 | Log ghi ra đâu? | stdout + file xoay vòng, tối đa khoảng 40 MB, app đặt qua `LogInit` | Chỉ stdout; đọc cấu hình từ file `ini` |
| 4 | Mức mặc định sau `LogInit`? | INFO | DEBUG (in hết như hôm nay); WARN |
| 5 | Đưa phần nào của spdlog vào git? | `include/` + `LICENSE` | Cả cây |
| 6 | Quyền file log (G5)? | 0640: user chạy app và nhóm đọc được | 0600: chỉ user chạy app; 0644: mọi user |
| 7 | Làm trong đợt này: giới hạn tần suất log do bên ngoài gây ra, và chạy riêng ca 9 với asan, ca 10 với tsan? | Làm cả hai | Đưa giới hạn tần suất vào backlog; chỉ chạy test thường |

## 5. Ảnh hưởng

| Mặt | Ảnh hưởng |
|---|---|
| File mới | `platform/log/Log.cpp`, `SpdLog.cpp`, `SpdLog.h`, `tests/log_test.cpp` |
| File sửa | `platform/log/ILog.h`, `platform/log/Makefile`, `tests/Makefile`, `server/server.cpp`, `client/client.cpp`, `m2m/client.cpp` (gọi `LogInit`, `LogClose`), `platform/transport/UdpEndpoint.cpp`, `FifoEndpoint.cpp` (đưa log ra ngoài khóa, giới hạn tần suất), `platform/message/sample_msg.cpp` (hạ mức) |
| API công khai | Chỉ thêm. `LogPrint` và năm hằng mức giữ nguyên. App phải biên dịch lại |
| Hành vi đổi | Có lọc mức sau `LogInit`; dòng log có thời gian, mức, thread; dòng quá 1024 byte bị cắt |
| Tài liệu sửa sau khi duyệt | `ARCHITECTURE.md` dòng 274 và phần mô tả `platform/log`; `DESIGN-worker-event.md` dòng 505, dòng 547 (khóa log là khóa cuối cùng, có thể lấy khi đang giữ một khóa khác), §7 (log đồng bộ được phép trong callback) và thứ tự dừng (`LogClose` sau cùng) |
| Hiệu năng | Khoảng 24 đến 56 micro giây một dòng ở ổ Linux của WSL, 4,7 mili giây trên `/mnt/c`; build lần đầu chậm thêm hơn một phút mỗi cấu hình |
| Bảo mật | Chuỗi từ mạng không bị diễn giải lại; chặn giả dòng log; không đi theo symlink; quyền file theo câu 6; giới hạn tần suất theo câu 7 |

`printf` trực tiếp trong app và trong một số command mẫu không thuộc phạm vi này.

## 6. Kế hoạch chuyển đổi

Mỗi bước build được và commit riêng trên `main`.

| Bước | Việc | Ai |
|---|---|---|
| 0 | Đưa `thirdparty/spdlog-1.17.0/include` và `LICENSE` vào git | Quân, sau khi Lang chốt câu 5 |
| 1 | Sửa `ARCHITECTURE.md`, `DESIGN-worker-event.md` | Dũng |
| 2 | LLD: API, bảng mức, xử lý lỗi, 10 ca test | Lan viết, Dũng duyệt |
| 3 | `ILog`, `StdoutLog`, `logWrite`, `LogInit(custom)`, `LogClose`; ca 1, 3, 5, 6, 9. **Chưa dùng spdlog** | Hưng, Vân |
| 4 | `SpdLog`, `LogInit(cfg)`, Makefile; các ca còn lại | Hưng, Vân |
| 5 | `platform/transport`: đưa log ra ngoài khóa; giới hạn tần suất và hạ mức `sample_msg` nếu Lang chọn | Long |
| 6 | App mẫu gọi `LogInit` và `LogClose`, kể cả ở nhánh `return 1` | Long |
| 7 | Review diff, rồi trình Lang duyệt cuối (G7) | Tú, Quân |

- **Giữ hệ thống chạy được:** sau bước 3 chưa có gì phụ thuộc spdlog. Sau bước 4 app cũ vẫn chạy như trước.
- **Quay lui:** bỏ lời gọi `LogInit` thì log về lại stdout. Muốn bỏ hẳn thì `git revert` bước 6 rồi bước 4; các chỗ gọi `LogPrint` không phải sửa lại.
- **Lưu ý cho Long:** `client/client.cpp` đang có thay đổi chưa commit của người khác. Phải xử lý xong thay đổi đó trước bước 6.

## 7. Review của Tú

**Kết luận (Tú, 23/12/2026, hai vòng, chỉ đọc; Quân chép): Đạt có điều kiện, trình Lang được.** Tú đồng ý phương án (b): `ILog` sau macro kiểu `printf`, ghi đồng bộ, spdlog trong một file `.cpp`, header-only, đưa `include/` + `LICENSE` vào git. Tú chỉ đọc nguồn, không biên dịch, không chạy test; các số [ĐÃ ĐO] là của Dũng, Tú không đo lại.

**Vòng 1 (bản 1): T1–T13.**

| # | Mức | Phát hiện | Xử lý trong đề xuất |
|---|---|---|---|
| T1 | Cao | Ghi file lỗi (đĩa đầy) thì `logger` của spdlog nuốt exception, lớp gói không biết, đường dự phòng không chạy, dòng log mất. Quân kiểm trên nguồn: đúng (`logger.h:31-43`, `details/file_helper-inl.h:71-75`) | Sửa: gọi thẳng từng sink, mỗi sink một `try` (mục 1.2, 1.3, 3.1, 3.6). Đóng |
| T2 | TB | Xoay file lỗi có thể để sink không còn file, dòng sau bị bỏ im lặng | Sửa: file lỗi thì ra stdout, thử mở lại theo `retryMs` (3.6). Dũng: chỉ hỏng hẳn khi mở lại cũng thất bại; Tú chấp nhận. Đóng sau N1 |
| T3 | TB | Vòng đời đối tượng log: use-after-free khi thoát hoặc khi `LogInit` lần hai | Sửa: con trỏ atomic, `LogClose` giữ đối tượng, `LogInit` khi đang mở trả `false` (3.8). Đóng sau N2 |
| T4 | TB | Độ trễ khi ghi đồng bộ nặng hơn mô tả: khóa sink dùng chung; có `LogPrint` trong khóa endpoint | Sửa: ghi đủ rủi ro; năm `LogPrint` đưa ra ngoài khóa (3.5). Đóng |
| T5 | TB | Bên ngoài kích được log không giới hạn | Sửa: mục 3.11, khuyến nghị làm đợt này (câu 7 cho Lang). Đóng; còn mở nếu Lang để backlog |
| T6 | TB, G5 | Mở file log chưa an toàn (symlink, FIFO, tự tạo thư mục, quyền 0644) | Sửa: kiểm đường dẫn trước mỗi lần mở, mặc định 0640 (3.4; câu 6 cho Lang). Thư mục người khác ghi được: chỉ cảnh báo; Tú chấp nhận, kèm điều kiện app chạy bằng root trên thiết bị thì từ chối. Đóng |
| T7 | TB | Mười ca test không bắt được T1, T3 | Sửa: vẫn 10 ca, thêm ca ghi file lỗi, ca `LogClose` khi bốn thread đang ghi (3.9). Đóng |
| T8–T13 | Thấp | Dung lượng thật khoảng 40 MB; in trùng dòng khi dự phòng; `std::mutex` ngoài `ILock` và DESIGN dòng 547; cấm registry của spdlog; hai phương án (e), (f) bị sót; chi tiết cho LLD | Sửa hoặc ghi tài liệu. Đóng |

**Vòng 2 (bản 2): N1–N7.** N1 (TB): hết bộ nhớ lúc đang xoay file để lại sink không còn file — Dũng sửa: mọi exception từ sink file đều coi là file hỏng (3.6). N2 (Thấp): danh sách giữ đối tượng phải là danh sách liên kết con trỏ thô, `StdoutLog` không bị hủy (3.8) — đã sửa. N7 (Thấp): thứ tự bước và câu 1 nêu phụ thuộc `platform/log` → `platform/lock` — đã sửa. N3–N6 (Thấp): ghi cho LLD (3.8). Tú không yêu cầu đọc lại sau ba chỗ sửa này; **phần sửa N1, N2, N7 Tú chưa đọc lại.**

**Tú đã kiểm và xác nhận:** ghi đồng bộ không tạo thread; `noexcept` + `catch (...)` + `StdoutLog` trên stack đủ giữ bảo đảm X12–X14; không lời gọi `LogPrint` nào dùng dữ liệu mạng làm chuỗi định dạng; `platform/log` → `platform/lock` không tạo vòng phụ thuộc; không có thay đổi kiến trúc âm thầm ngoài những gì mục 2 đã khai.

**Cổng PO:** G2 a (gồm phụ thuộc mới), G4, G5 (câu 6; câu 7 nếu để backlog). **Sự thật Tú hỏi thêm:** app chạy bằng user nào, thư mục log ở đâu, ai cần đọc log.

## 8. Quyết định của Lang (PO)

**Duyệt** theo khuyến nghị cả bảy câu (Lang, 23/12/2026, QĐ-038): "duyệt Q-007 theo khuyến nghị cả bảy câu. Log nằm trên máy triển khai, cần có cấu hình bật ghi log hay tắt ghi log. App chạy bằng root. SpdLog chạy trên nhiều phiên bản g++ nên phiên bản nào của g++ không quan trọng nhé". Hệ quả Quân ghi: (1) kiến trúc (b), đồng bộ, stdout + file xoay vòng khoảng 40 MB, mức mặc định INFO, vào git `include/` + `LICENSE`, quyền 0640, làm giới hạn tần suất đợt này, cho chạy riêng ca 9 với asan và ca 10 với tsan; (2) **thêm yêu cầu: có cấu hình bật/tắt ghi log**; (3) **app chạy bằng root** → theo điều kiện của Tú (T6), `LogInit` **từ chối** thư mục log mà người khác ghi được, không chỉ cảnh báo; (4) phiên bản g++ của máy triển khai: không cần xác nhận. Còn mở: loại đĩa chứa file log và kiến trúc CPU (Lang chỉ nói log nằm trên máy triển khai).

**Đổi câu 2 (Lang, 23/12/2026, QĐ-039):** ghi log qua một thread riêng của spdlog, thay cho ghi đồng bộ; các đoạn phân tích "đồng bộ" ở trên giữ nguyên làm lịch sử, hiện trạng xem `ARCHITECTURE.md` §4.8.

## 9. Phụ lục: những gì đã chạy thử

Ngày 23/12/2026, WSL2 Ubuntu 26.04.1, g++ 15.2.0, glibc 2.43, thư mục tạm ngoài repo, đã xóa sau khi chạy. Không chạy `make -C tests`.

1. **Biên dịch:** `g++ -std=c++17 -g -pthread -isystem <spdlog>/include -c proto.cpp`, thêm `-fsanitize=address,undefined` hoặc `-fsanitize=thread`. Tất cả qua. `proto.cpp` gồm `logger.h`, sink file xoay vòng và sink stdout. Mỗi thời gian ở mục 3.7 là **một lần đo**, chỉ dùng để so cỡ. Lần đo 7 file `src/` trên `/mnt/c` bị dừng giữa chừng vì quá lâu.
2. **Cấp phát:** link với `-Wl,--wrap=malloc` và thay `operator new` để đếm, rồi cho cả hai thất bại để thử hết bộ nhớ. Kết quả ở mục 3.6, giống nhau ở `-O0` và `-O2`. Lần này đo qua lớp `logger`.
3. **Thời gian ghi, bản 1:** 200 000 dòng ngắn ra file, `-O0`, một thread. Trung bình đo được là 57 micro giây (không flush) và 62 micro giây (flush từng dòng). Số này gồm hai lần đọc đồng hồ của chính bài đo; một lần đọc tốn 17,8 micro giây trên máy này. Trừ đi còn khoảng 22 và 26 micro giây. Dòng chậm nhất khoảng 8 đến 14 ms; chưa tách được phần nào do spdlog, phần nào do WSL lập lịch. `fprintf` ra file có bộ đệm: khoảng 0,4 micro giây, không đọc đồng hồ, không flush.
4. **Macro mới:** chép `platform`, `server`, `client`, `m2m` ra thư mục tạm, thay `ILog.h` bằng macro gọi `logWrite`, biên dịch bằng `-fsyntax-only -Wformat -Wformat-security`. Trước và sau khi thay đều 0 lỗi, 0 cảnh báo. Gồm 8 thư mục trong `tests/Makefile`, ba app và `node_management.cpp`.
5. **Đường dẫn hỏng:** mở `/proc/x/y.log` thì spdlog ném exception lúc tạo sink, nên `LogInit` phải bắt.

6. **Bản 2, gọi thẳng sink `_st`:** cùng cờ biên dịch.
   - Đĩa đầy giả lập bằng `RLIMIT_FSIZE`: qua `logger`, 10 dòng thì 6 lần lỗi mà không có exception nào ra ngoài; gọi thẳng sink thì ném `Failed flush to file`. Nới giới hạn thì chính sink đó ghi lại được.
   - Xoay file trong thư mục chỉ đọc: ném sau 103 ms, file còn 0 byte, dòng kế tiếp ghi được.
   - Trường hợp mở lại thất bại sau khi xoay (sink không còn file) **chưa tái hiện được**; kết luận ở mục 3.6 lấy từ đọc nguồn `file_helper-inl.h`.
   - Thời gian: 100 000 dòng ở `/tmp`, 2 000 dòng ở `/mnt/c`, một thread, chưa có `ILock`. Lần này không đọc đồng hồ quanh từng dòng nên số không phải trừ.

**Chưa kiểm:** hiệu năng trên thiết bị triển khai; đĩa đầy thật; nhiều thread cùng ghi (ca 10 sẽ kiểm).

[CẦN XÁC NHẬN: phiên bản g++ và kiến trúc CPU của máy triển khai? Mới biên dịch thử bằng g++ 15.2.0 trên x86_64.]

## 10. Bổ sung sau quyết định của Lang (QĐ-038)

Lang duyệt cả bảy câu theo khuyến nghị ngày 23/12/2026 và nói thêm ba ý. Chỗ nào ở các mục trên khác với mục này thì theo mục này.

1. **Cấu hình bật/tắt ghi log** [GIẢ ĐỊNH Quân]. `LogConfig` có thêm `enabled`, mặc định bật.
   - Tắt thì `LogPrint` trả về sau một lần đọc atomic: không ra stdout, không ra file, không mở file.
   - `toStdout` và `toFile` là hai công tắc riêng cho từng đích.
   - App mẫu đọc các giá trị này từ mục `[log]` trong file `ini` của app rồi truyền vào `LogInit`. `platform/log` không tự đọc `ini`.
2. **App chạy bằng root.** `LogInit` **từ chối** (trả `false`, log vẫn ra stdout) khi thư mục log cho user khác ghi. Mục 3.4 trước đây chỉ cảnh báo.
   - Hệ quả: đặt file log trên `/mnt/c` luôn bị từ chối, vì quyền ở đó luôn hiện 0777. Chạy thử và test phải dùng thư mục ở ổ Linux, ví dụ `mktemp -d`.
   - File do root tạo thuộc nhóm `root`. Quyền 0640 vì vậy chỉ có ích cho người vận hành khi thư mục log được gán nhóm phù hợp (setgid); không gán thì chỉ root đọc được.
3. **Phiên bản g++ của máy triển khai:** không cần xác nhận nữa.

**Còn mở:** [CẦN XÁC NHẬN: loại đĩa chứa file log trên máy triển khai? Kiến trúc CPU của máy đó?]
