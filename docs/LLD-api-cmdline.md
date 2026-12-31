# LLD: API công khai `platform/api`, header `include/`, app `cmdline/`, cấu hình mạng

| | |
|---|---|
| Phiên bản | 1.3 (31/12/2026, QĐ-112): `nemgmt_perf_t` thêm danh sách counter, cmdline in seq, tuổi mẫu, chu kỳ. 1.2 (30/12/2026): khớp code đã commit (`c21699e..1407b2d`) và review code, §8. 1.1 (30/12/2026): đã sửa theo review của Dũng (D1–D9) và Tú (L1–L12), §8 |
| Người viết | Lan |
| HLD | `docs/DE-XUAT-KT-api-cmdline.md` (KT-20261230-01), Lang duyệt (QĐ-102): phương án A, sáu câu §8 chọn (a), mạng riêng, IP cố định. Dũng đang cập nhật `ARCHITECTURE.md`, `DESIGN-worker-event.md` song song |
| Code nền | `main` `c21699e` |
| Nhánh thực hiện | `main` (QĐ-030) |
| Mức | M4 đã duyệt, code như M3 |
| Mẫu trình bày | `docs/LLD-peermgmt-module.md` |

Trong tài liệu này, "§P x.y" là mục x.y của đề xuất. Lý do đã có ở đề xuất thì không chép lại.

## 1. Bối cảnh cần biết

- **Command** kế thừa `ICommand` (`platform/command/ICommand.h`), chỉ được dựng, gọi, hủy trên thread worker của nó. `WorkerManagement::create<T>` chép tham số vào một factory (`platform/worker/worker.h:279`), worker gọi factory rồi xóa ngay (`worker.cpp:266`), nên sau khi dựng chỉ command giữ các đối số.
- Factory hoặc command có thể bị hủy **trên thread gọi `create`** (hàng đợi đầy: `Worker::post` hủy event khi hàm trả về, `worker.cpp:65`–`108`) hoặc trên thread worker (dựng ném exception `worker.cpp:255`–`273`; dừng: `dropEvents`, `destroyAllCommands`, `worker.cpp:219`–`235`).
- Exception thoát khỏi callback command làm worker dừng command đó (`worker.cpp:292`–`311`), không ai báo kết quả.
- `onReplyTimeout`, `onShutdown`: xem `ICommand.h`. Trong `onShutdown` không đặt được timer.
- `WorkerManagement::Shutdown()` gọi trên worker chỉ ghi log rồi bỏ qua (`worker.cpp:725`–`731`).
- `MessageRouter::onReceive` chạy trên thread nhận của endpoint; `openEndpoint` đăng ký kênh **trước** khi mở (`MessageRouter.cpp`, comment "Registered before open()"), gói đầu có thể tới trước khi `openUdp` trả về.
- Địa chỉ UDP là `uint64_t = (IPv4 network order << 16) | port` (`platform/transport/PeerAddress.h`); `fromAddr` của `onReceive` cùng dạng đó.
- `loadPeerMgmt` chỉ gọi trên main, sau `WorkerManagement::Init` và `MessageRouter::Init`, trước khi mở cổng (`platform/messaging/PeerFeature.h`). Nó đăng ký luôn responder heartbeat và getdeviceinfo.
- `FwUpdateCommand` gọi callback đúng một lần nếu đã được dựng, kể cả từ destructor với `Internal` (`FwUpdateCommand.cpp:145`); `onShutdown` báo `Cancelled` (`:193`). `GetDeviceInfoCommand` không có `onShutdown`.
- `server` và `client` viết cứng địa chỉ (`server/server.cpp` `openUdp("127.0.0.1", 3388)`; `client/client.cpp:292`, `:298`).
- `inicpp` coi `#` và `;` là comment ở bất kỳ đâu trên dòng.

## 2. Phạm vi

### 2.1 Trong phạm vi

Ba header công khai; `platform/api`; `DeviceRequestCommand`, `PerfGetCommand`; `NetworkIni` và lọc IP nguồn; sửa `server`, `client`, ini mẫu; app `cmdline/`; Makefile, `nemgmt.bb`, `.gitignore`; test.

### 2.2 Ngoài phạm vi

Giới hạn log INFO theo từng request của responder firmware (`FwResponderCommands.cpp:102`–`106`, `187`–`190`): **ghi backlog** (L10); tiến độ và hủy riêng cho nâng cấp firmware; callback báo online/offline; xác thực, mã hóa, chữ ký ảnh; nối phần cứng thật; kênh FIFO trong API; viết lại `client` trên API; phân giải tên máy, IPv6; đổi định dạng bản tin (không đổi MsgID nào).

**Tương thích ngược: có.** Không đổi bản tin trên dây, không đổi chữ ký hàm đang dùng. Thêm giá trị `Cancelled` vào cuối hai enum (§4.4). Từ khi phát hành, ba header `include/nemgmt_*.h` là API công khai (đổi không tương thích qua G2).

### 2.3 Chỗ khác đề xuất

Không đổi kiến trúc. Các điểm chi tiết khác hoặc thêm, cần Dũng xem:

| Đề xuất | LLD | Lý do |
|---|---|---|
| §P 5.2: `nemgmt_config_t` không có địa chỉ server | Thêm `server_ip`, `server_port` | `cmdline -s ip[:port]` (§P 5.6) cho bỏ cổng, còn `openPeer` có `ip` thì bắt buộc có `port`. Đưa `-s` vào cấu hình rồi gọi `openPeer(NULL,0)` giữ được cả hai luật |
| Không có hàm hỏi địa chỉ | Thêm `NEMGMT_API_getLocalAddress`, `NEMGMT_API_getPeerAddress` | `cmdline` phải in hai địa chỉ đang dùng (§P 5.6) mà không được đọc ini bằng code platform |
| §P 5.3 luật 2: notify có thể chạy trước khi `init` trả về | Thực tế không xảy ra: lúc đó danh sách nguồn còn trống nên mọi gói bị bỏ (§P 5.8) | Header vẫn giữ lời cảnh báo để còn chỗ đổi |
| §P 5.3: destructor của command lo báo "bị hủy"/"lỗi nội bộ" | Đặt việc đó vào destructor của **Ticket** mà callback của command giữ (§4.5), command không cần destructor riêng | Một chỗ cho mọi command, gồm cả `GetDeviceInfoCommand` giữ nguyên và factory chưa dựng |
| §P 7: bước 2 (api) trước bước 3 (mạng) | Tách bước 3: phần `messaging` (3a) làm **trước** api, phần app (3b) làm sau | `init` của api cần `readNetworkIni` và bộ lọc |
| §P 6.3: giới hạn in ở responder "làm ở bước 3" | Làm ở bước 1 (file của Hưng) | Không hai người sửa `platform/command` |
| §P 7: khoảng 44 ca | 67 ca (§6) | Tách riêng các ca địa chỉ và `cmdline` |

## 3. Ràng buộc

| Mã | Ràng buộc | Cách kiểm |
|---|---|---|
| C1 | `platform/api` chỉ include: `messaging`, `command`, `worker`, `message`, `peermgmt`, `performancemgmt/PerfCounterIds.h`, `lock`, `log`, `ini`, ba header công khai. Không include trực tiếp `transport`, `firmwaremgmt` | `grep -rnE '#include.*(transport|firmwaremgmt)/' platform/api` rỗng |
| C2 | Không module nào trong `platform/` include `platform/api` hay `nemgmt_api.h` | `grep -rnE '#include.*(api/|nemgmt_api)' platform --include=*.h --include=*.cpp` chỉ ra file trong `platform/api` |
| C3 | `cmdline/` chỉ include `include/nemgmt_*.h` và header hệ thống | build với duy nhất `-I include`; `grep -rn 'platform' cmdline/*.cpp cmdline/*.h` rỗng. **Từ QĐ-106:** thêm `nemgmt_shell.h` và `-I platform/shell`, xem C3 của `docs/LLD-shell-cmdline.md` |
| C4 | Ba header biên dịch được bằng `gcc -std=c99 -Wall -Wextra -Werror` và bằng C++17 | ca `api_header_c` |
| C5 | Không thêm thread. `api` chỉ dùng `ILock`/`ICondition`; `cmdline` được dùng `std::mutex`, `std::atomic` (là app) | review |
| C6 | Không giữ khóa của `api` khi gọi `create`, `Shutdown`, `Close`, `stopHeartbeat`, callback của app, hay `LogPrint` | review |
| C7 | Không exception nào đi qua biên C (mọi hàm `extern "C"` và mọi lời gọi callback bọc `try/catch(...)`) | review, ca `api_callback_throw` |
| C8 | `api` không gửi gói, không đặt timer, không gửi lại, không quyết online, không chép luật kiểm của request (dùng `isValid()`) | review |
| C9 | Lời gọi trả `NEMGMT_OK` có đúng một callback; trả lỗi thì không; không callback nào sau khi `deinit` trả `NEMGMT_OK`; không callback kết quả nào chạy trên thread đang gọi hàm lệnh | nhóm ca §6 |
| C10 | Comment tiếng Anh, tab, guard `NAME_H_NEMGMT`, file mới LF; `platform/Makefile` giữ CRLF | review |
| C11 | Tên file `.cpp` trong `platform/api` không trùng module khác (mọi `.o` nằm chung `platform/build/obj`) | tiền tố `Api` |

## 4. Thiết kế chi tiết

### 4.1 Layer và thành phần

```mermaid
flowchart TB
  CL["cmdline/<br/>menu, đọc chữ, chờ kết quả, in"]
  INC["include/<br/>nemgmt_api.h, nemgmt_define.h, nemgmt_version.h"]
  subgraph API["platform/api (layer mới)"]
    LC["ApiLifecycle.cpp<br/>init, deinit"]
    PE["ApiPeer.cpp<br/>mở, đóng, online, địa chỉ"]
    CMDS["ApiDevice.cpp, ApiQuery.cpp<br/>hàm lệnh"]
    ST["ApiState<br/>trạng thái, cổng đếm, bảng tay nắm"]
    CA["ApiCall<br/>CallState, Ticket, phạm vi callback"]
    RS["ApiResult<br/>đổi enum sang mã lỗi"]
  end
  subgraph LIB["platform còn lại"]
    MG["messaging<br/>MessageRouter có lọc nguồn, NetworkIni, load"]
    CM["command<br/>DeviceRequestCommand, PerfGetCommand, ..."]
    WK["worker"]
    PM["peermgmt"]
  end
  CL --> INC
  INC -.->|"hiện thực bởi"| API
  LC --> ST
  PE --> ST
  CMDS --> ST
  CMDS --> CA
  CA --> RS
  LC --> MG
  PE --> MG
  PE --> PM
  CMDS --> CM
  LC --> WK
```

| Layer | Làm | Không làm |
|---|---|---|
| `cmdline` | menu, phân tích chữ (chỉ kiểm vừa kiểu dữ liệu), chờ, in | không giữ luật lệnh, không include platform |
| header | khai báo | không include header nội bộ |
| `platform/api` | thứ tự khởi động/dừng, cổng đếm, tay nắm, đổi kiểu, chặn exception | không gửi gói, timer, gửi lại, online, luật firmware |
| `command` | gửi request, chờ reply hoặc hết hạn, báo một kết quả | không biết có `api` |
| `messaging` | định tuyến, lọc IP nguồn theo danh sách được giao, đọc `[network]` | không quyết ai được phép (app/api quyết) |

### 4.2 Header công khai

#### `include/nemgmt_version.h`

```c
#ifndef NEMGMT_VERSION_H_NEMGMT
#define NEMGMT_VERSION_H_NEMGMT

/* Keep equal to PV in nemgmt.bb. Edited by hand. */
#define NEMGMT_VERSION "1.0"

#endif
```

#### `include/nemgmt_define.h`

```c
#ifndef NEMGMT_DEFINE_H_NEMGMT
#define NEMGMT_DEFINE_H_NEMGMT

#include <stdint.h>

#define NEMGMT_IP_TEXT_MAX       16   /* "255.255.255.255" and the NUL */
#define NEMGMT_VERSION_TEXT_MAX  16   /* "255.255.65535" and the NUL */
#define NEMGMT_GPIO_MAX_ENTRIES  100
#define NEMGMT_MAX_PEERS         64
/* Part of the layout of nemgmt_perf_t: never changes once released. */
#define NEMGMT_PERF_MAX_COUNTERS 64          /* QĐ-112 */
#define NEMGMT_PERF_ID_CPU       1
#define NEMGMT_PERF_ID_RAM_USED  2
#define NEMGMT_PERF_ID_RAM_TOTAL 3

/*
 * Return value of every API function, and "result" of every callback.
 * 0 is success, errors are negative. Values never change once released.
 *
 * ERR_TIMEOUT, ERR_CANCELLED, ERR_SEND, ERR_INTERNAL and ERR_BAD_REPLY in a
 * callback do NOT mean that the server did not execute the command. Do not
 * resend such a command automatically (reset, clear, save, firmware).
 */
enum {
	NEMGMT_OK                     = 0,

	/* Returned by a function; no callback follows. */
	NEMGMT_ERR_NOT_INIT           = -1,
	NEMGMT_ERR_ALREADY_INIT       = -2,
	NEMGMT_ERR_STOPPING           = -3,
	NEMGMT_ERR_ARG                = -4,
	NEMGMT_ERR_BAD_PEER           = -5,
	NEMGMT_ERR_BIND               = -6,   /* the local UDP port cannot be opened */
	NEMGMT_ERR_CONFIG             = -7,   /* bad ini file or address setup */
	NEMGMT_ERR_WRONG_THREAD       = -8,   /* init/deinit inside a callback */
	NEMGMT_ERR_NO_MEMORY          = -9,
	NEMGMT_ERR_NOT_ALLOWED        = -10,  /* the platform is already used directly by this process */
	NEMGMT_ERR_NO_BLOCKING_POOL   = -11,
	NEMGMT_ERR_BUSY               = -12,  /* a queue is full, try again */
	NEMGMT_ERR_TOO_MANY_PEERS     = -13,

	/* Returned by a function or passed to a callback. */
	NEMGMT_ERR_INTERNAL           = -14,

	/* Passed to a callback. */
	NEMGMT_ERR_TIMEOUT            = -20,
	NEMGMT_ERR_SEND               = -21,
	NEMGMT_ERR_BAD_REPLY          = -22,
	NEMGMT_ERR_DEVICE_FAIL        = -23,
	NEMGMT_ERR_DEVICE_FORMAT      = -24,
	NEMGMT_ERR_CANCELLED          = -25,  /* the API is shutting down */

	/* Firmware update only. */
	NEMGMT_ERR_FW_IMAGE           = -30,
	NEMGMT_ERR_FW_VERSION_REFUSED = -31,
	NEMGMT_ERR_FW_REJECTED        = -32,
	NEMGMT_ERR_FW_SERVER_BUSY     = -33,
	NEMGMT_ERR_FW_UNVERIFIED      = -34,
	NEMGMT_ERR_FW_TRANSFER        = -35,
	NEMGMT_ERR_FW_APPLY           = -36,
	NEMGMT_ERR_FW_VERSION_MISMATCH = -37,
	/* At step APPLY or later the server may still apply the image after these two. */
	NEMGMT_ERR_FW_NO_REPLY        = -38,
	NEMGMT_ERR_FW_RESULT_TIMEOUT  = -39
};

/* Step where a firmware update ended. */
enum {
	NEMGMT_FW_STEP_LOAD = 0, NEMGMT_FW_STEP_OPEN, NEMGMT_FW_STEP_DATA,
	NEMGMT_FW_STEP_FINISH, NEMGMT_FW_STEP_APPLY, NEMGMT_FW_STEP_WAIT,
	NEMGMT_FW_STEP_VERIFY
};

#endif
```

#### `include/nemgmt_api.h`

```c
#ifndef NEMGMT_API_H_NEMGMT
#define NEMGMT_API_H_NEMGMT

#include <stddef.h>
#include <stdint.h>
#include "nemgmt_define.h"
#include "nemgmt_version.h"

/*
 * C API of the nemgmt client. Link libnemgmt.a with g++ (or add -lstdc++) and
 * -lpthread.
 *
 * One instance per process. Do not use the C++ platform (WorkerManagement,
 * MessageRouter, ...) in the same process.
 *
 * Call NEMGMT_API_init and NEMGMT_API_deinit on the main thread. Call init
 * before you create threads that use the API. Every other function may be
 * called from any thread, including from inside a callback.
 *
 * COMMANDS AND CALLBACKS
 * - A command function returns NEMGMT_OK when the command was accepted. Then its
 *   callback runs exactly once. If the function returns an error, the callback
 *   never runs.
 * - Result callbacks run on a thread of the library, normally a worker. A
 *   firmware notify runs on the network receive thread. During
 *   NEMGMT_API_deinit a "cancelled" callback may, in rare cases, run on the
 *   thread that calls deinit.
 * - A callback may run before the command function returns, but never on the
 *   thread that is calling that function, so you may hold your own lock across
 *   a command call.
 * - A callback must be short and must not block: no sleep, no terminal or pipe
 *   output, no lock that is held for long. A blocked callback delays every other
 *   command and the heartbeat.
 * - Pointers passed to a callback are valid only inside that callback. Copy what
 *   you need.
 * - "user" is returned unchanged. Release it in the callback, or after
 *   NEMGMT_API_deinit returned NEMGMT_OK.
 * - Data pointers are NULL when result != NEMGMT_OK (the firmware report is the
 *   exception, it is always given).
 * - NEMGMT_ERR_TIMEOUT / CANCELLED / SEND / INTERNAL / BAD_REPLY do not mean the
 *   server did not execute the command.
 * - Replies are not authenticated. Treat the data as untrusted input.
 *
 * STRUCTS
 * Every struct except nemgmt_gpio_entry_t has struct_size. Zero a struct first,
 * then set struct_size, before passing it to the library (<string.h>):
 *     nemgmt_config_t cfg;
 *     memset(&cfg, 0, sizeof cfg);
 *     cfg.struct_size = sizeof cfg;
 * A wrong value is NEMGMT_ERR_ARG. The library sets struct_size in the structs
 * it gives to callbacks.
 * Compatibility: new fields are only added at the end of a struct, and a later
 * library accepts every struct_size that was released before.
 * nemgmt_gpio_entry_t never changes.
 */

#ifdef __cplusplus
extern "C" {
#endif

typedef uint32_t nemgmt_peer_t;   /* 0 is never valid; a value is never reused */

typedef void (*nemgmt_result_cb)(int result, void* user);
/* status: wire value of the server (0 = ok). version: "a.b.c". Display only. */
typedef void (*nemgmt_fw_notify_cb)(int status, const char* version, void* user);

typedef struct {
	size_t              struct_size;
	const char*         ini_path;      /* NULL: no file, defaults */
	const char*         local_ip;      /* NULL: ini [network] local_ip, else 127.0.0.1 */
	uint16_t            local_port;    /* 0: ini local_port, else 3400 */
	const char*         server_ip;     /* NULL: ini server_ip, else 127.0.0.1 */
	uint16_t            server_port;   /* 0: ini server_port, else 3388 */
	nemgmt_fw_notify_cb fw_notify;     /* may be NULL */
	void*               fw_notify_user;
} nemgmt_config_t;

typedef struct {
	size_t   struct_size;
	char     ip[NEMGMT_IP_TEXT_MAX];
	uint16_t port;
} nemgmt_address_t;

typedef struct {
	size_t   struct_size;
	uint8_t  p_on;     /* 0..1 */
	uint16_t t_on;     /* 0..0x7FFF */
	uint8_t  p_off;    /* 0..1 */
	uint16_t t_off;    /* 0..0x7FFF */
} nemgmt_gpio_timing_t;

typedef struct {
	uint8_t  index;
	uint8_t  p_on;
	uint16_t t_on;
	uint8_t  p_off;
	uint16_t t_off;
} nemgmt_gpio_entry_t;   /* array element: no struct_size */

typedef struct {
	size_t                     struct_size;
	size_t                     count;      /* 0..NEMGMT_GPIO_MAX_ENTRIES */
	const nemgmt_gpio_entry_t* entries;    /* NULL when count is 0 */
} nemgmt_gpio_list_t;

typedef struct {
	size_t   struct_size;
	uint16_t mfg_id;
	uint16_t mem_type;
	uint16_t mem_capacity;
} nemgmt_flash_id_t;

typedef struct {
	size_t   struct_size;
	uint16_t value;
} nemgmt_rdac_t;

typedef struct {
	size_t   struct_size;
	uint32_t reg6;
	uint8_t  read_status;
	uint8_t  die;
	uint8_t  adc;
	uint8_t  adcv;
	uint8_t  vco;
} nemgmt_max2871_t;

typedef struct {
	size_t struct_size;
	int    has_fw_version;                       /* 0: the server does not say */
	char   fw_version[NEMGMT_VERSION_TEXT_MAX];  /* "" if not known */
} nemgmt_device_info_t;

typedef struct {
	size_t   struct_size;
	uint32_t seq;           /* 0: the server has collected nothing yet */
	uint32_t age_ms;
	uint32_t interval_ms;
	int      has_cpu;
	uint32_t cpu_centi_percent;   /* 0..10000 */
	int      has_ram_used;
	uint64_t ram_used_kib;
	int      has_ram_total;
	uint64_t ram_total_kib;
	size_t   counter_count;       /* 0..NEMGMT_PERF_MAX_COUNTERS (64) */
	uint16_t counter_id[NEMGMT_PERF_MAX_COUNTERS];
	uint64_t counter_value[NEMGMT_PERF_MAX_COUNTERS];
} nemgmt_perf_t;
/* QĐ-112: hai mảng song song (không thêm kiểu công khai) chứa mọi counter của lượt đo, kể cả ba
 * trường riêng ở trên. Trần là giới hạn 64 của bản tin PERF_GET_REPLY; id giữ nguyên nghĩa mãi
 * (NEMGMT_PERF_ID_* trong nemgmt_define.h), id lạ vẫn được chuyển cho app.
 * Ba hằng NEMGMT_PERF_ID_* là mới (QĐ-110): app không include được PerfCounterIds.h của platform mà
 * cmdline cần biết ba id đã in ở dòng tổng hợp; static_assert trong ApiQuery.cpp giữ chúng khớp. */

typedef struct {
	size_t struct_size;
	int    step;                                     /* NEMGMT_FW_STEP_* */
	char   target_version[NEMGMT_VERSION_TEXT_MAX];
	char   server_version[NEMGMT_VERSION_TEXT_MAX];  /* "" if not known */
	int    has_code;                                 /* 0: no status was received */
	int    last_code;                                /* last status of the server */
} nemgmt_fw_report_t;

typedef void (*nemgmt_gpio_list_cb)(int result, const nemgmt_gpio_list_t* list, void* user);
typedef void (*nemgmt_flash_id_cb)(int result, const nemgmt_flash_id_t* id, void* user);
typedef void (*nemgmt_rdac_cb)(int result, const nemgmt_rdac_t* rdac, void* user);
typedef void (*nemgmt_max2871_cb)(int result, const nemgmt_max2871_t* regs, void* user);
typedef void (*nemgmt_device_info_cb)(int result, const nemgmt_device_info_t* info, void* user);
typedef void (*nemgmt_perf_cb)(int result, const nemgmt_perf_t* perf, void* user);
typedef void (*nemgmt_fw_cb)(int result, const nemgmt_fw_report_t* report, void* user);

/* ---- life cycle ---- */

/*
 * Starts the library. A notify must not be relied on to arrive after init
 * returned: it may run earlier, and API calls made from it then return
 * NEMGMT_ERR_NOT_INIT.
 */
int NEMGMT_API_init(const nemgmt_config_t* cfg);
/*
 * Stops the library. Pending commands get their callback (usually
 * NEMGMT_ERR_CANCELLED) before this returns NEMGMT_OK; after that no callback
 * runs. A cancelled firmware update at step APPLY or later may still be applied.
 * So may one that ends at step APPLY or later with NEMGMT_ERR_FW_NO_REPLY or
 * NEMGMT_ERR_FW_RESULT_TIMEOUT.
 * NEMGMT_ERR_INTERNAL: a shutdown step failed; do not release "user". If the
 * next call then returns NEMGMT_ERR_STOPPING, the library cannot be used again
 * in this process: end the process.
 * May take long or hang if a blocking job (reading the image, e.g. from a dead
 * network file system) or the log output does not return.
 * Do not hold a lock that a callback waits for. Not from inside a callback.
 * NEMGMT_ERR_STOPPING: another thread is stopping; do not release "user" yet.
 */
int NEMGMT_API_deinit(void);
const char* NEMGMT_API_getVersion(void);
const char* NEMGMT_API_resultName(int result);   /* never NULL */
int NEMGMT_API_getLocalAddress(nemgmt_address_t* out);

/* ---- peers ---- */

/*
 * ip NULL and port 0: the configured server. Otherwise ip (IPv4 text, no host
 * names) and port must both be given. Success does not mean the server is up.
 */
int NEMGMT_API_openPeer(const char* ip, uint16_t port, nemgmt_peer_t* out);
/*
 * Stops listening to this address at once, unless another open peer has the
 * same address: a pending command of this peer may then end with
 * NEMGMT_ERR_TIMEOUT although the server executed it. Its callback still runs.
 * NEMGMT_ERR_BUSY: the peer stays open, call again. NEMGMT_ERR_BAD_PEER also
 * while another thread is closing the same peer.
 */
int NEMGMT_API_closePeer(nemgmt_peer_t peer);
/* Advisory only. May stay 1 for a while after close and reopen. */
int NEMGMT_API_isOnline(nemgmt_peer_t peer, int* online);
int NEMGMT_API_getPeerAddress(nemgmt_peer_t peer, nemgmt_address_t* out);

/* ---- queries ---- */

int NEMGMT_API_getDeviceInfo(nemgmt_peer_t peer, nemgmt_device_info_cb cb, void* user);
int NEMGMT_API_getPerformance(nemgmt_peer_t peer, nemgmt_perf_cb cb, void* user);
/* The notify of the server, if any, comes through cfg.fw_notify. */
int NEMGMT_API_updateFirmware(nemgmt_peer_t peer, const char* image_path,
	const char* version, nemgmt_fw_cb cb, void* user);

/* ---- device commands ---- */

int NEMGMT_API_setGpio(nemgmt_peer_t peer, uint8_t index, const nemgmt_gpio_timing_t* t,
	nemgmt_result_cb cb, void* user);
int NEMGMT_API_saveGpio(nemgmt_peer_t peer, nemgmt_result_cb cb, void* user);
int NEMGMT_API_readGpio(nemgmt_peer_t peer, nemgmt_gpio_list_cb cb, void* user);
int NEMGMT_API_clearGpio(nemgmt_peer_t peer, nemgmt_result_cb cb, void* user);
int NEMGMT_API_reloadGpio(nemgmt_peer_t peer, nemgmt_result_cb cb, void* user);
int NEMGMT_API_manualTestGpio(nemgmt_peer_t peer, uint8_t flag, nemgmt_result_cb cb, void* user);
int NEMGMT_API_manualGpioMask(nemgmt_peer_t peer, uint32_t mask18, uint32_t mask1c,
	uint32_t mask20, nemgmt_result_cb cb, void* user);
int NEMGMT_API_setGpioCmd(nemgmt_peer_t peer, uint8_t reg_index, uint32_t value,
	nemgmt_result_cb cb, void* user);
int NEMGMT_API_resetSystem(nemgmt_peer_t peer, nemgmt_result_cb cb, void* user);
int NEMGMT_API_readFlashId(nemgmt_peer_t peer, nemgmt_flash_id_cb cb, void* user);
int NEMGMT_API_readRdac(nemgmt_peer_t peer, nemgmt_rdac_cb cb, void* user);
int NEMGMT_API_readMax2871(nemgmt_peer_t peer, nemgmt_max2871_cb cb, void* user);
/* freq_mhz and gain_db are not range checked; the device clamps the gain to -9..+26. */
int NEMGMT_API_setDacFreq(nemgmt_peer_t peer, uint32_t freq_mhz, nemgmt_result_cb cb, void* user);
int NEMGMT_API_setDac61416(nemgmt_peer_t peer, uint8_t device, uint8_t channel, uint8_t range,
	uint16_t code, nemgmt_result_cb cb, void* user);
int NEMGMT_API_setAdl4355(nemgmt_peer_t peer, uint8_t channel, int8_t gain_db,
	uint8_t fast_attack, nemgmt_result_cb cb, void* user);

#ifdef __cplusplus
}
#endif

#endif
```

### 4.3 Bảng hàm API

Thứ tự kiểm của mọi hàm (trừ `getVersion`, `resultName`): (1) cổng trạng thái (`NOT_INIT`/`STOPPING`), (2) callback hoặc con trỏ `out` khác NULL (`ARG`), (3) tay nắm (`BAD_PEER`), (4) tham số (`ARG`). Sau đó: hết bộ nhớ `NO_MEMORY`, `create` trả `false` thì `BUSY`, bọc thành "Mất" thì `INTERNAL`, exception khác `INTERNAL`.

| Hàm | Tham số và kiểm | Callback, dữ liệu | Dùng bên dưới | Hạn chờ |
|---|---|---|---|---|
| `init` | cờ callback (`WRONG_THREAD`) trước tiên; `cfg` NULL hoặc `struct_size` không phải cỡ đã phát hành (1.0: đúng `sizeof`): `ARG`; `ini_path` chuỗi rỗng, `local_ip`/`server_ip` sai dạng hoặc multicast/broadcast, `server_ip` = 0.0.0.0: `ARG` | notify (tùy chọn) | §4.7 | |
| `deinit` | cờ callback trước tiên | | §4.7 | |
| `getVersion` | không | | `NEMGMT_VERSION` | |
| `resultName` | mã lạ trả "unknown" | | bảng ở `ApiResult.cpp` | |
| `getLocalAddress` | `out` NULL hoặc `struct_size` sai | | địa chỉ đã phân giải lúc `init` | |
| `openPeer` | `out` NULL; (`ip==NULL`) khác (`port==0`): `ARG`; `inet_pton` thất bại, 0.0.0.0, byte đầu >= 224: `ARG`; local loopback mà đích không loopback: `CONFIG`; đủ 64: `TOO_MANY_PEERS`. `*out = 0` khi lỗi | | `MessageRouter::udpPeer`, `addAllowedSource`, `startHeartbeat` (`command/HeartbeatCommand.h`) | |
| `closePeer` | tay nắm | | `stopHeartbeat` (false: `BUSY`), `removeAllowedSource` | |
| `isOnline` | `online` NULL | | `RemotePeerMgmt::findByAddress` | |
| `getPeerAddress` | `out` NULL/`struct_size` | | bảng tay nắm | |
| `getDeviceInfo` | | `nemgmt_device_info_t` | `GetDeviceInfoCommand` (0x1401) | 2000 ms |
| `getPerformance` | | `nemgmt_perf_t` | `PerfGetCommand` mới (0x1301) | 2000 ms |
| `updateFirmware` | `path` NULL/rỗng, `version` NULL, `parseFwVersion` (`message/FwVersion.h`) thất bại hoặc ra 0: `ARG`; `blockingThreads == 0`: `NO_BLOCKING_POOL`. File không đọc được: callback `FW_IMAGE`. Report luôn khác NULL, kể cả đường `onDrop` (D1, §4.5) | `nemgmt_fw_report_t` | `FwUpdateCommand` (0x1201, 02, 04, 05, 06, rồi 0x1401), tùy chọn từ `readFwClientIni` | `FwUpdateOptions` |

Không xếp được việc đọc ảnh (`runBlocking` trả 0: pool đã dừng, đầy hoặc không có) thì `FwUpdateCommand` kết thúc `Internal`, không phải `ImageError`, vì chưa ai mở file; tầng `api` đổi theo luật chung của `Internal` ở dưới, nên đang dừng thì báo `CANCELLED` và không có nhánh riêng nào khác. Ảnh hỏng thật (không đọc được, đọc lỗi, đọc quá hạn) luôn là `FW_IMAGE`, kể cả khi đang dừng (commit `5459eaf`, `d394304`; Dũng phán quyết theo A1 của Tú).

Lệnh thiết bị (đều qua `DeviceRequestCommand` mới; `t` NULL hoặc `struct_size` sai: `ARG`; miền giá trị chỉ do `isValid()` của lớp request):

| Hàm | MsgID | Lớp request (`platform/message`) | Reply dùng | Hạn chờ (`DeviceCommandTypes.h`) |
|---|---|---|---|---|
| `setGpio` | 0x1101 | `SetGpioRequest` (index <= 99, `GpioTiming::isValid`) | STATUS | `kDevTimeoutDefaultMs` 1000 |
| `saveGpio` | 0x1102 | `DeviceEmptyRequest` | STATUS | `kDevTimeoutFlashMs` 5000 |
| `readGpio` | 0x1103 | `DeviceEmptyRequest` | `ReadGpioReply` | `kDevTimeoutReadGpioMs` 5000 |
| `clearGpio` | 0x1104 | `DeviceEmptyRequest` | STATUS | 5000 |
| `reloadGpio` | 0x1105 | `DeviceEmptyRequest` | STATUS | 1000 |
| `manualTestGpio` | 0x1106 | `ManualTestGpioRequest` (flag <= 1) | STATUS | 1000 |
| `manualGpioMask` | 0x1107 | `ManualGpioMaskRequest` | STATUS | 1000 |
| `resetSystem` | 0x1109 | `DeviceEmptyRequest` | STATUS | `kDevTimeoutResetMs` 15000 |
| `setGpioCmd` | 0x110A | `SetGpioCmdRequest` | STATUS | 1000 |
| `readFlashId` | 0x110B | `DeviceEmptyRequest` | `ReadFlashIdReply` | 1000 |
| `readRdac` | 0x110C | `DeviceEmptyRequest` | `ReadRdacReply` | 1000 |
| `readMax2871` | 0x110D | `DeviceEmptyRequest` | `ReadMax2871Reply` | 1000 |
| `setDacFreq` | 0x110E | `DacSetFreqRequest` | STATUS | 1000 |
| `setDac61416` | 0x110F | `Dac61416SetRequest` (0–1, 0–15, 0–7, 0–4095) | STATUS | 1000 |
| `setAdl4355` | 0x1111 | `Adl4355SetRequest` (channel <= 1, fast_attack <= 3) | STATUS | 1000 |

Hạn chờ phía FPGA: Lang chưa trả lời, giữ giá trị trong code. [CẦN XÁC NHẬN: bên FPGA xác nhận 1 s / 5 s / 15 s chưa?]

Đổi enum (ở `ApiResult.cpp`, hàm thuần): `DeviceResult` Ok, DeviceFail, DeviceBadFormat, Timeout, SendFailed, InvalidArgument, BadReply, Cancelled thành `OK, DEVICE_FAIL, DEVICE_FORMAT, TIMEOUT, SEND, ARG, BAD_REPLY, CANCELLED`. `DeviceInfoResult` và `PerfPollResult` tương tự. `FwOutcome`: Success `OK`; ImageError `FW_IMAGE`; VersionRefused `FW_VERSION_REFUSED`; Rejected `FW_REJECTED`; ServerBusy `FW_SERVER_BUSY`; Unverified `FW_UNVERIFIED`; TransferFailed `FW_TRANSFER`; ApplyFailed `FW_APPLY`; VersionMismatch `FW_VERSION_MISMATCH`; NoReply `FW_NO_REPLY`; ResultTimeout `FW_RESULT_TIMEOUT`; SendFailed `SEND`; Cancelled `CANCELLED`; Internal `INTERNAL` (đang dừng thì `CANCELLED`). `step` và `last_code` là giá trị số của `FwStep`, `FwResult`; thêm `static_assert` giữ `NEMGMT_FW_STEP_*` khớp `FwStep`.

### 4.4 Command mới và thay đổi ở `platform/command` (Hưng)

`DeviceCommandTypes.h`: thêm `Cancelled` vào **cuối** `DeviceResult`. `PerfPollCommand.h`: thêm `Cancelled` vào cuối `PerfPollResult`. `client.cpp` có nhánh `default` nên không đổi hành vi. `SetGpioCommand`, `ReadFlashIdCommand`, `GetDeviceInfoCommand` giữ nguyên.

```cpp
// platform/command/DeviceRequestCommand.h  (new)
namespace CCCommand {
	// Sends one DeviceRequest and reports exactly one outcome on the worker thread,
	// then stops. reply: non-null only when the result is Ok; valid during the
	// callback only. timeoutMs has no default (0 expires at once).
	class DeviceRequestCommand : public ICommand {
		public:
			using RequestFactory = std::function<std::unique_ptr<CCMessage::DeviceRequest>()>;
			using ResultCallback = std::function<void(DeviceResult, const CCMessage::DeviceReply*)>;

			DeviceRequestCommand(CCPeer::PeerPtr to, RequestFactory make, ResultCallback onResult,
			                     uint64_t timeoutMs);
			static bool create(CCPeer::PeerPtr to, RequestFactory make, ResultCallback onResult,
			                   uint64_t timeoutMs);
			int  onStart       (CCWorker::Context& ctx, const CCMessage::IMessage* initial) override;
			int  onMessage     (CCWorker::Context& ctx, const CCMessage::IMessage& msg) override;
			int  onTimeout     (CCWorker::Context& ctx, uint64_t timerId) override;   // CMD_CONTINUE
			int  onReplyTimeout(CCWorker::Context& ctx, uint64_t tid) override;
			void onShutdown    (CCWorker::Context& ctx) override;                     // Cancelled
		private:
			int finish(DeviceResult r, const CCMessage::DeviceReply* reply);   // once; catches and logs
			const CCPeer::PeerPtr mTo;
			const RequestFactory mMake;
			ResultCallback mOnResult;
			const uint64_t mTimeoutMs;
			uint16_t mReplyId = 0;   // (request id & MSG_BASE_MSK) | MSG_BASE_REPLY_MSK
	};
}
```

Giả mã (F10, F16a):

```text
onStart:
  try { req = mMake()
        if !req or !req->isValid(): return finish(InvalidArgument)
        mReplyId = (req->getMsgID() & 0x0FFF) | 0x2000
        if ctx.sendRequest(move(req), mTo, mTimeoutMs) == 0: return finish(SendFailed) }
  catch (...) { log; return finish(SendFailed) }   // may have been sent: header says so
  return CMD_CONTINUE
onMessage:
  try { r = dynamic_cast<const DeviceReply*>(&msg)
        if !r or r->getMsgID() != mReplyId: return finish(BadReply)
        d = deviceResultFromStatus(r->status())
        return finish(d, d == Ok ? r : nullptr) }
  catch (...) { log; return finish(BadReply) }
onReplyTimeout: return finish(Timeout)
onShutdown:     finish(Cancelled)
```

`SendFailed` không bảo đảm là chưa gửi: exception khi dựng hoặc gửi cũng ra `SendFailed`, gói có thể đã đi. `DeviceRequestCommand` (constructor và `create`) không có timeout mặc định, nơi gọi luôn đưa `timeoutMs`. Command bị hủy trước khi `onStart`/`onShutdown` chạy (hàng đợi đầy, bị bỏ khi dừng) không báo gì: chủ của callback thấy nó bị hủy (§4.5).

`finish` chuyển `mOnResult` ra biến cục bộ trước khi gọi, nên gọi lần hai không làm gì; mọi exception của callback bị bắt và ghi log.

```cpp
// platform/command/PerfGetCommand.h  (new)
namespace CCCommand {
	// One PERF_GET, one outcome, then CMD_STOP. Sample is empty unless Ok.
	class PerfGetCommand : public ICommand {
		public:
			using ResultCallback = std::function<void(PerfPollResult, const PerfPollSample&)>;
			PerfGetCommand(CCPeer::PeerPtr to, ResultCallback onResult, uint64_t timeoutMs = 2000);
			static bool create(CCPeer::PeerPtr to, ResultCallback onResult, uint64_t timeoutMs = 2000);
			// onStart, onMessage, onTimeout, onReplyTimeout, onShutdown: same shape as above
	};
}
```

Phần lọc giá trị vô lý: chuyển `dropImplausible` ra khỏi namespace ẩn của `PerfPollCommand.cpp`, khai báo `void dropImplausiblePerfValues(std::vector<CCMessage::PerfEntry>& values);` trong `PerfPollCommand.h`; cả hai command dùng nó.

**F25, giới hạn in của responder** (`DeviceResponderBase.{h,cpp}`): giữ `printf` như cũ nhưng mỗi giây tối đa 20 request được in, **một cửa sổ chung cho mọi responder của cả tiến trình** (đây là đầu ra demo, không phải vết kiểm toán: request quá giới hạn chỉ còn lại con số); quá thì bỏ cả cụm dòng của request đó, và request được in đầu tiên của cửa sổ sau in thêm một dòng `[server] dev: N request(s) not printed`. Reply vẫn gửi như cũ. Bộ đếm là một lớp nhỏ nhận thời điểm từ ngoài (D7):

```cpp
// DeviceResponderBase.h  (added)
// Demo output, not an audit trail. Not thread safe: the caller serialises.
class DevPrintWindow {
	public:
		static constexpr uint32_t kMaxPerWindow = 20;      // per 1 s window
		// true: print this request. skipped: requests of earlier windows not printed
		// and not reported yet (0 otherwise).
		bool allow(std::chrono::steady_clock::time_point now, uint64_t& skipped);
	private:
		std::chrono::steady_clock::time_point mStart{};
		uint32_t mPrinted = 0;
		uint64_t mSkipped = 0;
};
```

Đối tượng dùng chung và `ILock` của nó là **biến static cục bộ** trong một hàm ở `DeviceResponderBase.cpp` (không đặt ở phạm vi namespace); khóa tạo bằng `LockFactory` và **không bao giờ hủy**, vì worker còn chạy lúc tiến trình thoát vẫn dùng nó. Khóa nhả trước khi in. [GIẢ ĐỊNH 20/giây; phương án khác: hạ xuống `DEBUG`, đổi hành vi demo ở mức log mặc định.]

### 4.5 Bọc callback: `ApiCall` (F1, F4, F15, F16)

```cpp
// platform/api/ApiCall.h  (new, internal)
namespace CCApi {
	// Decides who runs the one callback of a command. Lock free, every change retries (F15).
	class CallState {
		public:
			enum State : uint8_t { kNew, kAccepted, kReported, kLost };
			bool accept();       // API thread: New->Accepted: true; already Reported: true; Lost: false
			bool claimReport();  // command side: New|Accepted->Reported: true (caller runs the callback)
			bool claimDrop();    // command side gone: New->Lost: false; Accepted->Reported: true
		private:
			std::atomic<State> mState{kNew};
	};

	// Held only by the command side (inside the command's std::function).
	// Destroyed with the last copy: that is "the command died without reporting".
	class Ticket {
		public:
			// onDrop(result) calls the application's callback with no data. The firmware
			// command is the exception: it gives a filled report (never NULL).
			Ticket(std::shared_ptr<CallState> state, std::function<void(int result)> onDrop);
			~Ticket();   // noexcept: if claimDrop(), onDrop(stopping ? CANCELLED : INTERNAL) in a CallbackScope
			Ticket(const Ticket&) = delete;
			// call: only the application callback, with already converted data.
			template <class F> void report(F&& call);      // if claimReport(): call() in a CallbackScope
		private:
			std::shared_ptr<CallState> mState;
			std::function<void(int)> mOnDrop;
	};

	bool inCallback();            // thread_local depth > 0 (F3)
	class CallbackScope {         // ++depth / --depth
		public:
			CallbackScope();
			~CallbackScope();
	};
	// Runs fn in a CallbackScope; catches and logs everything (C7).
	template <class F> void runCallback(F&& fn) noexcept;
}
```

```mermaid
stateDiagram-v2
  state "Mới" as N
  state "Đã nhận" as A
  state "Đã báo (đúng một callback)" as D
  state "Mất (không callback)" as L
  [*] --> N: api dựng CallState và Ticket
  N --> A: accept() sau khi create trả true
  N --> D: worker báo kết quả trước khi api xác nhận
  A --> D: worker báo kết quả, hoặc Ticket bị hủy (bị hủy / lỗi nội bộ)
  N --> L: Ticket bị hủy trước khi api xác nhận
  L --> [*]: hàm lệnh trả lỗi
  D --> [*]: hàm lệnh trả OK
```

Luật:

1. CAS thất bại thì đọc giá trị mới và xét lại (vòng `for(;;)`), ở cả ba hàm (F15).
2. Ticket được **chuyển** (move) vào lambda của `create`; sau biểu thức gọi `create`, API không còn giữ tham chiếu nào tới phía command. `accept()` phải nằm ở **câu lệnh sau**, không chung biểu thức với `create` (tham số truyền giá trị bị hủy ở cuối biểu thức).
3. Vì thế callback không chạy trên thread đang gọi: Ticket chỉ có thể bị hủy trên thread gọi khi còn "Mới" (hàng đợi đầy, `create` ném), lúc đó thành "Mất".
4. `onDrop` chạy ngoài `guarded`, từ destructor trên worker: tự bọc `try/catch` và `CallbackScope` (F4). `GetDeviceInfoCommand` và lệnh còn trong hàng đợi lúc dừng đi đường này (F17).
5. **Đổi dữ liệu xong mới `report()`** (D2). Toàn bộ phần đổi (enum, struct, chuỗi version bằng `snprintf` vào `char[16]`, mảng GPIO trên stack) là `noexcept`, không cấp phát (không dùng `formatFwVersion`, vốn trả `std::string`). Sau `claimReport()` chỉ còn đúng lời gọi callback, nên không thể "Đã báo" mà không ai gọi.
6. **Firmware** (D1): trước `create`, chép `version` đã chuẩn hóa vào một mảng `std::array<char, 16>` và capture theo giá trị. `onDrop` của `updateFirmware` dựng report hợp lệ (`struct_size`, `step = NEMGMT_FW_STEP_LOAD`, `target_version` đã chép, `server_version = ""`, `has_code = 0`, `last_code = 0`) rồi gọi `cb(result, &report, user)`.

Giả mã một hàm lệnh điển hình (`ApiDevice.cpp`):

```text
int NEMGMT_API_readRdac(peer, cb, user) try
  CallGate gate;                      // declared first: destroyed last (after every PeerPtr)
  if gate.error(): return gate.error()
  if !cb: return ARG
  PeerPtr to = findPeer(peer); if !to: return BAD_PEER     // short lock
  RequestFactory make = [] { return make_unique<DeviceEmptyRequest>(MSG_READ_RDAC_ID); };
  if !make()->isValid(): return ARG
  auto state  = make_shared<CallState>();
  auto ticket = make_shared<Ticket>(state, [cb, user](int r) { cb(r, nullptr, user); });
  bool ok = DeviceRequestCommand::create(to, move(make),
        [ticket = move(ticket)](DeviceResult r, const DeviceReply* reply) {
            int code = toResult(r);                        // conversion first: noexcept, no allocation
            nemgmt_rdac_t out{sizeof out, 0};
            auto* rr = dynamic_cast<const ReadRdacReply*>(reply);
            if code == OK and !rr: code = BAD_REPLY
            if code == OK: out.value = rr->rdac()
            ticket->report([&] { cb(code, code == OK ? &out : nullptr, user); });
        },
        kDevTimeoutDefaultMs);
  if !ok: return BUSY
  // Keep accept() a statement of its own, after create(): the by-value arguments of
  // create() (they hold the Ticket) are destroyed at the end of that full expression.
  return state->accept() ? OK : INTERNAL
catch (bad_alloc) { return NO_MEMORY } catch (...) { return INTERNAL }
```

Chú thích trên `accept()` phải có trong code thật, ở mọi chỗ gọi (không gộp `create` và `accept` vào một biểu thức). Trong `ApiDevice.cpp` viết hai hàm mẫu dùng chung: `submitDevice(peer, make, timeout, deliver, drop)` làm mọi phần trên, mỗi hàm API chỉ cung cấp factory và cách đổi reply. `ReadGpio` chép các `GpioEntry` sang mảng cục bộ `nemgmt_gpio_entry_t[100]` trên stack của worker.

### 4.6 Trạng thái của `api`, cổng đếm, bảng tay nắm (F2, F3, F18, F22)

```mermaid
stateDiagram-v2
  state "Chưa init" as U
  state "Đang init" as I
  state "Chạy" as R
  state "Đang dừng" as S
  [*] --> U
  U --> I: init
  I --> R: xong
  I --> U: hỏng, đã dọn sạch
  R --> S: deinit
  S --> U: số lời gọi đang vào = 0, đã dừng hết
```

| Trạng thái | `init` | `deinit` | hàm khác (qua cổng) |
|---|---|---|---|
| Chưa init | nhận | `NOT_INIT` | `NOT_INIT` |
| Đang init | `ALREADY_INIT` | `NOT_INIT` | `NOT_INIT` |
| Chạy | `ALREADY_INIT` | nhận | nhận |
| Đang dừng | `STOPPING` | `STOPPING` | `STOPPING` |

`inCallback()` thì `init`/`deinit` trả `WRONG_THREAD` ở dòng đầu, trước mọi thứ.

```cpp
// platform/api/ApiState.h  (new, internal)
namespace CCApi {
	struct PeerEntry {
		enum State : uint8_t { kOpening, kOpen, kClosing };
		State                 state = kOpening;   // kOpening: the handle is not given out yet
		CCPeer::PeerPtr       peer;
		CCCommand::CommandRef heartbeat;
		std::string           ip;
		uint16_t              port = 0;
	};
	struct ApiState {
		enum Phase : uint8_t { kUninit, kIniting, kRunning, kStopping };
		std::unique_ptr<CCLock::ILock>      lock;   // STD_MUTEX_LOCK
		std::unique_ptr<CCLock::ICondition> cond;
		Phase    phase = kUninit;          // guarded by lock
		size_t   calls = 0;                // guarded by lock: calls inside the API
		std::unordered_map<nemgmt_peer_t, PeerEntry> peers;   // guarded by lock
		nemgmt_peer_t nextPeer = 1;        // guarded by lock; never reset, never reused
		std::atomic<bool> stopping{false}; // read by ~Ticket without the lock
		// Written in init before kRunning, read only through a CallGate:
		uint32_t channel = 0;
		std::string localIp; uint16_t localPort = 0;
		std::string serverIp; uint16_t serverPort = 0;
		CCCommand::FwUpdateOptions fwOptions;
		size_t   blockingThreads = 0;      // 0: no blocking pool, updateFirmware is refused
		uint32_t heartbeatMs = 0;          // [peer] heartbeat_period_s, for startHeartbeat
		bool ownLog = false;
	};
	ApiState& apiState();                  // new'ed once, never destroyed

	class CallGate {                       // RAII: ++calls only when kRunning
		public:
			CallGate();
			~CallGate();                   // --calls, notifyAll when 0
			int error() const;             // 0, NOT_INIT or STOPPING
	};
}
```

Kiểm "Chạy" và tăng `calls` trong **cùng một** lần giữ khóa (F15). Vì `deinit` chờ `calls == 0` rồi mới dừng platform và xóa bảng, `openPeer` không thể ghi tay nắm của kênh cũ vào lần `init` sau (F2). Hàm API không chờ callback, nên việc chờ luôn kết thúc.

**Bảng tay nắm và địa chỉ được phép (F9, F22).** Mỗi `openPeer` là một tay nắm, một lệnh heartbeat và một lần `addAllowedSource(ip, port)`. Mở hai lần cùng địa chỉ: **cho phép** (router đếm theo địa chỉ; đóng một thì peer kia vẫn nhận). Thứ tự:

```text
openPeer:  resolve ip/port
           lock; if peers.size() >= 64: unlock, return TOO_MANY_PEERS
                 h = nextPeer++; peers[h] = {kOpening, ip, port}; unlock     // slot reserved first
           to = udpPeer(channel, ip, port)                                   // fails/throws: erase slot
           addAllowedSource(channel, ip, port)                               // fails/throws: erase slot
           hb = startHeartbeat(to, {heartbeatMs})       // LAST step that can fail; it never throws
                                                        // invalid: remove source, erase slot, INTERNAL
           lock; peers[h].peer = move(to); .heartbeat = hb; .state = kOpen; unlock    // cannot throw
           *out = h
closePeer: lock; e = peers[peer]; if none or e.state != kOpen: unlock, return BAD_PEER
                 e.state = kClosing; hb = e.heartbeat; unlock
           if !stopHeartbeat(hb): lock; e.state = kOpen; unlock; return BUSY
           lock; node = peers.extract(peer); unlock                          // no allocation
           removeAllowedSource(channel, node.ip, node.port)
findPeer:  accepts kOpen and kClosing; kOpening or missing: BAD_PEER
```

Nhờ giữ chỗ trước và `startHeartbeat` là bước cuối có thể hỏng, không bao giờ phải lùi một heartbeat đã chạy (lùi có thể thất bại khi hàng đợi đầy, để lại heartbeat mồ côi). Trong lúc một peer đang `kClosing`, `closePeer` thứ hai trả `BAD_PEER`, các hàm khác vẫn dùng được tới khi mục bị xóa. Lệnh đang chờ của peer vừa đóng vẫn về callback (command giữ `PeerPtr` riêng) (F9). Hàng peer của `RemotePeerMgmt` còn tới khi hết hạn, nên đóng rồi mở lại thì `isOnline` có thể báo 1.

**Luật khóa (C6).** Khóa của `api` chỉ bao đọc/ghi `phase`, `calls`, `peers`, `nextPeer`. Không gọi gì của platform, callback hay `LogPrint` khi giữ khóa.

### 4.7 `init` và `deinit`

`init(cfg)`:

1. `inCallback()` thì `WRONG_THREAD`. Kiểm `cfg`, `struct_size` là cỡ đã phát hành (F14, D8; 1.0: đúng `sizeof`), chuỗi địa chỉ (`ARG`).
2. Khóa: `phase` phải là `kUninit` rồi đặt `kIniting`; nhả khóa. Ngay sau đó dựng một guard RAII: **mọi** lối ra từ đây trở đi, kể cả exception ở bước 3, đưa `phase` về `kUninit`, trừ khi thành công hoặc `teardown` không dừng được platform (D9).
3. Nếu `!WorkerManagement::getStats().empty()` hoặc `LocalPeerMgmt::peerId() != 0`: trả `NOT_ALLOWED` (tiến trình đã dùng platform trực tiếp), guard đưa về `kUninit`, **không** gọi `teardown` (exception ở bước này cũng vậy).
4. Log (F12): nếu có `ini_path` thì `CCIni::loadLogConfig` (file không đọc được hoặc giá trị sai: `CONFIG`). Không có `[log]`: `LogConfig` với `level = ERROR_LOG`, chỉ stdout. `ownLog = LogInit(...)`; `LogInit` của `[log]` thất bại thì thử lại với cấu hình mặc định này; app đã tự `LogInit` thì `ownLog = false`.
5. Đọc ini: `WorkerConfig` bắt đầu với `numberWorker = 2` [GIẢ ĐỊNH; platform mặc định 1, `client` dùng 6] rồi `loadWorkerConfig`; `NetworkConfig` (`localPort = 3400`) rồi `readNetworkIni`; `PeerConfig` qua `readPeerIni`; `FwUpdateOptions` qua `readFwClientIni`. Bất kỳ cái nào sai: `CONFIG`. Ghi `blockingThreads = wcfg.blockingThreads` và `heartbeatMs = peer.module.periodMs` vào `ApiState` (D6, L11; lấy trước khi `peer` được chuyển cho `loadPeerMgmt`).
6. Ghép địa chỉ: tham số `cfg` > ini > mặc định, cho bốn giá trị. `serverIp` sau ghép phải là unicast (nếu từ ini sai thì `CONFIG`). `localIp` 0.0.0.0 được phép, ghi WARN.
7. `WorkerManagement::Init(wcfg)`; `MessageRouter::Init()`; `loadPeerMgmt(peer)` khác `kOn` thì `CONFIG` (F8); `registerDeviceMessages()`; `registerPerfMessages()`; `registerFwUpdateClient(handler)` (handler gọi `cfg.fw_notify` qua `runCallback`, chuỗi version là biến cục bộ; `fw_notify` NULL thì handler rỗng).
8. `channel = openUdp(localIp, localPort, {kAllowList, {}})`: danh sách trống là chặn hết (F21, F22). 0 thì `BIND`.
9. Khóa: `kRunning`. Trả `OK`.

Lỗi ở bước 4–8 (kể cả exception): chạy `teardown()`, về `kUninit`, trả mã của lỗi đầu tiên (nếu `teardown` không dừng được platform thì ở lại "Đang dừng" và trả `INTERNAL`). `blocking_threads = 0` không làm `init` lỗi; chỉ `updateFirmware` trả `NO_BLOCKING_POOL` (F8).

`teardown()` (dùng chung cho `init` hỏng và `deinit`; mỗi bước an toàn khi chưa làm và bọc `try/catch` riêng, nên một bước ném thì ghi log và **các bước sau vẫn chạy**, L4). Trả hai cờ: `failed` (có bước ném) và `stopped` (`Shutdown` và `Close` đã xong):

```text
MessageRouter::Stop()
stopPeerMgmt()
WorkerManagement::Shutdown()
MessageRouter::Close()          // joins the receive thread (a running notify finishes first)
unloadPeerMgmt()
MessageRouter::Reset()          // old channels, handlers and factories gone: init can run again
lock; peers.clear(); channel = 0; unlock
if ownLog: LogClose()
```

`deinit()`:

```text
if inCallback(): return WRONG_THREAD
lock
  if phase == kStopping: return STOPPING
  if phase != kRunning:  return NOT_INIT
  phase = kStopping; stopping = true
  while calls > 0: cond->wait(*lock)
unlock
r = teardown()
if !r.stopped: return INTERNAL        // stays kStopping: callbacks may still run
lock; stopping = false; phase = kUninit; unlock
return r.failed ? INTERNAL : OK
```

`INTERNAL` của `deinit` có hai nghĩa: có bước dọn ném nhưng platform đã dừng (về "Chưa init"), hoặc platform **không dừng được** (ở lại "Đang dừng"). App phân biệt bằng lần gọi sau: `deinit` trả `INTERNAL` rồi lần sau trả `STOPPING` thì thư viện không dùng lại được, **phải kết thúc tiến trình** (R3; comment header ở §4.2).

```mermaid
sequenceDiagram
  participant M as thread main của app
  participant A as api
  participant R as MessageRouter
  participant W as worker (lệnh A đang chờ reply, lệnh B còn trong hàng đợi)
  participant T as Ticket của lệnh
  M->>A: NEMGMT_API_deinit()
  A->>A: phase = đang dừng, chờ số lời gọi = 0
  A->>R: Stop()
  A->>A: stopPeerMgmt()
  A->>W: WorkerManagement::Shutdown()
  W->>T: lệnh A: onShutdown báo bị hủy
  T->>M: callback A (CANCELLED), chạy trên worker
  W->>T: lệnh B: bỏ event, Ticket bị hủy
  T->>M: callback B (CANCELLED), chạy trên worker
  W-->>A: mọi worker đã join
  A->>R: Close(), Reset()
  A->>A: xóa bảng tay nắm, LogClose, phase = chưa init
  A-->>M: NEMGMT_OK (từ đây không còn callback)
```

Luồng một lệnh thành công:

```mermaid
sequenceDiagram
  participant C as thread gọi
  participant A as api
  participant W as worker + DeviceRequestCommand
  participant R as MessageRouter
  participant S as server
  C->>A: NEMGMT_API_readRdac(peer, cb, user)
  A->>A: CallGate, tay nắm, isValid
  A->>W: create(peer, factory, callback giữ Ticket)
  A->>A: accept(): Mới -> Đã nhận
  A-->>C: NEMGMT_OK
  W->>R: sendRequest 0x110C, hạn 1000 ms
  R->>S: UDP
  S-->>R: 0x210C
  R->>R: lọc IP nguồn, giải mã, tìm TID
  R-->>W: reply
  W->>A: Ticket.report: Đã nhận -> Đã báo
  A->>C: cb(OK, &rdac, user) trên thread worker
```

### 4.8 Cấu hình mạng (Long)

#### Cú pháp `[network]`

```ini
[network]
local_ip = 192.0.2.10          ; IPv4 dạng số
local_port = 3400              ; 1..65535
server_ip = 192.0.2.20         ; cmdline, client
server_port = 3388             ; 1..65535
allowed_clients = 192.0.2.10, 192.0.2.11    ; server
```

| Khóa | Mặc định | Luật |
|---|---|---|
| `local_ip` | `127.0.0.1` | `inet_pton`; byte đầu < 224; 0.0.0.0 được (WARN) |
| `local_port` | cmdline/api 3400, client 3399, server 3388 | số thập phân 1..65535 |
| `server_ip` | `127.0.0.1` | `inet_pton`; khác 0.0.0.0, byte đầu < 224 |
| `server_port` | 3388 | 1..65535 |
| `allowed_clients` | trống | tối đa 32 mục, cách bằng dấu phẩy, bỏ khoảng trắng quanh mục; mỗi mục theo luật của `server_ip` (nên 0.0.0.0 là mục sai); giới hạn 32 đếm **trước** khi bỏ trùng; **mục rỗng, giá trị rỗng, tên máy, CIDR, IPv6, mục sai là lỗi cả file**; trùng thì bỏ qua (F26) |

Khóa lạ trong `[network]` là **lỗi** (F27). Mọi khóa được kiểm ở mọi app, kể cả khóa app đó không dùng. Gõ sai **tên mục** (`[netwrok]`) không là lỗi nhưng được cảnh báo (L12, dưới đây); `cmdline` luôn in địa chỉ server và hỏi lại lệnh nguy hiểm.

```cpp
// platform/messaging/NetworkIni.h  (new)
namespace CCMessaging {
	struct NetworkConfig {
		std::string localIp  = "127.0.0.1";
		uint16_t    localPort = 0;                 // the app sets its default before reading
		std::string serverIp = "127.0.0.1";
		uint16_t    serverPort = 3388;
		std::vector<std::string> allowedClients;   // canonical dotted text, no duplicates
		bool        present = false;               // the file has a [network] section
	};
	// Same contract as readPeerIni, except that an unknown key is an error: an absent
	// section or key keeps the value. false (reason logged, cfg unchanged): the file
	// cannot be read, a key is unknown or a value is invalid. Never throws.
	bool readNetworkIni(const std::string& path, NetworkConfig& cfg);
	bool parseIpv4(const char* text, uint32_t& hostOrder);        // inet_pton, false on nullptr
	inline bool isLoopbackV4(uint32_t a) { return (a >> 24) == 127; }
	inline bool isUnicastV4(uint32_t a)  { return a != 0 && (a >> 24) < 224; }
}
```

**Gõ sai tên mục (L12).** `CCIni::readSection` (`platform/ini/IniSection.h`) thêm tham số tùy chọn `bool* present = nullptr`, đặt `true` khi thấy mục (mục rỗng cũng tính); `readNetworkIni` ghi vào `present`. Có file ini mà `present == false`: `server`, `client` in `[server] no [network] section, using 127.0.0.1` (client: `[client] ...`). `cmdline` chạy với `-c` mà địa chỉ server (từ `getPeerAddress`) là loopback thì in `[cmdline] warning: server address is loopback; check [network] in <file>`.

"Ngoài loopback" = `!isLoopbackV4(local)`, nên 0.0.0.0 tính là ngoài (F26). F13 (cách kiểm loopback) được giải bằng hai hàm này.

#### Bộ lọc nguồn trong `MessageRouter` (F20, F21, F22)

```cpp
// MessageRouter.h  (added)
enum class SourceFilterMode : uint8_t { kAllowAll, kAllowList };
struct AllowedSource { std::string ip; uint16_t port = 0; };   // ip: not 0.0.0.0; port 0: any port
struct SourceFilter {
	SourceFilterMode mode = SourceFilterMode::kAllowAll;
	std::vector<AllowedSource> allowed;       // kAllowList with no entry drops everything
};
// in class MessageRouter:
// As openEndpoint/openUdp, with the filter in force before open(). 0 also for a bad
// entry, or kAllowList on an endpoint that is not UDP.
static uint32_t openEndpoint(std::unique_ptr<CCTransport::IEndpoint> ep, const SourceFilter& filter);
static uint32_t openUdp(const char* ip, uint16_t port, const SourceFilter& filter);  // 0: also for a bad entry
static bool addAllowedSource(uint32_t channel, const char* ip, uint16_t port);       // counted
static bool removeAllowedSource(uint32_t channel, const char* ip, uint16_t port);    // one count
// in struct RouterStats:
uint64_t droppedSource = 0;
```

- `ChannelEntry` thêm `mode` và `std::unordered_map<uint64_t, uint32_t> sources` (khóa = `CCTransport::udpAddress(ip, port)`, giá trị = số lần đếm). Kênh và bộ lọc được chèn **trong cùng một lần giữ khóa, trước `open()`** (F21). `openUdp` có lọc dựng endpoint rồi gọi `openEndpoint(ep, filter)`; hàm này public để test đưa endpoint giả vào (L8). `openEndpoint` một tham số, `openUdp` hai tham số, `openFifo`: `kAllowAll`, hành vi như cũ.
- `add`/`remove` trả `false` với kênh lạ, không phải UDP, kênh `kAllowAll`, địa chỉ sai, hoặc (`remove`) không có mục.
- Chỗ kiểm: trong `onReceive`, ở khối khóa đầu tiên tìm kênh, **trước** kiểm độ dài và giải mã. Cho qua khi `kAllowAll`, hoặc có khóa `fromAddr`, hoặc có khóa `fromAddr & ~0xFFFF` (port 0). So bằng số, không dựng chuỗi.
- Bỏ gói: `droppedSource++`; `LogRateLimit` (thành viên `State`, dưới khóa) quyết có log không; `LogPrint(WARN_LOG, "MessageRouter: packet from %s:%u on channel %u dropped, source not allowed (%llu dropped, %llu more since the last line)")` **ngoài khóa**. `Reset()` xóa bộ đếm.

| App | `mode` | Mục |
|---|---|---|
| `server`, nghe loopback, không có `allowed_clients` | `kAllowAll` | |
| `server`, có `allowed_clients` | `kAllowList` | mỗi IP, port 0 |
| `server`, ngoài loopback, không có danh sách | **không khởi động** | |
| `client` | `kAllowList` | (`server_ip`, `server_port`) (F20) |
| `api` | `kAllowList` | peer đang mở: (ip, port) |

Lọc IP không phải xác thực (§P 6.3).

#### `server/server.cpp`

**Mọi nhánh thoát sớm mới của `server` và `client` gọi `CCLog::LogClose()` trước `return 1`** (L3): lý do lỗi nằm trong hàng đợi của log, thoát không đóng thì mất (`DESIGN-worker-event.md` §5.5).

1. Sau khi đọc các ini khác và **trước** `WorkerManagement::Init`: `NetworkConfig net; net.localPort = 3388;` nếu có ini mà `readNetworkIni` lỗi thì in lý do, `LogClose()`, `return 1`.
2. `outside = !isLoopbackV4(local)`. `outside && net.allowedClients.empty()`: in `[server] refusing to start: listening on <ip> needs allowed_clients in [network]`, `LogClose()`, `return 1`.
3. `startFirmware(ini, outside)`: `FirmwareConfig` thêm `bool allowNetwork = false;`; `readFirmwareIni` đọc khóa `allow_network` (`parseBool`). Nếu `outside && cfg.enabled && !cfg.allowNetwork && (có dir)`: in `[server] firmware update: off (listening on a network address; set allow_network = true in [fwupdate])` và không gọi `loadFirmware` (F23). `FwClientIni.cpp` thêm `allow_network` vào danh sách khóa của server (không WARN).
4. `openUdp(localIp, localPort, filter)`; hai dòng in `cannot open UDP %s:%u` và `[server] listening on UDP %s:%u` giữ nguyên dạng (`app_run.sh` đang so).

#### `client/client.cpp`

`net.localPort = 3399`; đọc `[network]` trước `WorkerManagement::Init` (lỗi: `LogClose()`, exit 1). Local loopback mà server ngoài loopback: in `set local_ip in [network]`, `LogClose()`, exit 1. `openUdp(..., {kAllowList, {{serverIp, serverPort}}})`, `udpPeer(channel, serverIp, serverPort)`; các dòng in địa chỉ dùng giá trị thật, giữ dạng cũ.

#### File ini mẫu

- `server/server.ini`: tiêu đề `[network]` để hoạt động, mọi khóa trong mục là comment; **comment cả khối `[fwupdate]`, gồm cả dòng tiêu đề** (`enabled`, `dir`, `version`, `allow_network`). Chú thích khuyên đặt `local_ip` là một địa chỉ của board thay cho 0.0.0.0 (board nhiều địa chỉ có thể trả lời từ địa chỉ khác `server_ip` của client, client bỏ gói đó), và viết `allowed_clients` trên một dòng. Board đã cài giữ file cũ (`CONFFILES`), nên bước 3 của `server` mới là chốt.
- `client/client.ini`: tiêu đề `[network]` hoạt động, khóa là comment.
- `cmdline/cmdline.ini` (mới):

```ini
; nemgmt cmdline. Addresses of this board and of the server board.
[log]
enabled = true
level = error
to_stdout = true
to_file = false
[network]
; Without these keys: this board and the server are 127.0.0.1, ports 3400 and 3388.
; For a server on another board set both addresses, and add the address of this board to
; allowed_clients of the server.
; local_ip = 192.0.2.10
; local_port = 3400
; server_ip = 192.0.2.20
; server_port = 3388
[peer]
heartbeat_period_s = 5
```

#### Đọc `[log]`

`platform/ini/LogIni.h` (mới): chuyển nguyên thân `loadLogConfig` và `parseLevel` từ `include/app_log_config.h` thành `CCIni::loadLogConfig`. `app_log_config.h` còn include `LogIni.h` và `namespace CCApp { inline bool loadLogConfig(...) { return CCIni::loadLogConfig(...); } }`; sửa comment ở dòng 11. `server`, `client` không đổi vì phần này.

### 4.9 App `cmdline/` (Long)

> **Thay một phần (QĐ-106, 31/12/2026):** phần chia file, `menu.h` và cây menu có phím `0` dưới đây được thay bằng `docs/LLD-shell-cmdline.md`, C3 (§3) cũng theo đó. Các luật vào ra, số, chờ kết quả, hỏi lại, tham số và mã thoát vẫn áp dụng.

| File | Nội dung |
|---|---|
| `Makefile` | theo `client/Makefile`, `INC += -I$(ROOT_DIR)/include` **duy nhất** |
| `main.cpp` | tham số, signal, `init`, mở peer, vòng menu, `deinit`, mã thoát |
| `app.h`, `app.cpp` | trạng thái `App`, phần dùng chung của các handler: hỏi tham số, hỏi lại, mở server, gọi API và chờ kết quả |
| `console.h/.cpp` | vòng `poll`, bộ đệm dòng, phân tích số, in, hỏi lại |
| `menu.h/.cpp` | cấu trúc menu và vòng chạy |
| `callbacks.h/.cpp` | ô kết quả, pipe đánh thức, hàng đợi notify, mọi callback API |
| `cmd_connection.cpp`, `cmd_gpio.cpp`, `cmd_device.cpp`, `cmd_firmware.cpp` | handler (device: chip read, RF/DAC, performance, system) |
| `cmdline.ini` | §4.8 |

```cpp
// menu.h
struct MenuItem {
	int key;
	const char* title;
	void (*action)(App& app);      // nullptr: opens sub
	const struct Menu* sub;
};
struct Menu {
	const char* title;
	const MenuItem* items;
	size_t count;
};
// Prints the menu, reads a key; 0 = back (Quit in the main menu). Returns false when the app
// must stop (quit, end of input, signal).
bool runMenu(App& app, const Menu& menu);
```

```mermaid
flowchart LR
  M["Main menu<br/>0 Quit"]
  M --> C["1 Connection"]
  M --> G["2 GPIO"]
  M --> R["3 Chip read"]
  M --> F["4 RF / DAC"]
  M --> P["5 Performance"]
  M --> W["6 Firmware"]
  M --> S["7 System"]
  C --> C1["1 Open server<br/>2 Close<br/>3 Online?<br/>4 Device info<br/>0 Back"]
  G --> G1["1 Set<br/>2 Save (hỏi lại)<br/>3 Read<br/>4 Clear (hỏi lại)<br/>5 Reload<br/>6 Manual test<br/>7 Manual mask<br/>8 Set cmd<br/>0 Back"]
  R --> R1["1 Flash id<br/>2 RDAC<br/>3 MAX2871<br/>0 Back"]
  F --> F1["1 DAC freq<br/>2 DAC61416<br/>3 ADL4355<br/>0 Back"]
  P --> P1["1 CPU, RAM<br/>0 Back"]
  W --> W1["1 Update (hỏi lại)<br/>0 Back"]
  S --> S1["1 Reset (hỏi lại)<br/>0 Back"]
```

`cmdline` giữ **một** peer hiện hành; "Open server" (hỏi ip, port; bỏ trống cả hai = server cấu hình) đóng peer cũ trước.

**Vào ra (F6).**

- Một hàm `waitEvent(wantStdin, timeoutMs)` (-1: không hạn; dùng hạn cho 2 s chờ notify) gọi `poll` trên: stdin (chỉ khi `wantStdin`), pipe signal, pipe kết quả. Dùng cả khi chờ nhập (`wantStdin = true`) lẫn khi chờ kết quả (`false`, để dòng đã gửi sẵn qua pipe không bị nuốt). `EINTR` thì lặp. Pipe kết quả được **hút cạn** (đọc tới `EAGAIN`) rồi mới kiểm `ready`. Cờ "đã có tín hiệu" đặt khi đọc pipe signal lần đầu và **giữ nguyên**: mọi lần `waitEvent` sau trả ngay "tín hiệu" (L7).
- stdin đọc bằng `read()` vào bộ đệm của `console`; lấy từng dòng từ bộ đệm **trước** khi `poll`. Dòng tối đa 4096 byte; quá thì bỏ tới hết `\n` và in `[cmdline] line too long, ignored`. Bỏ `\r` cuối dòng. `read` trả 0: hết input; dòng dở dang (thiếu `\n`) **bị bỏ**, không làm tham số cũng không làm phím menu.
- **Đầu vào không phải terminal** (`!isatty(0)`, L2): gặp số sai, phím menu lạ, dòng quá dài, hoặc hết input giữa một lệnh (đang chờ tham số hay câu trả lời hỏi lại) thì in lỗi, `deinit`, **exit 1**, không đọc tiếp. Nhờ vậy các dòng còn lại của script không bị hiểu nhầm thành phím menu. Terminal: in lỗi, bỏ lệnh, hiện lại menu. Lỗi do API trả (ví dụ `invalid argument`) không làm lệch dòng nên chạy tiếp ở cả hai chế độ. Hết input ở dấu nhắc menu: exit 0.
- Sau tín hiệu **không dùng dòng nào còn trong bộ đệm** (B1): `readLine` kiểm tín hiệu trước khi lấy dòng, để một `yes` đã gửi sẵn không xác nhận được lệnh.
- Dòng tham số có byte NUL là input sai (B4), theo luật terminal / không terminal ở trên.
- Từ pipe mà chưa mở được server (lệnh cần peer in `[cmdline] no server open`) thì exit 1 (B2): các dòng tham số theo sau không được đọc thành phím menu. Terminal: hiện lại menu.
- Signal handler (`SIGINT`, `SIGTERM`, cài trước `init`) chỉ `write` 1 byte vào pipe non-blocking (giữ `errno`). Cài bằng `sigaction` với `SA_RESETHAND`: tín hiệu thứ hai cùng loại theo xử lý mặc định và giết tiến trình, vì `deinit` có thể treo (L6). `SIGPIPE` bỏ qua. `stdout` đặt line buffered.

**Số (F7).** `bool parseInteger(const char* text, long long min, long long max, long long& out)`: bỏ khoảng trắng hai đầu; thập phân hoặc `0x`; `strtoll` kiểm `errno` và phải ăn hết chuỗi; rỗng là lỗi. `min`/`max` chỉ là miền của **kiểu dữ liệu** (index 0..255, mask 0..0xFFFFFFFF, gain -128..127); luật lệnh để API trả `ARG`. Sai thì in `[cmdline] invalid input: <lý do>`, rồi theo luật terminal / không terminal ở trên.

**Chờ kết quả.** Một ô tĩnh `ResultSlot { std::atomic<bool> ready; int result; union bản sao dữ liệu }` (entries GPIO là mảng 100 trong ô). Callback chỉ chép vào ô, `ready.store(true)`, ghi 1 byte vào pipe (bỏ qua `EAGAIN`). Không `printf`. Handler đặt lại ô, gọi API (lỗi thì in ngay), rồi `waitEvent(false)` tới khi `ready` hoặc có signal. Ô là tĩnh nên callback `CANCELLED` trong `deinit` vẫn ghi an toàn.

Notify: callback đẩy (status, version) vào vòng 8 phần tử dưới `std::mutex` (đầy thì bỏ cũ nhất); main in trước mỗi lần hiện menu. Sau `firmware result` là `ok` hoặc `FW_VERSION_MISMATCH`, chờ notify tối đa 2 s (như `client.cpp:191`).

**Ctrl-C lúc đang chờ:** in `[cmdline] interrupted`, thoát vòng, `deinit`. Lệnh đang chờ là lệnh đã hỏi lại (save, clear, firmware, reset) thì in thêm `[cmdline] the command may already have run on the server` (S4/B3). Với firmware: sau `deinit`, nếu ô đã `ready` và `step >= APPLY` thì in `[cmdline] the server may still apply the image; check its version`.

**Firmware kết thúc không có câu trả lời (S1).** Kết quả `FW_RESULT_TIMEOUT` hoặc `FW_NO_REPLY` ở `step >= APPLY` cũng in dòng `the server may still apply the image; check its version`.

**Cảnh báo địa chỉ server (S2).** Chỉ khi không ai gõ địa chỉ server (mở server cấu hình, không có `-s`) và địa chỉ là loopback: có `-c` thì in cảnh báo kiểm `[network]`; không có cả `-c` lẫn `-s` thì in `[cmdline] no ini file, server is this machine; use -c or -s`.

**Tham số và mã thoát.** `cmdline [-c file.ini] [-s ip[:port]] [-l ip[:port]]`. `-s` vào `cfg.server_ip/port`, `-l` vào `cfg.local_ip/port`; không có `:port` thì port 0 (lấy từ ini). Tùy chọn lạ, thiếu giá trị, port ngoài 1..65535: in usage, exit 1. `init` hoặc mở peer đầu thất bại: exit 1 (`CONFIG` thì thêm gợi ý `set local_ip in [network]`). Đầu vào sai khi stdin không phải terminal: exit 1 (L2). Quit hoặc hết stdin ở menu: exit 0 (lệnh do server hay API báo lỗi không đổi mã thoát). `SIGINT`/`SIGTERM`: exit 130.

**Hỏi lại** (save, clear, firmware, reset): `Send <tên> to <ip>:<port>? type yes: ` ; chỉ đúng `yes` mới gửi, còn lại in `[cmdline] not sent`.

**Dòng in (test so chuỗi; prompt kết thúc không xuống dòng):**

```text
[cmdline] local 127.0.0.1:3400
[cmdline] server 127.0.0.1:3388
[cmdline] warning: local_ip 0.0.0.0 listens on every network interface
[cmdline] warning: server address is loopback; check [network] in <file>
[cmdline] no ini file, server is this machine; use -c or -s
[cmdline] no server open
[cmdline] interrupted
[cmdline] invalid input: the line contains a NUL byte
[cmdline] the server may still apply the image; check its version
[cmdline] result <command>: <resultName>
[cmdline] error <command>: <resultName>               (hàm trả lỗi ngay)
[cmdline] the command may already have run on the server   (save, clear, reset, firmware; kết quả timeout/cancelled/send/internal/bad reply)
[cmdline] online: yes | no
[cmdline] device info: fwVersion 4.5.6 | unknown
[cmdline] perf: cpu 12.34 %, ram 100/200 MiB, seq 7, age 10 ms, interval 1000 ms   (thiếu giá trị: n/a; QĐ-112)
[cmdline] perf: the server has not collected a sample yet (interval 1000 ms)       (seq 0)
[cmdline] counter <id>: <value>                       (mỗi counter ngoài CPU, RAM một dòng)
[cmdline] gpio count: 2
[cmdline] gpio 5: pOn=1 tOn=1 pOff=0 tOff=2
[cmdline] flash id: mfg 0x0001 type 0x0060 capacity 0x0017
[cmdline] rdac: 512
[cmdline] max2871: reg6 0x00000000 status 0 die 0 adc 0 adcv 0 vco 0
[cmdline] firmware result: success (target 1.1.0, server 1.1.0, step verify, last code 0)
[cmdline] firmware notify: status 0, version 1.1.0
[cmdline] bye
```

`<command>` là tên hàm API bỏ tiền tố (`setGpio`, `readRdac`…). `resultName`: `ok`, `not initialised`, `already initialised`, `stopping`, `invalid argument`, `unknown peer`, `cannot open port`, `configuration error`, `wrong thread`, `out of memory`, `not allowed`, `no blocking pool`, `busy`, `too many peers`, `internal error`, `timeout`, `send failed`, `bad reply`, `device fail`, `device bad format`, `cancelled`, `image error`, `version refused`, `rejected`, `server busy`, `unverified`, `transfer failed`, `apply failed`, `version mismatch`, `no reply`, `result timeout`.

### 4.10 Build (Long; `tests/` là Vân)

| File | Thay đổi |
|---|---|
| `platform/Makefile` (CRLF) | dòng `SUBDIRS=thread utils ... json ini ` thêm `api` ở cuối |
| `platform/api/Makefile` | mới, chép `platform/messaging/Makefile` (LF). Code `api` include header công khai bằng đường dẫn tương đối `"../../include/nemgmt_api.h"`, không thêm `-I` |
| `Makefile` gốc | `SUBDIRS=  platform client server cmdline`; `client server cmdline: platform` |
| `cmdline/Makefile` | mới (§4.9) |
| `.gitignore` | thêm `/cmdline/cmdline` |
| `tests/Makefile` | `PLATFORM_DIRS` thêm `api`; `apps-check` thêm vòng riêng cho `../cmdline/*.cpp` với `-std=c++17 -I../include`; thêm `$(B)/demo_cmdline` (và `_asan`, `_tsan`) biên dịch với `-I../include` không có `-I../platform`, link `APP_PLAT`; `demo`, `APP_BINS_*` thêm nó; bước 2a thêm đích `api-header-check` (`$(CC) -std=c99 -Wall -Wextra -Werror -fsyntax-only` và `$(CXX) -std=c++17 -Wall -Wextra -Werror -fsyntax-only -x c++` trên `api_header_c.c`), bước 2b thêm đích `api-c-check` (biên dịch `api_header_c.c` bằng `$(CC)`, link bằng `$(CXX)` với object plain, chạy); `test` phụ thuộc đích đã có (D3); `app-run` chạy `app_run.sh` rồi `cmdline_run.sh` |
| `nemgmt.bb` | xem dưới |

`nemgmt.bb`:

```bitbake
PACKAGES =+ "${PN}-cmdline"

# in do_install, added:
	install -m 0755 ${S}/cmdline/cmdline ${D}${bindir}/nemgmt-cmdline
	install -m 0644 ${S}/cmdline/cmdline.ini ${D}${sysconfdir}/nemgmt/cmdline.ini
	install -d ${D}${includedir}/nemgmt
	install -m 0644 ${S}/include/nemgmt_api.h ${S}/include/nemgmt_define.h \
		${S}/include/nemgmt_version.h ${D}${includedir}/nemgmt/

FILES:${PN}-cmdline = "${bindir}/nemgmt-cmdline ${sysconfdir}/nemgmt/cmdline.ini"
CONFFILES:${PN}-cmdline = "${sysconfdir}/nemgmt/cmdline.ini"
# replaces  FILES:${PN} += "${sysconfdir}/nemgmt"
FILES:${PN} += "${sysconfdir}/nemgmt/server.ini ${sysconfdir}/nemgmt/client.ini"
```

Header vào gói `-dev` theo `FILES:${PN}-dev` mặc định. Gói `nemgmt-cmdline` phải thêm riêng vào image (`IMAGE_INSTALL:append = " nemgmt-cmdline"`); ghi vào comment đầu recipe. [CẦN XÁC NHẬN: `petalinux-build -c nemgmt` sau thay đổi, do Lang chạy; máy đội không có PetaLinux.]

## 5. Thứ tự commit và phân công

| Bước | Commit | Ai | File | Phụ thuộc | Ca test (§6) |
|---|---|---|---|---|---|
| 1a | `Command: DeviceRequestCommand and PerfGetCommand` | Hưng + Vân | `platform/command/{DeviceRequestCommand,PerfGetCommand}.{h,cpp}`, `DeviceCommandTypes.h`, `PerfPollCommand.{h,cpp}`, `tests/device_request_test.cpp` | không (song song 3a, 2a) | 1–7 |
| 1b | `Command: rate limit device responder prints` | Hưng + Vân | `platform/command/DeviceResponderBase.{h,cpp}`, `tests/device_request_test.cpp` | 1a; ca 61 (D7) viết trước code | 61 |
| 2a | `Api: public headers, move [log] reader` | Long + Vân | `include/nemgmt_{api,define,version}.h`, `include/app_log_config.h`, `platform/ini/LogIni.h`, `tests/api_header_c.c`, `tests/Makefile` (`api-header-check`) | không | 8 |
| 3a | `Messaging: [network] section and source filter` | Long + Vân | `platform/messaging/{NetworkIni.{h,cpp},MessageRouter.{h,cpp}}` (gồm `openEndpoint(ep, filter)`), `platform/ini/IniSection.h` (`present`), `tests/{net_ini_test,source_filter_test}.cpp` | không (song song 1a) | 9–18 |
| 2b | `Api: platform/api` | Long + Vân | `platform/api/*`, `platform/Makefile`, `tests/{api_call_test,api_basic_test,api_command_test,api_threads_test}.cpp`, `tests/api_sim.h`, `tests/api_header_c.c`, `tests/Makefile` (`PLATFORM_DIRS`, `api-c-check`) | 1a, 2a, 3a | 19–43, 60, 62–65 |
| 3b | `Apps: addresses from [network]` | Long + Vân | `server/server.{cpp,ini}`, `client/client.{cpp,ini}`, `platform/messaging/{FirmwareFeature.h,FirmwareIni.cpp,FwClientIni.cpp}`, `tests/app_run.sh` | 3a | 44–49, 67 |
| 4 | `Cmdline: menu app` | Long + Vân | `cmdline/*`, `Makefile`, `.gitignore`, `nemgmt.bb`, `tests/cmdline_run.sh`, `tests/Makefile` | 2b, 3b | 50–59, 66 |
| 5 | `Docs: test report` | Vân, Tú, Dũng | `docs/BAO-CAO-*.md` | 4 | chạy đủ bộ |

**Bắt đầu song song: 1a (Hưng) và 3a (Long)**, 2a (Long) cũng rời file. Sau đó 2b và 3b rời file nhau (nếu chỉ Long thì 2b trước). `tests/Makefile` chỉ Vân sửa, theo thứ tự commit. Mỗi commit build được (`make` gốc, `apps-check`) và qua test.

Quay lui: `git revert` từ bước 4 ngược về 1.

## 6. Kế hoạch test

Test code mới không biên dịch được trên code cũ; cột "đỏ cũ" đánh `x` cho ca chạy được trên code cũ và phải đỏ. asan: mọi ca. tsan: các file đánh dấu (T). Ca dùng platform trong cùng tiến trình phải tự dọn bằng đối tượng RAII (`ApiSession`: `deinit` khi ra khỏi ca, kể cả khi `REQUIRE` thoát sớm). Cổng qua `testPort()`; địa chỉ chỉ `127.0.0.x`.

Sim chạy cùng tiến trình nên dùng chung `LocalPeerMgmt::peerId()` với api; bảng `RemotePeerMgmt` khóa theo `peer_id`, hai đầu trùng id thì dòng đổi địa chỉ mỗi nhịp heartbeat (D5). Vì vậy sim **đăng ký đè** handler `MSG_HEARTBEAT_ID` sau `init`: trả `HeartbeatMsg` reply với `peer_id` khác (khác 0, khác của api) và không gọi `heartbeatSeen` cho phía server.

`tests/api_sim.h`: đóng vai server trên kênh thứ hai trong cùng tiến trình, mở **sau** `init`: đăng ký handler cho 15 MsgID, getdeviceinfo, PERF_GET; ghi MsgID nhận; chế độ `status`, `silent`, `wrongType`; gửi được notify.

| # | Tên ca | File | Bước | Kiểm gì | đỏ cũ |
|---|---|---|---|---|---|
| 1 | `devreq_sends_each_msgid` | `device_request_test.cpp` (T) | 1a | đủ 15 request gửi đúng MsgID, reply đúng lớp | |
| 2 | `devreq_status_and_timeout` | | | STATUS 1, 2; im lặng thì Timeout | |
| 3 | `devreq_wrong_reply_is_bad_reply` | | | reply sai MsgID | |
| 4 | `devreq_cancelled_on_shutdown` | | | `Shutdown` khi đang chờ: đúng một Cancelled | |
| 5 | `devreq_factory_throw_and_invalid` | | | factory ném: SendFailed; `isValid` sai: InvalidArgument, không gửi | |
| 6 | `perfget_once` | | | một request, một kết quả, lọc RAM vô lý | |
| 7 | `perfget_cancelled_and_timeout` | | | | |
| 8 | `api_header_c` | `api_header_c.c` | 2a | chỉ kiểm cú pháp: `gcc -std=c99` và `g++ -std=c++17`, `-Wall -Wextra -Werror -fsyntax-only` (D3) | |
| 9 | `net_ini_defaults_and_values` | `net_ini_test.cpp` | 3a | không có mục thì giữ mặc định và `present = false` (kể cả `[netwrok]`, L12); mục rỗng thì `present = true`; đọc đủ khóa | |
| 10 | `net_ini_unknown_key_fails` | | | `server_lp = ...` là lỗi (F27) | |
| 11 | `net_ini_bad_address` | | | `127.0.0.1x`, `localhost`, rỗng, port 0/65536, server 0.0.0.0, 224.0.0.1, 255.255.255.255 | |
| 12 | `net_ini_allowed_list` | | | khoảng trắng, trùng, mục rỗng, CIDR, IPv6, 33 mục (F26) | |
| 13 | `filter_allow_all_unchanged` | `source_filter_test.cpp` (T) | 3a | `openUdp` cũ không lọc | |
| 14 | `filter_empty_list_drops_all` | | | `droppedSource` tăng, handler không chạy | |
| 15 | `filter_ip_and_port` | | | đúng IP sai port bị bỏ; port 0 cho mọi port | |
| 16 | `filter_counted_remove` | | | hai lần add, một lần remove vẫn qua | |
| 17 | `filter_active_before_open` | | | endpoint giả gọi callback **ngay trong `open()`**, đưa vào `openEndpoint(ep, filter)`: gói ngoài danh sách không tới handler, gói trong danh sách tới (F21, L8) | |
| 18 | `filter_add_remove_race` | | | add/remove đua với nhận (TSan) | |
| 19 | `callstate_both_orders` | `api_call_test.cpp` (T) | 2b | bỏ Ticket trước `accept` (Mất), báo trước `accept`, bỏ sau `accept` (internal), cả hai thứ tự ép tay (F15) | |
| 20 | `callstate_race_exactly_once` | | | nhiều vòng đua accept/report/drop: callback <= 1, `accept` đúng với kết cục | |
| 21 | `api_before_init` | `api_basic_test.cpp` | 2b | mọi hàm trả `NOT_INIT` | |
| 22 | `api_init_twice_and_reinit` | | | `ALREADY_INIT`; init, deinit, init lại chạy lệnh được; tay nắm cũ `BAD_PEER` và số không dùng lại | |
| 23 | `api_init_port_busy_cleans_up` | | | `BIND` rồi init cổng khác được | |
| 24 | `api_init_bad_config` | | | `struct_size` sai (F14), `[peer]` sai `CONFIG` (F8), `[network]` khóa lạ, đã `WorkerManagement::Init` thì `NOT_ALLOWED` | |
| 25 | `api_bad_args_no_callback` | | | cb/out/t NULL, `t->struct_size`, index 100, DAC code 4096, version sai, path rỗng (F7); bộ đếm callback = 0 | |
| 26 | `api_addresses` | | | `openPeer` sai dạng, port 0, 0.0.0.0, multicast; local loopback với đích ngoài: `CONFIG`; `cfg` thắng ini; getter đúng | |
| 27 | `api_no_blocking_pool` | | | `blocking_threads = 0`: init OK, firmware `NO_BLOCKING_POOL` | |
| 28 | `api_peer_limit_and_close` | | | 65 peer; close hai lần | |
| 29 | `api_all_device_commands` | `api_command_test.cpp` (T) | 2b | 15 hàm: MsgID đúng, dữ liệu trả đúng | |
| 30 | `api_info_and_perf` | | | thông tin thiết bị; mẫu hiệu năng gồm trường riêng và danh sách counter | |
| 65 | `api_perf_counter_list` | `api_command_test.cpp` | QĐ-112 | 64 counter, id lạ và giá trị 64 bit tới được app | x |
| 66 | `api_perf_implausible_dropped` | | | CPU 10001: `has_cpu` 0, id 1 không có trong danh sách | |
| 31 | `api_firmware_e2e` | | | với module firmware trên server trong tiến trình (như `fw2_e2e_test.cpp`): success, report, notify. Test tự gọi `stopFirmware()` trước `deinit`, `unloadFirmware()` sau | |
| 32 | `api_close_pending_still_called` | | | close khi đang chờ: callback `TIMEOUT` đúng một lần (F9) | |
| 33 | `api_two_peers_same_addr` | | | đóng một, peer kia vẫn chạy (F22) | |
| 34 | `api_close_last_blocks_source` | | | sau close, gói từ địa chỉ đó tăng `droppedSource` | |
| 35 | `api_online` | | | `isOnline` thành 1 khi sim trả heartbeat; sim khác port không làm thành 1 (F20) | |
| 36 | `api_deinit_cancels_pending` | `api_threads_test.cpp` (T) | 2b | mọi lệnh chờ, gồm device info và firmware: đúng một `CANCELLED` trước khi `deinit` trả về (F1). Thêm: firmware còn trong hàng đợi (1 worker bị chốt giữ): report khác NULL, `step = LOAD`, `target_version` đúng (D1) | |
| 37 | `api_calls_during_deinit` | | | nhiều thread gọi trong lúc `deinit`: số callback = số lời gọi OK, không cái nào sau khi trả về (F2) | |
| 38 | `api_openpeer_vs_deinit_reinit` | | | không tay nắm cũ lọt sang lần init sau | |
| 39 | `api_double_init_deinit_threads` | | | hai `init`: một OK; hai `deinit`: một OK, một `STOPPING`/`NOT_INIT` (F18) | |
| 40 | `api_callback_never_on_caller` | | | thread id khác ở mọi lệnh, gồm khi dừng | |
| 41 | `api_deinit_refused_in_callbacks` | | | `WRONG_THREAD` từ callback kết quả, notify, bị hủy (F3); `init` cũng vậy | |
| 42 | `api_callback_throw` | | | callback ném trong đường thường và đường `onDrop`: không sập (F4) | |
| 43 | `api_call_from_callback` | | | gọi lệnh kế tiếp trong callback chạy được | |
| 44 | `app_net_allowed_ip_works` | `app_run.sh` | 3b | server `127.0.0.2`, cmdline/client `127.0.0.3` (ca cmdline ở bước 4) | x |
| 45 | `app_net_other_ip_dropped` | | | IP `127.0.0.4`: không trả lời, server log "source not allowed" | x |
| 46 | `app_net_refuses_without_list` | | | server nghe `0.0.0.0` thiếu danh sách: exit 1 | x |
| 47 | `app_net_fw_needs_allow` | | | ini có `dir`, nghe `0.0.0.0`: firmware off có lý do; `allow_network = true`: ON (F23) | x |
| 48 | `app_net_bad_key_exits` | | | server và client thoát 1 **và output có tên khóa sai** (L3) | x |
| 49 | `app_net_client_loopback_local` | | | client local loopback, server `192.0.2.1`: exit 1 | x |
| 50 | `cmdline_basic_commands` | `cmdline_run.sh` | 4 | địa chỉ in ra, set GPIO `ok`, read RDAC `device fail`, device info, perf | |
| 51 | `cmdline_two_lines_one_write` | | | pipe còn mở, một lần ghi hai lựa chọn: cả hai được xử lý (F6) | |
| 52 | `cmdline_long_line_and_eof` | | | dòng 5000 byte từ pipe: exit 1; hết stdin ở menu: exit 0; hết stdin giữa lệnh: exit 1, không gửi; dòng dở dang không dùng (L2) | |
| 53 | `cmdline_bad_numbers` | | | 261, -1, rỗng, chữ: exit 1, không gửi; script `set GPIO` với index 261 kèm `1 1 0 2`: server không nhận request nào (F7, L2) | |
| 54 | `cmdline_confirm` | | | reset trả lời `no`: không gửi; `yes`: gửi | |
| 55 | `cmdline_sigint_while_waiting` | | | không có server, reset đang chờ 15 s, SIGINT: exit 130 trong 3 s | |
| 56 | `cmdline_args_beat_ini` | | | `-s`, `-l` thắng ini | |
| 57 | `cmdline_config_error` | | | `-s 192.0.2.1` không `-l`: exit 1, gợi ý | |
| 58 | `cmdline_firmware` | | | update thư mục tạm: success và notify | |
| 59 | `cmdline_net_two_ips` | | | server `127.0.0.2`, cmdline `127.0.0.3` đủ một lệnh đọc, một lệnh ghi | |
| 60 | `api_c_link` | `api_header_c.c` | 2b | chương trình C link với thư viện, chạy: `getVersion`, `resultName`, `init(NULL)` trả `ARG` | |
| 61 | `devresp_print_limit` | `device_request_test.cpp` (T) | 1b | `DevPrintWindow` với thời điểm truyền vào: 30 request trong một cửa sổ thì 20 được in; cửa sổ sau báo 10. Gửi 30 request tới responder: đủ 30 reply (D7) | |
| 62 | `api_deinit_cancels_queued` | `api_threads_test.cpp` (T) | 2b | 1 worker; callback đầu chờ ở một chốt; xếp thêm N lệnh; một thread gọi `deinit`; khi `getStats()` đã rỗng thì chờ 100 ms rồi mở chốt: đúng N `CANCELLED` (đường `dropEvents`, L9) | |
| 63 | `api_openclose_vs_commands` | `api_threads_test.cpp` (T) | 2b | một thread mở/đóng cùng địa chỉ, thread khác gửi lệnh: số callback = số lời gọi OK; hai `closePeer` đồng thời: một OK, một `BAD_PEER` (L9, D4) | |
| 64 | `api_queue_full_busy` | `api_threads_test.cpp` (T) | 2b | 1 worker bị chốt, `queue_limit` nhỏ: gọi tới khi `BUSY`; `closePeer` cũng `BUSY` và peer còn; mở chốt: đúng số callback bằng số lời gọi OK, rồi `closePeer` OK | |
| 65 | `fw2_client_load_not_queued` | `fw2_client_test.cpp` | 2b | pool một thread bận và hàng đợi đầy: `Internal` ở bước `Load`, không gửi gói nào | x |
| 66 | `cmdline_open_failed_from_pipe` | `cmdline_run.sh` | 4 | từ pipe, mở server hỏng rồi chạy lệnh: exit 1, `no server open`, server không nhận request (B2) | |
| 67 | `app_net_client_drops_other_source` | `app_run.sh` | 3b | server nghe `0.0.0.0` trả lời từ địa chỉ khác `server_ip`: client bỏ gói, lệnh `timeout` | |

Tổng 67 ca. `cmdline_run.sh` dùng **cổng cố định** 3388 (server), 3400, 3401 (không theo `CCTEST_PORT_BASE`), cùng luật với `app_run.sh`: mỗi lúc một lượt; cổng đang bị dùng thì script từ chối chạy; chạy được trong network namespace riêng (`unshare -rn`, lệnh ở đầu script). Script dùng `mktemp -d` và hàm `waitFor`/`check` như `app_run.sh`; đường tty (`isatty` đúng) không có ca tự động. **Chưa có ca tự động** cho: tiêm lỗi ở guard của `init` (D9) và bước dọn hỏng (teardown); Ctrl-C lần hai (L6); cuộc đua dòng còn trong bộ đệm sau tín hiệu (B1); dòng nhắc "server may still apply" (S1). Ca 46, 47 đặt `trap ... EXIT` để chắc chắn tắt server khi test hỏng giữa chừng. Đưa lệnh bằng `{ printf ...; sleep ...; } | cmdline` hoặc FIFO rồi so dòng. Ca 46, 47, 67 mở `0.0.0.0` trong WSL trong vài giây, với danh sách chỉ `127.0.0.3` (ca 46 không mở được cổng).

**Lệnh chạy:** `make -C tests test`, `asan`, `tsan` (chạy lại đủ 5/5), `apps-check`, `app-run CFG=plain|asan|tsan`, và `make` ở gốc.

**Giới hạn:** test tự động chỉ dùng `127.0.0.x` trên một máy: không kiểm được tường lửa, MTU, mất gói, độ trễ, địa chỉ nguồn khi nhiều card. Phải chạy tay một lần trên hai board trước duyệt cuối.

**Kịch bản chạy tay** (A chạy `cmdline`, B chạy `server`; thay địa chỉ thật):

1. B: `/etc/nemgmt/server.ini` thêm `[network] local_ip=<B>`, chưa thêm `allowed_clients`; chạy `nemgmt-server`: phải từ chối khởi động.
2. B: thêm `allowed_clients=<A>`; chạy lại: in `listening on UDP <B>:3388`, firmware off.
3. A: `cmdline.ini` đặt `local_ip=<A>`, `server_ip=<B>`; chạy `nemgmt-cmdline -c /etc/nemgmt/cmdline.ini`: in đúng hai địa chỉ; `online: yes` trong 10 s.
4. Chạy mỗi nhóm lệnh một lần (lệnh đọc trả `device fail` là đúng vì server chưa nối phần cứng), gồm reset có hỏi lại.
5. Rút dây mạng: lệnh trả `timeout`, `online: no` sau khoảng 3 chu kỳ; cắm lại: `yes`, lệnh chạy được mà không khởi động lại.
6. Máy thứ ba (hoặc A đổi IP): lệnh `timeout`, log B "source not allowed".
7. B: `[fwupdate] dir=/tmp/fwtest`, `version=1.0.0`, `allow_network=true`; A nâng cấp một file thử lên 1.1.0: `success`, notify. Xong thì gỡ `allow_network`.
8. Ctrl-C khi đang nâng cấp: thoát sạch, exit 130.

## 7. Đối chiếu yêu cầu

| Mã | Trả lời ở |
|---|---|
| F1 | §4.5, §4.7; ca 36 |
| F2 | §4.6 (cổng đếm); ca 37, 38 |
| F3 | §4.5 `inCallback`, §4.6; ca 41 |
| F4 | §4.5 luật 4; ca 42 |
| F5 | §4.2 (comment mã lỗi), §4.3, §4.9 ("may already have run") |
| F6 | §4.9 Vào ra; ca 51, 52, 55 |
| F7 | §4.3, §4.9 Số; ca 25, 53 |
| F8 | §4.7 bước 4–8; ca 24, 27 |
| F9 | §4.6, header `closePeer`; ca 28, 32 |
| F10 | §4.4 `RequestFactory`; ca 1, 5 |
| F11 | header `NEMGMT_API_deinit` |
| F12 | §4.7 bước 4 |
| F13 | §4.8 `parseIpv4`, `isLoopbackV4`, `isUnicastV4` |
| F14 | §4.2 STRUCTS, §4.7 bước 1; ca 24, 25 |
| F15 | §4.5 luật 1, §4.6 cổng; ca 19, 20 |
| F16 | §4.4 giả mã (bắt exception), §4.5; header; ca 5 |
| F17 | §4.5 luật 4 (command giữ nguyên); ca 36 |
| F18 | §4.6 bảng trạng thái; ca 39 |
| F19 | QĐ-102: mạng riêng, IP cố định; điều kiện xác thực trước khi nối phần cứng thật (Dũng ghi ARCHITECTURE §4.9); kịch bản tay |
| F20 | §4.8 bảng chế độ lọc; ca 15, 35 |
| F21 | §4.8 (lọc đặt trước `open`); ca 17 |
| F22 | §4.6, §4.8 (hai chế độ, đếm); ca 14, 16, 33, 34 |
| F23 | §4.8 `server.cpp` bước 3; ca 47 |
| F24 | rủi ro đã ghi ở §P 6.3, Lang chấp nhận (QĐ-102); không có việc code |
| F25 | **một phần**: §4.4 giới hạn in của responder thiết bị; §4.8 `LogRateLimit` của router. Log INFO mỗi request firmware chưa giới hạn: backlog (§2.2, L10) |
| F26 | §4.8 bảng khóa; ca 12, 46 |
| F27 | §4.8; ca 10, 48 |
| §P 5.7 F15, F16, F7, F9, F10, F11, F13, F26, F14 | như các hàng cùng mã ở trên |

**Điểm còn thiếu:** [CẦN XÁC NHẬN] hạn chờ lệnh thiết bị phía FPGA (§4.3); build PetaLinux với recipe mới (§4.10). [GIẢ ĐỊNH] 2 worker mặc định khi không có ini (§4.7); giới hạn in 20 request/giây (§4.4); tối đa 64 peer, 32 mục `allowed_clients`; mở trùng địa chỉ được phép; `cmdline` không đổi mã thoát khi server hay API báo lỗi lệnh, nhưng exit 1 khi đầu vào sai mà stdin không phải terminal (§4.9).

## 8. Trả lời review

Dũng duyệt "sau khi sửa" (D1–D9), Tú review (L1–L12); không có mức Cao, không đổi kiến trúc. Quân chấp nhận tất cả.

| Mã | Xử lý | Ở |
|---|---|---|
| D1 | Sửa: report firmware luôn hợp lệ, kể cả đường `onDrop` | §4.3, §4.5 luật 6; ca 36 |
| D2 | Sửa: đổi dữ liệu `noexcept`, không cấp phát, rồi mới `report()` | §4.5 luật 5, giả mã |
| D3 | Sửa: 2a chỉ kiểm cú pháp, link và chạy ở 2b | §4.10, §5; ca 8, 60 |
| D4, L1, L5 | Sửa: giữ chỗ trước, `startHeartbeat` là bước cuối có thể hỏng, cờ `kClosing` | §4.6; ca 63 |
| D5 | Sửa: sim đè handler heartbeat, `peer_id` khác | §6 |
| D6 | Sửa: `ApiState::blockingThreads` | §4.6, §4.7 bước 5 |
| D7 | Sửa: `DevPrintWindow`, khóa là static cục bộ, thêm ca | §4.4; ca 61 |
| D8 | Sửa: comment header (đặt 0, tương thích struct, `closePeer`, thread callback), `INTERNAL` của `deinit` | §4.2 |
| D9 | Sửa: guard RAII đưa `phase` về `kUninit`, bước 3 không `teardown` | §4.7 |
| L2 | Sửa: stdin không phải terminal thì dừng ở lỗi đầu, bỏ dòng dở dang | §4.9; ca 52, 53 |
| L3 | Sửa: `LogClose()` ở mọi nhánh thoát sớm; ca 48 so tên khóa | §4.8; ca 48 |
| L4 | Sửa: `teardown` bọc từng bước, chỉ về "Chưa init" khi đã dừng được | §4.7 |
| L6 | Sửa: `SA_RESETHAND` | §4.9 |
| L7 | Sửa: `waitEvent` có hạn, hút cạn pipe, cờ tín hiệu giữ nguyên | §4.9 |
| L8 | Sửa: `openEndpoint(ep, filter)`, endpoint giả | §4.8, §5 (3a); ca 17 |
| L9 | Sửa: thêm hai ca | ca 62, 63 |
| L10 | Ghi backlog, sửa hàng F25 | §2.2, §7 |
| L11 | Sửa: `ApiState::heartbeatMs` | §4.6, §4.7 bước 5 |
| L12 | Sửa: `NetworkConfig::present`, cảnh báo ở ba app | §4.8; ca 9 |
| Thêm | Comment bắt buộc ở `accept()`; `trap` ở ca 46, 47 | §4.5, §6 |

### Review code (bản 1.2)

| Mã | Người | Xử lý |
|---|---|---|
| C1, C2 | Tú (2a) | Sửa: `4b4bc82` (chép vào §4.2: `b1ea4e0`) |
| C3, C4 | Tú (3a) | Sửa: `02ba4f1` |
| H1–H4 | Tú (1a) | Sửa: `c6d1b37` |
| K1–K3 | Tú (1b) | Sửa: `c666aae` |
| N1–N5 | Tú (3b) | Sửa: `581c752` |
| A1 | Tú (2b), Dũng phán quyết | Sửa: `5459eaf` |
| A2, A4 | Tú (2b) | Sửa: `d394304` |
| A3 | Tú (2b) | Backlog: ca tiêm lỗi D9 và teardown |
| R1–R3 | Dũng (2b) | Sửa: `d394304` (R3 chép vào §4.2: `3f7d8e2`; câu ở §4.7) |
| R4 | Dũng (2b) | Đã sửa cùng A1 ở `5459eaf`: pool đầy không còn báo `ImageError` |
| R5 | Dũng (2b) | Sửa: bản 1.2, §4.8 |
| B1–B4, B6 | Tú (4) | Sửa: `6883e8b` |
| B5 | Tú (4) | Không sửa: Ctrl-C lần hai (L6) chưa có ca tự động, chỉ kiểm bằng đọc code |
| S1–S4 | Dũng (4) | Sửa: `6883e8b` (S1 chép vào §4.2: `1407b2d`) |
| S5 | Dũng (4) | Sửa: bản 1.2, §6 |
| S6 | Dũng (4) | Backlog: Makefile của ba app không phụ thuộc thư viện |
| S7 | Dũng (4) | Backlog: ba tiện ích API |
| L10 | Tú (LLD) | Backlog: log INFO mỗi request firmware |
