# LLD — Tích hợp spdlog, gói sau `ILog`, bước 1

| | |
|---|---|
| Phiên bản | 1.2 (2026-12-24): sửa cho khớp code sau QĐ-039 (ghi qua thread log). Lịch sử ở mục 10 |
| HLD | `docs/ARCHITECTURE.md` §4.8 (lớp, luồng, `LogConfig`); `docs/DESIGN-worker-event.md` §5.4 (hết bộ nhớ), §5.5 (thứ tự dừng), §6 (khóa log là khóa cuối), §7 (luật log trong callback), §11 quyết định 6 |
| Đề xuất kiến trúc | `docs/DE-XUAT-KT-log-spdlog.md` (KT-20261223-01, bản 2), mục 3, 7 (Tú: T1–T13, N1–N7), 8, 10 |
| Quyết định | QĐ-038 (Lang duyệt phương án (b), 23/12/2026); **QĐ-039** (Lang, 23/12/2026: ghi qua một thread riêng của spdlog, thay cho ghi đồng bộ); sáu điểm bổ sung của Dũng (Quân chốt, mục 4.3) |
| Phiếu | `00_quan-ly/giao-viec/20261223-01-log-spdlog.md` |
| Code nền | `main` tại `e3ebe0c` |
| Nhánh thực hiện | `main` (QĐ-030) |
| Mẫu LLD | `docs/LLD-worker-ledger-step1.md`, `docs/LLD-ban-tin-thiet-bi-step2.md` |
| Tương thích | **Tương thích ngược ở mức mã nguồn và mức dây.** `LogPrint` và năm hằng mức giữ nguyên, chỉ thêm API. App phải build lại. Hành vi đổi ở mục 2.4 |
| Đổi kiến trúc mức hệ thống? | **Có** (thư viện mới, `platform/log` phụ thuộc `platform/lock`, cách build). Đã được Lang duyệt ở QĐ-038; thread log do Lang quyết ở QĐ-039. LLD chỉ chi tiết hóa, không thêm thay đổi kiến trúc |

---

## 1. Bối cảnh cần biết

- `platform/log/` hôm nay chỉ có `ILog.h` và `Makefile`. **Chưa có interface `ILog`**: file chỉ có năm hằng mức (`FATAL_LOG 0`, `ERROR_LOG 1`, `INFO_LOG 2`, `WARN_LOG 3`, `DEBUG_LOG 4`) và macro `LogPrint` gọi ba lệnh `printf`. Mức bị bỏ qua.
- Số mức **không** xếp theo độ nặng (INFO 2 nhỏ hơn WARN 3). Không được so sánh trực tiếp.
- `ILog.h` đang kéo theo `<stdio.h>`, `<stdlib.h>` cho nơi include. Giữ hai include này.
- Có 98 chỗ gọi `LogPrint`, chuỗi định dạng đều là hằng. Không sửa chỗ nào về cú pháp.
- `tests/Makefile` không biên dịch `platform/log`. Ngay khi macro gọi `logWrite`, phải thêm `log` vào `PLATFORM_DIRS`, nếu không link lỗi.
- `tests/test_main.cpp` chỉ lọc theo **đúng một** tên ca (argv[1]).
- `UdpEndpoint::sendTo` và `FifoEndpoint::sendTo` đang ghi log khi giữ `mLock` (trái DESIGN §6).
- `client/client.cpp` đang có thay đổi **chưa commit** (gửi `SET_GPIO` lặp 5 s). Sửa thêm trên đó, không ghi đè, không `restore`.
- Kiểu xuống dòng: trong git, `platform/log/Makefile` là CRLF; các file `.cpp`, `.h`, `tests/Makefile` sắp sửa là LF (cây làm việc hiện CRLF do `autocrlf=true`). Trước khi stage, giữ đúng kiểu của `HEAD`. File mới dùng LF.
- spdlog: `SPDLOG_PREVENT_CHILD_FD` chưa bật sẵn; `SPDLOG_FWRITE_UNLOCKED` không bật sẵn (giữ vậy, vì stdout được nhiều nơi cùng ghi). `rotating_file_sink` đóng file trước khi xoay, gọi `before_open` trước mỗi lần mở; mở lỗi thì thử 5 lần, mỗi lần ngủ 10 ms. Nhãn mức của spdlog cho WARN là `warning`.

## 2. Phạm vi

### 2.1 Trong phạm vi

`ILog`, `StdoutLog`, `SpdLog`, `LogConfig`, `LogInit`/`LogClose`/`setLogLevel`/`logWrite`, macro `LogPrint` mới, công tắc bật/tắt, stdout và file xoay vòng, đưa năm `LogPrint` ra ngoài khóa, giới hạn tần suất tám chỗ, hạ bốn dòng `sample_msg` xuống DEBUG, ba app mẫu gọi `LogInit`/`LogClose` và đọc mục `[log]`, 12 ca test.

### 2.2 Ngoài phạm vi

Công tắc chọn đồng bộ hay bất đồng bộ; cấu hình cỡ hàng đợi; đổi sang kiểu `{}`; đổi công tắc lúc đang chạy (chỉ đặt ở `LogInit`); `platform/log` đọc `ini`; `DbLoadingConfig`; `printf` trực tiếp trong app và command mẫu; rà log theo từng bản tin ở chỗ khác ngoài `sample_msg` (Dũng, mục 4.3); sửa X1/X2; sửa `thirdparty/`, `Makefile.inc`, `platform/Makefile`, Makefile của app; test chức năng của spdlog.

### 2.3 Chỗ khác đề xuất

| HLD / đề xuất | LLD | Lý do |
|---|---|---|
| `StdoutLog` là đối tượng không bao giờ hủy, con trỏ hiện hành khởi tạo hằng (3.8, N2) | Con trỏ hiện hành khởi tạo `nullptr`, nghĩa là "dùng `StdoutLog`". `StdoutLog` không giữ tài nguyên, dựng trên stack mỗi lần dùng | Cùng ý N2: không có đối tượng nào chết trước lời gọi log muộn; không cấp phát trong `noexcept` |
| File mới: `Log.cpp`, `SpdLog.cpp`, `SpdLog.h`, `tests/log_test.cpp` (mục 5) | Thêm `StdoutLog.h` (hiện thực trong `Log.cpp`), `LogRateLimit.h`, `include/app_log_config.h` | Đề xuất 3.11 để LLD chọn hàm chung; ba app dùng chung một hàm đọc `ini`, không tạo phụ thuộc mới giữa module `platform/*` |
| `-isystem` thêm vào `platform/log/Makefile` (3.7) | Gắn riêng cho `SpdLog.o` | File khác trong `platform/log` include nhầm spdlog thì build báo lỗi |
| N6: `LogClose` trả mức lọc về "in tất cả" | Chỉ khi log đang bật. Đang tắt thì giữ tắt | Quyết định của Dũng |
| Ghi đồng bộ (3.5) | Hàng đợi và một thread log của spdlog | QĐ-039 |
| 10 ca (3.9) | 12 ca: thêm ca công tắc và ca giới hạn tần suất; thư mục người khác ghi được gộp vào ca 7 | QĐ-038 |

### 2.4 Hành vi đổi

Sau `LogInit`: lọc theo mức (mặc định INFO), dòng có thời gian, mức, thread id; dòng ra stdout và file **trễ hơn** lời gọi `LogPrint`, và bị bỏ nếu hàng đợi đầy. Kể cả khi chưa `LogInit`: mỗi dòng tối đa 1023 byte nội dung, ký tự điều khiển bị thay, ba `printf` rời thành một `fwrite`. Bốn dòng `sample_msg` đổi mức; chưa `LogInit` thì vẫn in.

## 3. Ràng buộc (kiểm chứng được)

| # | Ràng buộc | Kiểm bằng |
|---|---|---|
| C1 | Chỉ `platform/log/SpdLog.cpp` include spdlog | grep 5.3 (1) |
| C2 | Chỉ dùng `spdlog::async_logger` và `spdlog::details::thread_pool` (1 thread) do `SpdLog` tự tạo và tự giữ. Không dùng `spdlog::logger` trực tiếp, registry, thread pool toàn cục (`init_thread_pool`), factory, sink `_mt`, `flush_every`; không include `spdlog/spdlog.h`, `spdlog/async.h` | grep 5.3 (2) |
| C3 | `platform/log` chỉ include header của mình và `../lock/ILock.h` (thêm spdlog trong `SpdLog.cpp`); khóa qua `LockFactory`; không tự viết `std::mutex`, `std::thread`. Thread log và mutex của hàng đợi nằm bên trong spdlog (QĐ-039) | grep 5.3 (3), (4) |
| C4 | `logWrite`, `ILog::write/flush/close`, `LogClose`, `setLogLevel` là `noexcept`, có `catch (...)` | đọc code |
| C5 | `logWrite` không cấp phát ở đường stdout; bộ đệm trên stack; giữ nguyên `errno` | đọc code, ca 3 |
| C6 | Chuỗi đã định dạng đưa sang backend như dữ liệu, không làm chuỗi định dạng | ca 5 |
| C7 | Trong khi giữ khóa log, và trên thread log, không gọi `LogPrint`, không gọi ngược ra platform; không ghi stdout hay file khi giữ khóa log | đọc code |
| C8 | Không `LogPrint` trong `mLock` ở `sendTo` của hai endpoint | đọc code |
| C9 | Backend đã công bố không bao giờ bị hủy | ca 9 chạy asan |
| C10 | Mỗi dòng ra stdout nhiều nhất một lần | ca 8, 10 |
| C11 | Không file nào được mở khi log tắt | ca 11 |
| C12 | `LogInit` không tạo thư mục; từ chối đường dẫn không an toàn, xét cả các thư mục tổ tiên | ca 7 |
| C13 | `apps-check` biên dịch app không có đường include của spdlog | `make -C tests apps-check` |
| C14 | Không sửa `thirdparty/`, `Makefile.inc`, `platform/Makefile` | `git diff --stat` |
| C15 | Thread gọi không bao giờ chờ hàng đợi: đầy thì bỏ dòng mới và đếm (`discard_new`) | đọc code; chưa có ca test |
| C16 | `LogClose` ghi hết hàng đợi và `join` thread log trước khi trả về | ca 2, 4 |
| C17 | Thread log chặn mọi signal | đọc code |

## 4. Thiết kế chi tiết

### 4.1 Hình 1: các lớp

```mermaid
classDiagram
  class ILog {
    <<interface>>
    +write(level, file, line, msg, len) bool
    +flush()
    +close()
    -mNextRetired ILog*
  }
  class StdoutLog {
    mặc định và dự phòng
    không giữ tài nguyên
  }
  class SpdLog {
    +create(cfg, error) SpdLog
    -mImpl Impl
  }
  class Impl {
    khóa ILock
    pool: 1 thread, hàng đợi 8192 dòng
    logger: async_logger
    closed
  }
  class BackendSink {
    chỉ chạy trên thread log
    sink stdout
    sink file xoay vòng
    trạng thái file hỏng
    +log(record)
    +finish()
  }
  class LogConfig {
    enabled, level
    toStdout, toFile, filePath
    maxFileSize, maxFiles
    fileMode, retryMs
  }
  class LogCpp["Log.cpp"] {
    +LogInit(cfg) bool
    +LogInit(custom) bool
    +LogClose()
    +setLogLevel(level)
    +logWrite(level, file, line, fmt, ...)
  }
  class LogRateLimit {
    +allow(now, dropped) bool
  }
  ILog <|.. StdoutLog : hiện thực
  ILog <|.. SpdLog : hiện thực
  SpdLog *-- Impl : pimpl
  LogCpp --> ILog : con trỏ atomic
  LogCpp ..> SpdLog : tạo
  LogCpp ..> LogConfig : đọc
  BackendSink ..> LogConfig : đọc
  Impl --> ILock : platform/lock
  Impl --> BackendSink : qua hàng đợi
  BackendSink ..> StdoutLog : cả hai đích lỗi, dòng báo file hỏng
  UdpEndpoint --> LogRateLimit : giới hạn tần suất
  FifoEndpoint --> LogRateLimit : giới hạn tần suất
```

| File | Nội dung |
|---|---|
| `platform/log/ILog.h` (sửa) | hằng mức, `ILog`, `LogConfig`, khai báo API, macro |
| `platform/log/StdoutLog.h` (mới) | `class StdoutLog` |
| `platform/log/Log.cpp` (mới) | trạng thái chung, `LogInit`, `LogClose`, `logWrite`, hiện thực `StdoutLog` |
| `platform/log/SpdLog.h`, `SpdLog.cpp` (mới) | `class SpdLog`; `BackendSink` nằm trong `SpdLog.cpp` |
| `platform/log/LogRateLimit.h` (mới) | `class LogRateLimit`, header-only |
| `include/app_log_config.h` (mới) | đọc mục `[log]` cho app mẫu |

### 4.2 Khai báo C++

#### `platform/log/ILog.h`

```cpp
#ifndef ILOG_H_CCPLATFORM
#define ILOG_H_CCPLATFORM
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/types.h>
#include <memory>
#include <string>

#define FATAL_LOG 0
#define ERROR_LOG 1
#define INFO_LOG  2
#define WARN_LOG  3
#define DEBUG_LOG 4

namespace CCLog {
	// Size of the formatted message buffer, terminating NUL included.
	constexpr size_t kMaxLogMessage = 1024;

	struct LogRegistry;

	class ILog {
		public:
			virtual ~ILog() = default;
			// msg is already formatted and sanitised. Returns false if the caller must write the
			// line to stdout itself.
			virtual bool write(int level, const char* file, int line, const char* msg, size_t len) noexcept = 0;
			virtual void flush() noexcept = 0;
			// Later write() calls return false.
			virtual void close() noexcept = 0;
		private:
			friend struct LogRegistry;
			ILog* mNextRetired = nullptr;   // published backends are kept, never destroyed
	};

	struct LogConfig {
		bool        enabled     = true;               // master switch
		int         level       = INFO_LOG;           // this severity and above
		bool        toStdout    = true;
		bool        toFile      = false;
		std::string filePath;                         // required when toFile is true
		size_t      maxFileSize = 10 * 1024 * 1024;   // bytes
		size_t      maxFiles    = 3;                  // old files kept
		mode_t      fileMode    = 0640;
		uint32_t    retryMs     = 10000;              // reopen interval of a broken file
	};

	// LogInit and LogClose are called from main only: LogInit before any platform thread exists,
	// LogClose after all of them are joined. LogInit returns false, changing nothing, if a log is
	// already open or the new one cannot be opened.
	bool LogInit(const LogConfig& cfg);
	bool LogInit(std::unique_ptr<ILog> custom);       // tests, or another library
	void LogClose() noexcept;
	// Changes the filter only: never turns a disabled log back on.
	void setLogLevel(int level) noexcept;

	void logWrite(int level, const char* file, int line, const char* fmt, ...) noexcept
		__attribute__((format(printf, 4, 5)));
}

#define LogPrint(LEVEL, ...) \
	do { ::CCLog::logWrite((LEVEL), __FILE__, __LINE__, __VA_ARGS__); } while (0)

#endif
```

`LogInit({})` mơ hồ giữa hai overload: luôn viết `CCLog::LogConfig{}`.

#### `platform/log/StdoutLog.h`

```cpp
#ifndef STDOUT_LOG_H_CCPLATFORM
#define STDOUT_LOG_H_CCPLATFORM
#include <atomic>
#include "ILog.h"

namespace CCLog {
	// One fwrite per line, format "<file> [ <line> ] <msg>\n" as before this step.
	class StdoutLog : public ILog {
		public:
			bool write(int level, const char* file, int line, const char* msg, size_t len) noexcept override;
			void flush() noexcept override;
			void close() noexcept override;
		private:
			std::atomic<bool> mClosed{false};
	};
}
#endif
```

`write`: `snprintf` vào `char out[kMaxLogMessage + 512]` theo `"%s [ %d ] %.*s\n"`; bị cắt (đường dẫn quá dài) thì ký tự cuối là `\n`; một `fwrite` ra `stdout`. `write` không tự `fflush` (giống hôm nay). `flush` gọi `fflush(stdout)`. Khi `StdoutLog` chạy thay một backend đang lỗi, hoặc in dòng báo của `LogInit`/`SpdLog`, nơi gọi phải gọi `flush()` ngay sau `write`: nếu stdout là pipe thì các dòng báo lỗi không được nằm lại trong bộ đệm.

#### `platform/log/SpdLog.h`

```cpp
#ifndef SPD_LOG_H_CCPLATFORM
#define SPD_LOG_H_CCPLATFORM
#include <memory>
#include <string>
#include "ILog.h"

namespace CCLog {
	// The only backend that uses spdlog; no spdlog type appears in this header.
	class SpdLog : public ILog {
		public:
			// nullptr and a reason in error if a sink cannot be created.
			static std::unique_ptr<SpdLog> create(const LogConfig& cfg, std::string& error) noexcept;
			~SpdLog() override;
			bool write(int level, const char* file, int line, const char* msg, size_t len) noexcept override;
			void flush() noexcept override;
			void close() noexcept override;
		private:
			struct Impl;
			explicit SpdLog(std::unique_ptr<Impl> impl);
			std::unique_ptr<Impl> mImpl;
	};
}
#endif
```

#### `platform/log/LogRateLimit.h`

Theo mẫu `Worker::post` (`worker.cpp:92–102`): dòng đầu luôn được ghi, sau đó mỗi khoảng một dòng kèm số dòng đã bỏ.

```cpp
#ifndef LOG_RATE_LIMIT_H_CCPLATFORM
#define LOG_RATE_LIMIT_H_CCPLATFORM
#include <stdint.h>
#include <chrono>

namespace CCLog {
	// At most one line per interval for one call site. Not thread-safe: the caller serialises
	// (its own lock, or a single thread).
	class LogRateLimit {
		public:
			static constexpr std::chrono::milliseconds kDefaultInterval{5000};

			explicit LogRateLimit(std::chrono::milliseconds interval = kDefaultInterval)
				: mInterval(interval) {}

			// true: log now; dropped = lines suppressed since the previous true.
			bool allow(std::chrono::steady_clock::time_point now, uint64_t& dropped) {
				if (mLogged && now - mLast < mInterval) {
					++mDropped;
					return false;
				}
				dropped = mDropped;
				mDropped = 0;
				mLogged = true;
				mLast = now;
				return true;
			}

		private:
			const std::chrono::milliseconds mInterval;
			std::chrono::steady_clock::time_point mLast;
			uint64_t mDropped = 0;
			bool mLogged = false;
	};
}
#endif
```

### 4.3 Công tắc bật/tắt (quyết định của Dũng, Quân chốt)

`enabled` là [GIẢ ĐỊNH Quân, QĐ-038] "công tắc tổng, mặc định bật", Lang lật lại được.

1. `enabled` tắt: `LogPrint` không ghi gì, kể cả `FATAL_LOG`; không tạo backend, không mở file; `LogInit` trả `true` và log coi là "đang mở".
2. `enabled` bật nhưng `toStdout` và `toFile` đều tắt: **coi như tắt** (để đường dự phòng không in ra stdout).
3. `LogClose` khi đang tắt: **giữ trạng thái tắt**. N6 (trả về "in tất cả") chỉ áp dụng khi đang bật. `LogInit` lần sau với `enabled` bật thì bật lại.
4. `setLogLevel` khi đang tắt không bật log.
5. App không gọi `LogInit` thì log ra stdout; muốn tắt phải gọi `LogInit` với `enabled` tắt.
6. `toFile` bật mà `filePath` rỗng: `LogInit` trả `false`. `toFile` tắt thì `filePath` bị bỏ qua.

### 4.4 `Log.cpp`

Trạng thái (tất cả khởi tạo hằng, nên `LogPrint` gọi trước `main` hay từ destructor tĩnh vẫn đúng):

```cpp
namespace {
	std::atomic<bool>  gEnabled{true};
	std::atomic<int>   gMinRank{0};          // 0 = everything
	std::atomic<ILog*> gBackend{nullptr};    // nullptr = StdoutLog
	bool               gOpen = false;        // main thread only
}
// struct LogRegistry { static ILog* sRetired; static void keep(ILog*) noexcept; };
// keep(): p->mNextRetired = sRetired; sRetired = p;   raw pointers, no allocation
```

Bảng mức (`severityRank` trong `Log.cpp`, ánh xạ spdlog trong `SpdLog.cpp`). Số mức lạ được coi là `ERROR_LOG` ở cả `logWrite`, `setLogLevel` và `LogConfig::level`.

| Hằng | Số | Độ nặng (rank) | `spdlog::level` | Nhãn trong file |
|---|---|---|---|---|
| `FATAL_LOG` | 0 | 4 | `critical` | `critical` |
| `ERROR_LOG` | 1 | 3 | `err` | `error` |
| `WARN_LOG` | 3 | 2 | `warn` | `warning` |
| `INFO_LOG` | 2 | 1 | `info` | `info` |
| `DEBUG_LOG` | 4 | 0 | `debug` | `debug` |

`FATAL_LOG` chỉ ghi, không dừng chương trình.

`logWrite`, giả mã:

```cpp
if (!gEnabled.load(std::memory_order_relaxed)) return;      // the one atomic read when disabled
level = normalise(level);                                   // unknown -> ERROR_LOG
if (severityRank(level) < gMinRank.load(std::memory_order_relaxed)) return;
const int savedErrno = errno;
char msg[kMaxLogMessage];
n = vsnprintf(msg, sizeof(msg), fmt, ap);
if (n < 0)                      copy fmt into msg (truncated the same way);
else if (n >= sizeof(msg))      overwrite the last 3 characters with "..."   // len = 1023
for each byte of msg: if (b < 0x20 || b == 0x7F) b = '?';   // includes '\n', '\t'
ILog* b = gBackend.load(std::memory_order_acquire);
if (b == nullptr || !b->write(level, file, line, msg, len)) {
	StdoutLog out;
	out.write(level, file, line, msg, len);
	if (b != nullptr) out.flush();                          // standing in for a failed or closed backend
}
errno = savedErrno;
```

Thân hàm bọc `try { } catch (...) { }`. Byte từ 0x80 trở lên giữ nguyên (UTF-8); cắt dòng có thể cắt giữa một ký tự nhiều byte [GIẢ ĐỊNH chấp nhận]. Ký tự thay là `?` [GIẢ ĐỊNH].

`LogInit`, `LogClose`:

```text
LogInit(cfg):
  gOpen                                  -> false
  !enabled || (!toStdout && !toFile)     -> gEnabled=false; gOpen=true; true
  toFile && filePath.empty()             -> WARN via StdoutLog; false
  b = SpdLog::create(cfg, error); !b     -> WARN "LogInit: <error>" via StdoutLog; false
  publish(b, cfg.level)
LogInit(custom):
  gOpen || !custom                       -> false
  publish(custom, INFO_LOG)
publish(b, level):
  gMinRank = rank(level); LogRegistry::keep(b.release());
  gBackend.store(release); gEnabled=true; gOpen=true
LogClose():
  !gOpen -> return                       // second call is harmless
  old = gBackend.exchange(nullptr, acq_rel); if (old) old->close()
  if (gEnabled) gMinRank = 0
  gOpen = false                          // gEnabled is left as it is
```

`LogInit` thất bại không đổi trạng thái nào; dòng WARN không in nếu log đang tắt. Dòng này ghi thẳng bằng `StdoutLog`, không lọc theo mức. Mức mặc định INFO áp dụng cho cả `LogInit(custom)` [GIẢ ĐỊNH].

### 4.5 `SpdLog.cpp`

Đầu file, trước mọi include spdlog: `#define SPDLOG_PREVENT_CHILD_FD`. Chỉ include `spdlog/async_logger.h`, `spdlog/details/log_msg.h`, `spdlog/details/thread_pool.h`, `spdlog/sinks/sink.h`, `spdlog/sinks/stdout_sinks.h`, `spdlog/sinks/rotating_file_sink.h`. Không định nghĩa `SPDLOG_COMPILED_LIB`, `SPDLOG_FWRITE_UNLOCKED`. Trong lớp này `write`, `close` che hàm POSIX: gọi `::open`, `::close`.

`Impl`: `std::unique_ptr<CCLock::ILock> lock` (`STD_MUTEX_LOCK`); `std::shared_ptr<spdlog::details::thread_pool> pool` (1 thread, `kQueueLines` = 8192); `std::shared_ptr<spdlog::async_logger> logger`; `bool closed`. Khóa bảo vệ ba thành viên sau, không bao giờ được giữ trong lúc ghi stdout hay file.

`BackendSink` (kế thừa `spdlog::sinks::sink`) giữ mọi thứ chạm tới stdout và file: `LogConfig mCfg`; `mOut` (`stdout_sink_st`, chỉ khi `toStdout`); `mFile` (`rotating_file_sink_st`, chỉ khi `toFile`, rỗng khi hỏng); `mBroken`, `mRetryAt`, `mRedirected`, `mNextDropReport`; con trỏ `mPool` để đọc số dòng bị bỏ. Sau `create`, nó chỉ chạy trên thread log nên không cần khóa.

Cả hai sink đặt `set_pattern("[%Y-%m-%d %H:%M:%S.%e] [%l] [%t] [%s:%#] %v")`. Bản ghi, dựng trên thread gọi nên mang thời gian và thread id của thread đó: `spdlog::details::log_msg(spdlog::source_loc{file, line, nullptr}, "", toSpd(level), spdlog::string_view_t(msg, len))`.

**Kiểm đường dẫn** `checkLogPath(path, mode)`, ném `std::runtime_error` kèm lý do:

```text
dir = phần trước '/' cuối ("." nếu không có '/', "/" nếu '/' ở đầu)
   dir tương đối thì ghép sau getcwd() để thành tuyệt đối
1. lstat từng thư mục từ "/" xuống tới dir (bỏ qua "//"). Mỗi cái phải:
   - tồn tại và là thư mục thật (symlink bị từ chối);
   - st_uid == 0 hoặc geteuid();
   - dir (thư mục log):       (st_mode & 022) == 0
   - thư mục tổ tiên của dir: (st_mode & 002) == 0, hoặc có sticky bit
2. lstat(path): ENOENT thì qua; có sẵn thì phải S_ISREG và st_uid == geteuid()
3. fd = ::open(path, O_WRONLY|O_CREAT|O_APPEND|O_NOFOLLOW|O_NONBLOCK|O_CLOEXEC, mode)
   fstat(fd): S_ISREG và st_uid == geteuid(); fchmod(fd, mode); ::close(fd)
```

Thông báo lỗi nêu đúng thư mục bị từ chối. Tổ tiên được phép cho **nhóm** ghi vì Ubuntu đặt `/var/log` là `root:syslog` 0775; nhóm đó do người quản trị quyết. Hệ quả cần ghi cho người vận hành: dùng thư mục riêng như `/var/log/ccplatform` (0750), không đặt file thẳng trong `/var/log`; trên thiết bị mà `/var/log` là symlink thì khai đường dẫn thật.

Gắn vào `spdlog::file_event_handlers::before_open` (chụp `fileMode` theo giá trị), nên chạy khi `LogInit` (trên `main`), **mỗi lần xoay file** và mỗi lần mở lại (trên thread log). Không tạo thư mục. `makeFileSink()` tạo `rotating_file_sink_st(filePath, maxFileSize, maxFiles, false, handlers)` rồi đặt pattern.

`create` tạo `BackendSink` trước (đường dẫn không an toàn thì lỗi ở đây, chưa có thread nào), rồi `thread_pool` với hai hàm: đầu thread chặn mọi signal, cuối thread gọi `BackendSink::finish()`; sau cùng là `async_logger` với `discard_new`. Sink được khai báo trước `Impl`, nên nếu bước sau thất bại thì thread log `join` xong sink mới bị hủy. `create` gói mọi bước trong `try`; `catch` thì đặt `error` và trả `nullptr`; phép gán `error` cũng phải nằm trong một `try` riêng, vì nó có thể ném `bad_alloc` trong hàm `noexcept`.

**`write`, trên thread gọi:**

```text
try {
  LockGuard g(*lock);                         // inside try: lock() may throw
  if (closed) return false;
  pool->post_log(logger, log_msg(...), discard_new)   // full queue: line dropped and counted
  return true
} catch (...) { return false; }               // bad_alloc while copying a line over ~250 bytes
```

`true` nghĩa là dòng đã vào hàng đợi **hoặc đã bị bỏ và đếm**; `logWrite` không in lại. `false` thì `logWrite` in ngay ra stdout. Gọi thẳng `pool->post_log`, không qua `logger->log()`, vì `logger` nuốt exception nên đường dự phòng sẽ không chạy.

**`BackendSink::log`, trên thread log:**

```text
reportDropped(): lost = pool->discard_counter(); if (lost && at least 1 s since the last report)
                 { reset counter; one WARN "log queue full, <lost> line(s) dropped" }
printed = false
if (out)  try { out->log(m); printed = true } catch (...) {}
filed = toFile && toFile(m)
if (!printed && !filed) StdoutLog: the line, then flush

toFile(m):
  if (!file) {                                 // broken
     if (now < retryAt) { ++redirected; return false }
     try { file = makeFileSink() } catch (...) { retryAt = now + retryMs; ++redirected; return false }
  }
  try { file->log(m); file->flush() }
  catch (...) {                                // any exception, bad_alloc included (N1)
     file.reset(); retryAt = now + retryMs
     if (!broken) { broken = true; StdoutLog: one WARN "log file unusable, using stdout" }
     ++redirected; return false
  }
  if (broken) { broken = false;                // only after write + flush succeeded
     try { one WARN "log file usable again, <redirected> line(s) redirected" to out and file } catch (...) {}
     redirected = 0 }
  return true
```

Các dòng báo không đi qua `LogPrint`. Dòng báo file hỏng in bằng `StdoutLog` rồi `flush()`. Giữa lúc đọc và lúc đặt lại bộ đếm có thể sót vài dòng bị bỏ không được đếm.

**`flush`:** đưa một yêu cầu flush vào hàng đợi, **không chờ**.

**`close`:** trong khóa, đặt `closed = true` và lấy `pool`, `logger` ra; nhả khóa rồi hủy `pool`. Hàm hủy của `thread_pool` xếp yêu cầu dừng vào cuối hàng đợi rồi `join`, nên mọi dòng đã vào hàng đợi được ghi trước. Thread log kết thúc bằng `finish()`: báo số dòng bị bỏ còn lại, flush, đóng file. `close` không có giới hạn thời gian.

### 4.6 Hình 2: luồng ghi một dòng

```mermaid
sequenceDiagram
  participant T as Thread gọi
  participant F as logWrite (Log.cpp)
  participant S as SpdLog
  participant L as Thread log (BackendSink)
  participant K as Sink spdlog
  participant D as StdoutLog (dự phòng)
  T->>F: LogPrint(mức, fmt, ...)
  F->>F: đọc atomic: đang bật? mức được ghi?
  alt tắt hoặc bị lọc
    F-->>T: trả về ngay
  else được ghi
    F->>F: định dạng vào bộ đệm trên stack, thay ký tự điều khiển
    alt chưa LogInit hoặc đã LogClose
      F->>D: một dòng ra stdout
    else đang mở
      F->>S: write
      S->>S: lấy khóa ILock
      alt đã đóng hoặc bad_alloc
        S-->>F: false
        F->>D: ghi dòng đó ra stdout, flush
      else hàng đợi còn chỗ
        S-)L: chép dòng vào hàng đợi
        S-->>F: true
      else hàng đợi đầy
        S->>S: bỏ dòng, tăng bộ đếm
        S-->>F: true
      end
    end
    F-->>T: trả về, errno giữ nguyên
  end
  Note over L: Chạy riêng, không ai chờ
  opt toStdout bật
    L->>K: sink stdout: log
  end
  opt toFile bật
    L->>K: sink file: log, flush
  end
  opt không đích nào ghi được
    L->>D: ghi dòng đó ra stdout, flush
  end
```

### 4.7 Hình 3: vòng đời và file hỏng

Chuyển giữa "ghi bình thường" và "file hỏng" xảy ra trên thread log; các chuyển còn lại trên `main`.

```mermaid
stateDiagram-v2
  state "Chưa mở (stdout, in tất cả)" as ChuaMo
  state "Mở, ghi bình thường" as Mo
  state "Mở, file hỏng (ra stdout)" as Hong
  state "Tắt (không ghi gì)" as Tat
  state "Đã đóng khi đang tắt (vẫn không ghi)" as DongTat

  [*] --> ChuaMo
  ChuaMo --> Mo: LogInit thành công
  ChuaMo --> ChuaMo: LogInit trả false
  ChuaMo --> Tat: LogInit với enabled tắt
  Mo --> Hong: sink file ném exception
  Hong --> Hong: hết retryMs, mở hoặc ghi vẫn lỗi
  Hong --> Mo: mở lại, ghi và flush được
  Mo --> ChuaMo: LogClose
  Hong --> ChuaMo: LogClose
  Tat --> DongTat: LogClose
  DongTat --> Mo: LogInit với enabled bật
  DongTat --> Tat: LogInit với enabled tắt
```

### 4.8 Thread và khóa

- Thread gọi: lọc mức, định dạng, đưa vào hàng đợi. Thread log (1 thread, `std::thread` của spdlog, ngoài `IThread`, QĐ-039): ghi stdout, ghi file, xoay file, mở lại file hỏng. Nó sống từ `LogInit` tới `LogClose` và chặn mọi signal.
- Khóa của `SpdLog` là khóa cuối cùng (DESIGN §6); bên trong chỉ lấy thêm mutex của hàng đợi spdlog. Thread log không lấy khóa của `SpdLog`. `StdoutLog` chỉ dùng khóa nội bộ của `FILE`.
- `LogClose` chạy song song với `write` là an toàn: thread còn giữ con trỏ cũ lấy khóa, thấy `closed`, trả `false`, dòng ra stdout. Dòng đó có thể ra trước các dòng còn trong hàng đợi.
- `gOpen` và danh sách giữ backend chỉ được chạm từ `main`.
- Không gọi `LogPrint` trong signal handler.

### 4.9 `platform/transport`: đưa log ra ngoài khóa và giới hạn tần suất (Long)

Tám chỗ, số dòng tại `e3ebe0c`. Mỗi chỗ một `CCLog::LogRateLimit` riêng, thành viên của endpoint; header include `../log/LogRateLimit.h`.

| # | File:dòng | Nội dung hôm nay | Đang trong khóa | Thành viên | Bảo vệ bởi |
|---|---|---|---|---|---|
| 1 | `UdpEndpoint.cpp:90` | datagram quá cỡ (WARN) | không | `mOversizeLimit` | thread nhận |
| 2 | `FifoEndpoint.cpp:248` | khung hỏng, frameLen (WARN) | không | `mBadFrameLimit` | thread nhận |
| 3 | `FifoEndpoint.cpp:256` | khung hỏng, pathLen (WARN) | không | `mBadPathLimit` | thread nhận |
| 4 | `UdpEndpoint.cpp:115` | `sendto` lỗi (ERROR) | **có** | `mSendFailLimit` | `mLock` |
| 5 | `FifoEndpoint.cpp:289` | đích không phải FIFO, `lstat` | **có** | `mNotFifoLimit` | `mLock` |
| 6 | `FifoEndpoint.cpp:295` | `open` để gửi lỗi | **có** | `mOpenFailLimit` | `mLock` |
| 7 | `FifoEndpoint.cpp:300` | đích không phải FIFO, `fstat` | **có** | `mFstatLimit` | `mLock` |
| 8 | `FifoEndpoint.cpp:308` | `write` lỗi | **có** | `mWriteFailLimit` | `mLock` |

Mỗi dòng thêm vào cuối chuỗi ` (%llu dropped since the last one)`. Giữ nguyên mức và phần còn lại của câu (test dựa vào chữ `over` ở chỗ 1).

Chỗ 1–3 (không khóa):

```cpp
uint64_t dropped = 0;
if (mOversizeLimit.allow(std::chrono::steady_clock::now(), dropped))
	LogPrint(WARN_LOG, "... (%llu dropped since the last one)", ..., (unsigned long long)dropped);
continue;   // FIFO: log before mPending.clear(), the message uses mPending.size()
```

Chỗ 4–8: quyết định trong khóa, ghi sau khi nhả khóa.

```cpp
enum class Fail { None, NotFifo, Open, Fstat, Write };   // UDP chỉ cần một cờ bool
Fail fail = Fail::None;
int err = 0; ssize_t n = 0; bool logIt = false; uint64_t dropped = 0;
{
	LockGuard g(*mLock);
	if (mState != State::Open) return -1;
	// lstat / open / fstat / write như cũ. Ở mỗi nhánh lỗi:
	//   err = errno (lấy ngay, trước ::close); fail = ...;
	//   logIt = <limit của nhánh>.allow(now, dropped);
	// fd đã mở luôn được ::close trong khối này.
}
if (fail == Fail::None) return len;
if (logIt) { /* switch (fail): LogPrint như cũ, dùng strerror(err) */ }
return -1;
```

Giá trị trả về khi gửi được giữ như cũ: FIFO trả `len`, UDP trả `n`. Chỗ 8 giữ phân biệt `n < 0 ? strerror(err) : "short write"`.

**`platform/message/sample_msg.cpp`:** đổi `INFO_LOG` thành `DEBUG_LOG` ở dòng 8, 11, 16, 23. Không rà thêm chỗ khác trong đợt này (Dũng).

### 4.10 App mẫu và mục `[log]` (Long)

`include/app_log_config.h`, header-only, include bằng đường tương đối `"../include/app_log_config.h"` nên không sửa Makefile nào. Đọc `ini` bằng `inicpp.h` giống `loadWorkerConfig`; **không** dùng `DbLoadingConfig` (đang hỏng).

```cpp
#ifndef APP_LOG_CONFIG_H_CCPLATFORM
#define APP_LOG_CONFIG_H_CCPLATFORM
#include <string>
#include "../platform/log/ILog.h"

namespace CCApp {
	// Reads section [log] of an ini file into cfg; keys not present keep their value.
	// present: the section exists. false: cannot read the file or a value is invalid
	// (cfg is then unchanged).
	inline bool loadLogConfig(const std::string& path, CCLog::LogConfig& cfg, bool& present);
}
#endif
```

| Khóa trong `[log]` | Giá trị | Trường |
|---|---|---|
| `enabled` | `true`/`false` | `enabled` |
| `level` | `fatal`, `error`, `warn`, `info`, `debug` | `level` |
| `to_stdout` | `true`/`false` | `toStdout` |
| `to_file` | `true`/`false` | `toFile` |
| `file` | đường dẫn | `filePath` |
| `max_size_mb` | 1..1024 | `maxFileSize` (nhân 1048576) |
| `max_files` | 1..100 | `maxFiles` |

Tên khóa và khoảng giá trị là [GIẢ ĐỊNH]. `fileMode`, `retryMs` không đọc từ `ini`. Toàn bộ thân hàm trong `try`/`catch`; số phải là chuỗi chữ số trọn vẹn (như `parseUnsigned`); sai thì in một dòng ERROR nêu khóa và trả `false`; khóa lạ bỏ qua. Trong `inicpp`, `#` và `;` là dấu comment.

```ini
[log]
enabled = true
level = info
to_stdout = true
to_file = true
file = /var/log/ccplatform/server.log   ; directory must exist, mode 0750 or stricter
max_size_mb = 10
max_files = 3
```

Ba app (`server/server.cpp`, `client/client.cpp`, `m2m/client.cpp`; `m2m` theo đề xuất mục 5), mục `[log]` nằm trong cùng file `argv[1]` với cấu hình worker, đọc **trước** `loadWorkerConfig`:

```cpp
CCLog::LogConfig logCfg;
bool logPresent = false;
if (argc > 1 && CCApp::loadLogConfig(argv[1], logCfg, logPresent) && logPresent)
	CCLog::LogInit(logCfg);   // on failure it has printed the reason; logs stay on stdout
```

- Không có `ini` hoặc không có `[log]` thì không gọi `LogInit`: app chạy như hôm nay [GIẢ ĐỊNH].
- Gọi `CCLog::LogClose()` trước **mọi** `return`, sau `MessageRouter::Close()`: `server.cpp` hai chỗ (dòng 44, 55), `client.cpp` ba chỗ (62, 73, 117), `m2m/client.cpp` mọi `return` của `main` (dòng 64, 78).
- Client và server không được dùng chung một đường dẫn file.
- `enabled = false` không tắt các `printf` trực tiếp của app.

### 4.11 Build

**`platform/log/Makefile`** (giữ CRLF), thêm sau khối khai báo `OBJDIR`, `OBJECTS`:

```make
SPDLOG_INC = -isystem $(ROOT_DIR)/thirdparty/spdlog-1.17.0/include
$(OBJDIR)/SpdLog.o: CXXFLAGS += $(SPDLOG_INC)
```

`SOURCES` dùng wildcard nên `Log.o`, `SpdLog.o` tự vào `libccplatform.a`.

**`tests/Makefile`** (Vân):

1. `PLATFORM_DIRS := thread lock utils log worker command message transport messaging`
2. Trong `define CONFIG`, dòng biên dịch thêm `$$$$(EXTRA)` (bốn dấu `$` để mở rộng lúc chạy recipe): `$$(CXX) $$(BASE) $(2) $$$$(EXTRA) -MMD -MP -c $$$$< -o $$$$@`
3. Sau ba dòng `$(eval $(call CONFIG,...))`:

```make
$(foreach c,plain asan tsan,build/$(c)/platform_log_SpdLog.o): EXTRA := -isystem ../thirdparty/spdlog-1.17.0/include
```

`run_ledger_oom` và `demo` tự nhận hai object mới qua filter `platform_%`. Lần build đầu mỗi cấu hình chậm thêm hơn một phút trên `/mnt/c`. Không sửa `Makefile.inc`, `platform/Makefile`, Makefile của app. Kiểm `platform/log/Makefile` bằng `make -C platform/log ROOT_DIR=$(pwd)`; `make` gốc hỏng (X1) không thuộc việc này.

## 5. Kế hoạch test

### 5.1 `tests/log_test.cpp` (Vân)

Chỉ kiểm lớp gói. Quy ước chung:

- Thư mục tạm bằng `mkdtemp("/tmp/cclog-XXXXXX")`, không dùng `/mnt/c`.
- ⚠️ Từ QĐ-039, dòng log **chưa chắc đã ra** khi `LogPrint` trả về. Ca dùng `SpdLog` phải gọi `LogClose` trước khi đọc file hay stdout; `flush()` không chờ. Ca dùng `ILog` giả hoặc `StdoutLog` không bị ảnh hưởng.
- Bắt stdout: `fflush`, `dup` fd 1, `dup2` sang file tạm, khôi phục sau khi `fflush`. Khôi phục **trước** khi `CHECK` (khung test in bằng stdout).
- Cuối mỗi ca (kể cả khi `REQUIRE` thoát sớm, dùng RAII) gọi `resetLog()`: `LogClose(); LogInit(std::make_unique<StdoutLog>()); LogClose();` để trả về "bật, in tất cả". Thiếu bước này thì ca tắt log làm câm các ca sau.
- Ca 1, 3, 5, 6, 9 không cần spdlog; ca 3, 5, 6 dùng một `ILog` giả ghi lại bản tin.

| # | Tên ca | Kịch bản | Mong đợi |
|---|---|---|---|
| 1 | `log_default_goes_to_stdout` | Chưa `LogInit`, ghi một dòng mỗi mức | Stdout đúng `<file> [ <line> ] <msg>` cho cả năm |
| 2 | `log_init_writes_to_file` | `toFile`, `umask(0077)`, `maxFileSize` 2048, ghi 100 dòng | File có nội dung, `log_test.cpp:<line>`; file đang ghi và file cũ gần nhất đều quyền 0640. spdlog đặt số trước đuôi: `a.log` xoay thành `a.1.log`, không phải `a.log.1` |
| 3 | `log_level_filter_and_runtime_change` | `setLogLevel(WARN_LOG)`; ghi năm mức; rồi `setLogLevel(DEBUG_LOG)`; đặt `errno` trước một lời gọi | Lần đầu chỉ FATAL, ERROR, WARN; sau đổi đủ năm; `errno` không đổi |
| 4 | `log_level_mapping` | `level = DEBUG_LOG`, ghi năm mức ra file | Nhãn `[critical] [error] [warning] [info] [debug]` |
| 5 | `log_text_is_not_reinterpreted` | `LogPrint(ERROR_LOG, "%s", "{} %s %n\nX\x7f")` | `{} %s %n` nguyên văn; `\n` và 0x7F thành `?`; một bản ghi |
| 6 | `log_long_line_is_truncated` | Nội dung 1023 và 5000 ký tự | 1023: nguyên vẹn; 5000: `len == 1023`, kết thúc `...` |
| 7 | `log_init_rejects_unsafe_path` | (a) thư mục không có; (b) đường dẫn là symlink; (c) là FIFO không bên đọc; (d) thư mục 0770; (e) 0777; (f) `toFile` mà `filePath` rỗng; (g) thư mục 0700 nằm trong một thư mục 0777 không sticky (đặt quyền bằng `chmod`, vì `umask` cắt bớt quyền của `mkdir`) | Mỗi trường hợp `LogInit` trả `false` ngay, không treo, không tạo file hay thư mục, đích của symlink không đổi, dòng sau đó ra stdout |
| 8 | `log_file_write_error_falls_back` | Tiến trình con, stdout là pipe, `SIGXFSZ` bỏ qua, `RLIMIT_FSIZE` mềm 4096, `retryMs` 100; ghi 100 dòng đánh số; nâng giới hạn, ngủ 200 ms, ghi một dòng. Chạy hai lần: `toStdout` tắt và bật | Không chết; tắt: mỗi dòng có trọn trong file hoặc đúng một lần ở stdout; bật: mỗi dòng đúng một lần ở stdout; dòng sau cùng vào file; có dòng báo hỏng và dùng lại |
| 9 | `log_lifecycle` | `ILog` giả trả `false`; `LogInit` lần hai; `LogClose` hai lần; mở lại | Dòng ra stdout khi backend trả `false`; lần hai trả `false`, không đổi gì; đóng hai lần vô hại; mở lại được |
| 10 | `log_threads_and_close` | `toStdout` tắt, `toFile`; bốn thread ghi 2000 dòng mỗi thread; `LogClose` giữa chừng | File cộng stdout đủ đúng 8000 dòng, không trùng, không vỡ |
| 11 | `log_disabled_writes_nothing` | `enabled` tắt kèm `toFile`; `FATAL_LOG`; `setLogLevel`; `LogClose`; cả hai đích tắt; `loadLogConfig` với `ini` có `enabled = false` và với giá trị sai | `LogInit` trả `true`; stdout rỗng kể cả sau `setLogLevel`, `LogClose`; file không được tạo; đọc `ini` đúng, giá trị sai trả `false` |
| 12 | `log_rate_limit` | `LogRateLimit` với thời gian giả; rồi mở UDP `127.0.0.1:39085`, gửi 20 datagram 2049 byte và một datagram 1 byte, đợi callback | Lớp: true (0), ba lần false, true (3) sau 5 s; endpoint: đúng một dòng WARN chứa `over` |

Trên code cũ cả file không biên dịch (API chưa có); về hành vi, ca 3, 5, 6 sẽ đỏ. **Chưa kiểm.** Phần kiểm `loadLogConfig` của ca 11 cần `include/app_log_config.h`. Năm chỗ gửi lỗi và hai chỗ khung FIFO hỏng không có ca riêng: kiểm bằng đọc code.

**Cần Vân rà sau QĐ-039** (đọc `tests/log_test.cpp`, chưa chạy):

| Ca | Vấn đề | Mức |
|---|---|---|
| 8 `log_file_write_error_falls_back` | Ca ghi 100 dòng rồi nâng `RLIMIT_FSIZE` ngay. Giới hạn áp cho cả tiến trình, mà thread log có thể chưa ghi tới 4096 byte, nên file có thể không hỏng: `onStdout > 0` và dòng báo hỏng sẽ đỏ, lúc được lúc không. Phải đợi file hỏng thật (thấy dòng báo ở stdout) rồi mới nâng giới hạn | **Phải sửa** |
| 10 `log_threads_and_close` | Đủ đúng 8000 dòng chỉ vì trước `LogClose` có nhiều nhất 7600 dòng trong hàng đợi 8192. Tăng số dòng hoặc giảm hàng đợi thì ca đỏ do bỏ dòng, không phải lỗi. Ghi rõ điều kiện này trong ca | Rà |
| 2 `log_init_writes_to_file`, 4 `log_level_mapping` | Đọc file sau `LogClose` nên vẫn đúng. Phải giữ thứ tự đó | Rà |
| 9 `log_lifecycle` | Dùng `ILog` giả nên không kiểm vòng đời của `SpdLog` và thread log. Nên chạy thêm ca 10 với asan | Rà |
| Ca mới | Chưa có ca nào cho hàng đợi đầy: thread gọi không chờ, có dòng "log queue full", tổng dòng ghi và dòng bỏ khớp | Thiếu |

### 5.2 Cách chạy (QĐ-025: chỉ các ca này, tuần tự, trong WSL)

```bash
cd /mnt/c/Works/ccplatform
make -C tests build/run_tests_plain
for t in log_default_goes_to_stdout log_init_writes_to_file log_level_filter_and_runtime_change \
         log_level_mapping log_text_is_not_reinterpreted log_long_line_is_truncated \
         log_init_rejects_unsafe_path log_file_write_error_falls_back log_lifecycle \
         log_threads_and_close log_disabled_writes_nothing log_rate_limit; do
  ./tests/build/run_tests_plain "$t" || echo "FAILED $t"
done
make -C tests build/run_tests_asan && ./tests/build/run_tests_asan log_lifecycle
make -C tests build/run_tests_tsan && for i in 1 2 3 4 5; do ./tests/build/run_tests_tsan log_threads_and_close; done
make -C tests apps-check
make -C tests demo
```

`apps-check` và `demo` là kiểm build.

### 5.3 Kiểm layering (chạy ở thư mục gốc repo)

```bash
# (1) only SpdLog.cpp includes spdlog
grep -rnE '#include.*spdlog/' platform include server client m2m tests | grep -v '^platform/log/SpdLog.cpp:'   # expect: none
# (2) no plain logger / registry / global pool / factory / mt sinks (async_logger and details::thread_pool are allowed)
grep -rnE 'spdlog/(spdlog|async)\.h|spdlog::(logger|get|register|create_async|init_thread_pool|thread_pool|flush_every)|_sink_mt' platform   # expect: none
# (3) platform/log depends only on lock
grep -rnE '#include "\.\./' platform/log | grep -v '\.\./lock/ILock\.h'                                       # expect: none
# (4) no raw thread or mutex in platform/log (the log thread belongs to spdlog; pthread_sigmask only blocks its signals)
grep -rnE 'std::(mutex|thread|lock_guard|condition_variable)|pthread_' platform/log | grep -v 'pthread_sigmask'  # expect: none
# (5) untouched
git diff --stat HEAD -- thirdparty Makefile.inc platform/Makefile server/Makefile client/Makefile m2m/Makefile  # expect: none
```

`thirdparty/spdlog-1.17.0` hiện chưa vào git nên lệnh (5) không thấy được việc sửa trong đó: người làm không mở file ở đó để ghi.

## 6. File và người làm

| Người | File | Việc |
|---|---|---|
| Quân | `thirdparty/spdlog-1.17.0/include/`, `LICENSE` | `git add` đúng hai mục này, trước commit đầu tiên có `SpdLog.cpp` (QĐ-038) |
| Hưng | `platform/log/ILog.h`, `StdoutLog.h`, `Log.cpp`, `SpdLog.h`, `SpdLog.cpp`, `LogRateLimit.h`, `Makefile` | 4.2–4.8, 4.11 |
| Long | `platform/transport/UdpEndpoint.h`, `UdpEndpoint.cpp`, `FifoEndpoint.h`, `FifoEndpoint.cpp` | 4.9 |
| Long | `platform/message/sample_msg.cpp` | hạ mức |
| Long | `include/app_log_config.h`, `server/server.cpp`, `client/client.cpp`, `m2m/client.cpp` | 4.10; không ghi đè thay đổi `SET_GPIO` chưa commit |
| Vân | `tests/Makefile`, `tests/log_test.cpp` | 4.11, mục 5 |

## 7. Thứ tự làm và kiểm

| Commit | Nội dung | Người | Kiểm trước khi commit |
|---|---|---|---|
| 0 | `thirdparty` (`include/`, `LICENSE`) | Quân | `git status` chỉ có hai mục đó |
| 1 | `Log: ILog facade and stdout backend` — `ILog.h`, `StdoutLog.h`, `Log.cpp` (chưa có `LogInit(cfg)`), `tests/Makefile` thêm `log`, ca 1, 3, 5, 6, 9. **`ILog.h` và `tests/Makefile` phải cùng commit** | Hưng, Vân | năm ca, `apps-check`, `demo` |
| 2 | `Log: spdlog backend` — `SpdLog`, `LogInit(cfg)`, hai Makefile, `app_log_config.h`, ca 2, 4, 7, 8, 10, 11 | Hưng, Long, Vân | các ca, ca 9 asan, ca 10 tsan, `apps-check`, grep 5.3 |
| 3 | `Transport: rate-limit externally triggered logs, log outside locks` — `LogRateLimit.h`, transport, `sample_msg`, ca 12 | Hưng (header), Long, Vân | ca 12, `demo` |
| 4 | `Apps: configure logging from [log]` | Long | `apps-check`, `demo`, chạy thử server và client với file log trong `mktemp -d` |
| 5 | Review diff; trình Lang (G7) | Tú, Quân | |

Mỗi commit build được. Trước commit 4, phải xử lý xong thay đổi chưa commit ở `client/client.cpp` (Quân quyết cách commit). Quay lui: bỏ lời gọi `LogInit` thì log về stdout.

Trong lúc làm, nếu thấy cần thêm thread, phụ thuộc mới giữa module `platform/*`, hoặc đổi chữ ký `LogPrint`: **dừng phần đó** và báo Quân.

## 8. Điểm còn thiếu và rủi ro đã biết

1. **Còn log trong khóa, không sửa đợt này (backlog):**
   - `UdpEndpoint::open` (`UdpEndpoint.cpp:41, 46, 52, 59`) và `FifoEndpoint::open` cùng `checkOwnFifo` (`FifoEndpoint.cpp:106, 110, 163, 172, 176, 180, 186, 198`), dưới `mLock`. Chỉ chạy khi mở kênh, chưa có ai gửi, nên hại rất ít.
   - `lookupOrLearn` (`FifoEndpoint.cpp:90`), dưới khóa registry. Một lần mỗi tiến trình.
2. **Còn log INFO theo từng bản tin, không sửa đợt này (backlog):** `SampleRequestCommand.cpp:17, 26`, `SampleResponderCommand.cpp:20`. Chỉ là command mẫu.
3. Giữa lúc `checkLogPath` kiểm và lúc spdlog mở file vẫn có khoảng hở. Chuỗi thư mục đã kiểm không cho user thường ghi, nên chỉ root hoặc nhóm được cấp quyền mới tráo được.
4. [CẦN XÁC NHẬN: loại đĩa chứa file log và kiến trúc CPU của máy triển khai?]
5. **Hàng đợi đầy thì mất dòng mới**, không phân biệt mức. Cỡ 8192 và cách bỏ dòng mới là [GIẢ ĐỊNH Quân, QĐ-039]; chưa đo trên máy triển khai.
6. **Mất các dòng cuối** khi crash, `std::terminate`, `SIGKILL` hoặc thoát mà không gọi `LogClose`.
7. **`LogClose` chờ không giới hạn** nếu đĩa treo hoặc stdout là pipe không ai đọc.
8. Không `fork` rồi chạy tiếp mà không `exec` khi log đang mở: tiến trình con không có thread log.
9. Hàng đợi chiếm bộ nhớ ngay từ `LogInit`, ước tính trên 2 MB (chưa đo).
10. Phần thread log mới chỉ được build (QĐ-039). Chưa chạy test, Tú chưa review.

## 9. Duyệt của Dũng (23/12/2026)

**Kết luận: Duyệt, đã sửa trực tiếp thành bản 1.1.**

| Điểm | Phán quyết |
|---|---|
| Con trỏ `nullptr` nghĩa là `StdoutLog`, dựng trên stack | Đồng ý. Đúng ý N2 và đơn giản hơn: không có đối tượng nào để hủy |
| `StdoutLog.h`, `LogRateLimit.h` | Đồng ý. Nằm trong `platform/log`; `transport` vốn đã include `platform/log` |
| `include/app_log_config.h` | Đồng ý, **không phải G2 a**. Header của app, nằm ngoài `platform/`, không vào `libccplatform.a`; chiều phụ thuộc là app dùng `platform/ini` và `platform/log`. Không file nào trong `platform/` được include nó |
| `-isystem` chỉ cho `SpdLog.o` | Đồng ý. Đã thử hai Makefile trên bản sao rút gọn: build được |
| 12 ca test | Đồng ý. Không ca nào kiểm lại spdlog: ca 2 và 4 kiểm quyền file và bảng mức của lớp gói |
| `m2m/client.cpp` gọi `LogInit` | Đồng ý, đã có trong đề xuất mục 5 |
| Không có `[log]` thì không gọi `LogInit`; tên khóa `ini`; thay bằng `?`; tối đa 1023 byte | Đồng ý |
| `StdoutLog` không `fflush` từng dòng | **Sửa:** đúng cho đường mặc định, nhưng phải flush khi chạy thay backend lỗi |
| Kiểm đường dẫn chỉ xét thư mục cha | **Sửa:** kiểm cả chuỗi tổ tiên trong đợt này. App chạy root, và việc kiểm chỉ thêm một vòng lặp |
| Thư mục cha là symlink thì từ chối | Đồng ý, áp dụng cho cả chuỗi |
| Hai điểm mức Thấp (log trong khóa khi `open`, INFO theo bản tin) | Không sửa đợt này, ghi backlog (mục 8). Bổ sung `UdpEndpoint::open`, bản 1.0 chưa liệt kê |

Các chỗ đã sửa: bảng đầu, C12, 4.2 (`StdoutLog`), 4.4 (`logWrite`), 4.5 (`checkLogPath`, `create`, dòng báo), 4.9 (giá trị trả về), ca 2, ca 7, mục 8, mục 9.

Đã thử ngoài repo, WSL, g++ 15.2.0:

- Bốn header ở mục 4.2 biên dịch với `-std=c++17 -Wall -Wextra`: 0 cảnh báo.
- Hàm kiểm chuỗi thư mục với 11 đường dẫn: nhận 0750 dưới `/tmp` và dưới một thư mục 0775; từ chối 0770, thư mục trong 0777, symlink, thư mục không có, `/tmp`, `/mnt/c`, `/var/log`.
- `inicpp`: chú thích `;` cuối dòng và khoảng trắng được cắt khỏi giá trị `file`; khóa lặp thì lấy giá trị sau; `to_file=` cho chuỗi rỗng, nên phải coi là giá trị sai.

Gợi ý cho Tú khi review code: xem lại `checkLogPath`, nhất là việc cho nhóm ghi ở thư mục tổ tiên.

## 10. Lịch sử thay đổi

| Bản | Ngày | Nội dung |
|---|---|---|
| 1.0 | 2026-12-23 | Lan viết |
| 1.1 | 2026-12-23 | Dũng duyệt, có sửa (mục 9) |
| 1.2 | 2026-12-24 | Dũng sửa cho khớp code sau QĐ-039: `SpdLog` ghi qua `async_logger` và `thread_pool` một thread thay cho ghi đồng bộ dưới khóa. Sửa bảng đầu, 2.2–2.4, C2, C3, C7, thêm C15–C17, các hình 4.1 và 4.6, mục 4.5, 4.7, 4.8, 5.1 (các ca cần rà), 5.3 (lệnh 2, 4), mục 8. Mục 9 giữ nguyên như lúc duyệt |
