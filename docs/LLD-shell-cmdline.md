# LLD: bộ khung menu `platform/shell` và app `cmdline` viết lại theo reference

| | |
|---|---|
| Phiên bản | 1.0 (31/12/2026) |
| Người viết | Dũng |
| Căn cứ | QĐ-106 (Lang chốt trực tiếp việc thêm `platform/shell` và cách hiển thị); `reference/shell/`, `reference/cmdline/` (chỉ tham khảo, không nằm trong git) |
| Thay | `docs/LLD-api-cmdline.md` §4.9: phần chia file, `menu.h` và cây menu có phím `0`. Các luật vào ra, số, chờ kết quả, hỏi lại, mã thoát ở §4.9 đó **vẫn áp dụng** |
| Code nền | `main` `175cf2c` |
| Nhánh | `main` (QĐ-030) |
| Mức | M4, Lang đã duyệt điểm kiến trúc; code làm như M3 |

## 1. Bối cảnh cần biết

Trong reference, mỗi menu là một *prompt* (`sdk_prompt_t`) kèm một *bảng lệnh* (`sdk_shell_t[]`). Hàm `shell_dump` của prompt in bảng, đọc một số, gọi handler của dòng đó và trả về prompt kế tiếp. `main` chỉ lặp theo con trỏ prompt cho tới `NULL`. Ta giữ cấu trúc này.

Không chép các chỗ sau của `reference/shell/sdk_shell.cpp`:

| Chỗ trong reference | Hậu quả | Ở đây |
|---|---|---|
| `fgets` không kiểm kết quả (dòng 12) | hết đầu vào thì in lỗi lặp mãi | hết đầu vào thì kết thúc vòng lặp |
| `atoi` (dòng 13) | `2abc` được hiểu là 2 | cả dòng phải là một số |
| Số lớn hơn số dòng thì trả `NULL` (dòng 57–59) | gõ nhầm là thoát chương trình | in lỗi, hiện lại menu |
| Dòng kết thúc bảng `{0,NULL,NULL}` vẫn được đếm | gõ số ngay sau `Back` cũng là Back | dòng có `msg_id == 0` không chọn được |
| `rtn_prompt->parent = parent` với mọi prompt | handler trả về chính menu đó thì Back lặp mãi | không gán lại nếu prompt đã là menu đó hoặc menu cha (§4.2) |
| `usleep(500000)` sau handler | chờ thừa | bỏ; `cmdline` đã chờ đúng kết quả |

## 2. Phạm vi

**Trong phạm vi:** module `platform/shell`; viết lại phần menu và handler của `cmdline/`; Makefile liên quan; test.

**Ngoài phạm vi:** `platform/api`, `include/`, bản tin, `server`, `client`. Bộ lệnh, câu hỏi tham số và các dòng `[cmdline] ...` giữ nguyên chữ.

### Các quyết định

| | Quyết định | Lý do | Đã cân nhắc |
|---|---|---|---|
| a | Header nằm ở `platform/shell/nemgmt_shell.h`. `cmdline` thêm đúng một đường include `-I platform/shell`. Không đưa vào `include/`, không cài bằng `nemgmt.bb` | Đúng chỗ Lang chỉ và đúng cách bố trí của reference. App trong repo dùng lại được ngay. `-I` chỉ thấy một header nên `cmdline` vẫn không chạm được module platform khác | `include/nemgmt_shell.h`: header thành API công khai, sau này đổi là chạm G2. Khi có app ngoài repo cần shell thì thêm một dòng cài header vào recipe |
| b | Shell đọc dòng qua hàm do app đăng ký; không đăng ký thì đọc `stdin` đơn giản | Shell không cần biết pipe tín hiệu, pipe kết quả hay API. `Console` đã duyệt giữ nguyên trong `cmdline` | Chuyển `Console` vào shell: kéo theo khái niệm "kết quả API" và signal vào platform |
| c | Handler giữ chữ ký reference `(uint32_t tid, void* user_data)`; `user_data` là con trỏ app đăng ký (`App*`), không dùng biến toàn cục cho trạng thái app | Đúng dạng reference mà không cần toàn cục | Biến toàn cục như reference |
| d | §4.3 | | |
| e | §4.4 | | |
| f | §4.5 | | |

## 3. Ràng buộc

| Mã | Ràng buộc | Cách kiểm |
|---|---|---|
| C1 | `platform/shell` chỉ include header hệ thống, không include module platform nào | `grep -n '#include "' platform/shell/*` chỉ ra `nemgmt_shell.h` |
| C2 | Không module nào trong `platform/` include shell; `platform/include/nemgmt.h` cũng không | `grep -rn nemgmt_shell platform --include=*.h --include=*.cpp` chỉ ra file trong `platform/shell` |
| C3 | `cmdline` chỉ include `include/nemgmt_*.h`, `nemgmt_shell.h` và header hệ thống | build với đúng hai `-I`: `include`, `platform/shell` |
| C4 | Shell chỉ dùng trên một thread (`main`), không khóa, không tạo thread | review |
| C5 | Callback API không in, không gọi shell (như hiện nay) | review |
| C6 | Từ pipe, sau một dòng sai không dòng nào phía sau được đọc thành phím menu | ca 11, 13 và các ca sẵn có |
| C7 | Comment tiếng Anh, tab, guard `NAME_H_NEMGMT`, file mới LF, `platform/Makefile` giữ CRLF; tên `.cpp` trong platform không trùng (mọi `.o` chung một thư mục) | review |

## 4. Thiết kế chi tiết

### 4.1 Layer và thành phần

```mermaid
flowchart TB
  subgraph App["App cmdline"]
    main["main.cpp<br/>tham số, signal, init, vòng lặp prompt, deinit"]
    menus["nemgmt_main_menu, nemgmt_sub_menu_*<br/>bảng lệnh và handler"]
    support["app, console, callbacks<br/>đọc an toàn, hỏi tham số, chờ kết quả"]
  end
  subgraph Lib["libnemgmt.a"]
    shell["platform/shell<br/>in bảng, chọn dòng, chuyển prompt"]
    api["platform/api"]
    rest["messaging, command, worker, ..."]
  end
  main --> shell
  main --> menus
  main --> api
  menus --> shell
  menus --> support
  menus --> api
  support --> api
  shell -.->|"gọi qua con trỏ hàm:<br/>đọc dòng, báo dòng sai, handler"| App
  api --> rest
```

Shell và api không biết nhau.

| Layer | Làm | Không làm |
|---|---|---|
| `platform/shell` | in tiêu đề, bảng, dấu nhắc; đọc một dòng qua hàm đã đăng ký; kiểm số; gọi handler; tính prompt kế tiếp | không gọi API, không xử lý signal, không quyết mã thoát, không hỏi tham số lệnh, không ghi log |
| `cmdline`: menu | khai báo bảng, hỏi tham số, gọi API, in kết quả | không giữ luật của lệnh (API kiểm) |
| `cmdline`: `app`, `console`, `callbacks` | đọc `stdin` cùng pipe tín hiệu và pipe kết quả, trạng thái `App`, mã thoát | không biết có menu nào |

### 4.2 `platform/shell/nemgmt_shell.h`

```cpp
#ifndef NEMGMT_SHELL_H_NEMGMT
#define NEMGMT_SHELL_H_NEMGMT
#include <stddef.h>
#include <stdint.h>

// Text menus: a table of commands and a prompt for each menu. The app runs
//   while (prompt != NULL) prompt = nemgmt_prompt_dump("   ", prompt);
// Not thread safe: use it from one thread only.

typedef struct nemgmt_shell_t_  nemgmt_shell_t;
typedef struct nemgmt_prompt_t_ nemgmt_prompt_t;

// Handler of a row. tid: position of the row in its table, from 0. user_data: from the config.
// Returns the prompt of a sub menu, or NULL to stay in this menu.
typedef nemgmt_prompt_t* (*nemgmt_req_fp)(uint32_t tid, void* user_data);
// Shows one menu, runs one choice and returns the next prompt (NULL: end).
typedef nemgmt_prompt_t* (*nemgmt_shell_dump_fp)(const char* start_space);

struct nemgmt_shell_t_ {
	uint32_t      msg_id;          // 0: end of the table, not shown, cannot be chosen
	const char*   description;
	nemgmt_req_fp req;             // NULL: back to the parent menu, or quit in the first one
};

struct nemgmt_prompt_t_ {
	const char*          title;
	const char*          gtm;      // the text before the cursor, "Input: "
	nemgmt_shell_dump_fp shell_dump;
	nemgmt_prompt_t*     parent;   // set by the shell when the menu is entered
};

#define NEMGMT_SHELL_MAX_LINE 1024

enum {
	NEMGMT_SHELL_LINE = 0,         // buf holds a line, without its end of line
	NEMGMT_SHELL_INVALID,          // a line that cannot be used (too long, NUL byte)
	NEMGMT_SHELL_END               // no more input: the menu loop ends
};

typedef struct {
	// Reads one line into buf (size bytes with the final NUL). NULL: a plain reader of stdin.
	int  (*read_line)(char* buf, size_t size, void* user_data);
	// Called after the error message of a bad choice. May be NULL.
	void (*invalid_input)(void* user_data);
	void* user_data;               // given to the two functions above and to every handler
} nemgmt_shell_config_t;

// Copies *config. NULL: back to the defaults.
void nemgmt_shell_set_config(const nemgmt_shell_config_t* config);

void nemgmt_shell_dump(const char* start_space, const char* title, const char* prompt_msg,
	const nemgmt_shell_t* shells, int number_command);
// Reads a choice and runs it. parent: the prompt of this table, not NULL.
nemgmt_prompt_t* nemgmt_shell_prompt(nemgmt_prompt_t* parent, const nemgmt_shell_t* shells, int number_command);
nemgmt_prompt_t* nemgmt_prompt_dump(const char* start_space, nemgmt_prompt_t* prompt);
#endif
```

Khác reference: tiền tố tên, `const char*`, hàm dump trả `void`, thêm `nemgmt_shell_set_config`.

**Phần thân cần đúng:**

```cpp
nemgmt_prompt_t* nemgmt_shell_prompt(nemgmt_prompt_t* parent, const nemgmt_shell_t* shells, int number_command) {
	char line[NEMGMT_SHELL_MAX_LINE];
	const int got = readLine(line, sizeof(line));
	if (got == NEMGMT_SHELL_END) return NULL;
	const int position = got == NEMGMT_SHELL_LINE ? parsePosition(line) : 0;
	if (position < 1 || position > number_command || shells[position - 1].msg_id == 0) {
		printf("ERROR: Invalid input data\n");
		if (gConfig.invalid_input != NULL) gConfig.invalid_input(gConfig.user_data);
		return parent;
	}
	const nemgmt_shell_t& chosen = shells[position - 1];
	if (chosen.req == NULL) return parent->parent;
	nemgmt_prompt_t* next = chosen.req(static_cast<uint32_t>(position - 1), gConfig.user_data);
	if (next == NULL) return parent;
	// This menu or one above it: its parent stays, or Back would loop.
	for (const nemgmt_prompt_t* p = parent; p != NULL; p = p->parent)
		if (p == next) return next;
	next->parent = parent;
	return next;
}
```

- `parsePosition`: `strtol` cơ số 10 (nên `01` là 1), cho khoảng trắng hai đầu, phải hết chuỗi, kiểm `errno`, ngoài `1..INT_MAX` thì trả 0.
- Bộ đọc mặc định: `getchar` tới `\n`. Dòng dài hơn bộ đệm hoặc có byte NUL thì đọc bỏ tới hết dòng rồi trả `INVALID`. Gặp `EOF` thì trả `END`, dòng dở dang bị bỏ. Không dùng `fgets`: có byte NUL thì không biết dòng kết thúc ở đâu.
- `nemgmt_shell_dump` in như reference: `"\n********************%s********************\n"`, từng dòng `"%s%02d. %s\n"` (số là vị trí trong bảng), `"\n%s"`, rồi `fflush(stdout)` vì dấu nhắc không có xuống dòng.
- `nemgmt_prompt_dump(…, NULL)` trả `NULL`.

### 4.3 `cmdline/`: chia file

| File hiện nay | File mới | Cách làm |
|---|---|---|
| `menu.cpp` | `nemgmt_main_menu.cpp` | `git mv`, viết lại |
| `menu.h` | `nemgmt_main_menu.h` | `git mv`, viết lại |
| `cmd_connection.cpp` | `nemgmt_sub_menu_connection.cpp` | `git mv`, thêm bảng |
| `cmd_gpio.cpp` | `nemgmt_sub_menu_gpio.cpp` | `git mv`, thêm bảng; reset chuyển sang file system |
| `cmd_device.cpp` | `nemgmt_sub_menu_rf_dac.cpp` | `git mv`, thêm bảng; tách hai phần dưới |
| (từ `cmd_device.cpp`) | `nemgmt_sub_menu_chip_read.cpp`, `nemgmt_sub_menu_performance.cpp` | mới |
| `cmd_firmware.cpp` | `nemgmt_sub_menu_firmware.cpp` | `git mv`, thêm bảng |
| (từ `cmd_gpio.cpp`) | `nemgmt_sub_menu_system.cpp` | mới |
| | `nemgmt_sub_menu.h` | mới: khai báo bảy hàm `..._get_global_prompt` (reference có một header một dòng cho mỗi menu; gộp cho gọn) |
| `main.cpp`, `app.*` | giữ tên | sửa (dưới đây) |
| `Makefile` | giữ tên | thêm một `-I` (§4.5) |
| `console.*`, `callbacks.*`, `cmdline.ini` | giữ nguyên | không sửa |

**G4: sáu đường dẫn cũ mất đi, đều do đổi tên bằng `git mv`:** `cmdline/menu.cpp`, `menu.h`, `cmd_connection.cpp`, `cmd_gpio.cpp`, `cmd_device.cpp`, `cmd_firmware.cpp`. Không file nào bị xóa hẳn. `app`, `console`, `callbacks` giữ tên vì reference không có phần tương ứng và phần này đã qua review.

**Khuôn một menu con** (mọi menu giống nhau; tên hàm theo reference, handler và bảng để `static`):

```cpp
#include "nemgmt_sub_menu.h"
#include "app.h"

using namespace Cmdline;

#define NEMGMT_SUB_MENU_SYSTEM_PROMPT_MSG "Input: "
#define NEMGMT_SUB_MENU_SYSTEM_TITLE_MSG  "System"
enum {
	NEMGMT_SUB_MENU_SYSTEM_RESET_ID = 1,
	NEMGMT_SUB_MENU_SYSTEM_QUIT_ID
};

static nemgmt_prompt_t* nemgmt_sub_menu_system_shell_global_dump(const char* start_space);
static nemgmt_prompt_t* nemgmt_reset_system_request_handler(uint32_t tid, void* user_data);

static const nemgmt_shell_t g_sub_menu_system_shell_tbl[] = {
	{NEMGMT_SUB_MENU_SYSTEM_RESET_ID, "Reset", nemgmt_reset_system_request_handler},
	{NEMGMT_SUB_MENU_SYSTEM_QUIT_ID, "Back ...", NULL},
	{0, NULL, NULL}  // Finish
};
static nemgmt_prompt_t g_sub_menu_system_prompt_global = {
	NEMGMT_SUB_MENU_SYSTEM_TITLE_MSG, NEMGMT_SUB_MENU_SYSTEM_PROMPT_MSG,
	nemgmt_sub_menu_system_shell_global_dump, NULL
};

nemgmt_prompt_t* nemgmt_sub_menu_system_shell_get_global_prompt(uint32_t, void*) {
	return &g_sub_menu_system_prompt_global;
}
static nemgmt_prompt_t* nemgmt_sub_menu_system_shell_global_dump(const char* start_space) {
	const int number_command = sizeof(g_sub_menu_system_shell_tbl) / sizeof(nemgmt_shell_t);
	nemgmt_shell_dump(start_space, g_sub_menu_system_prompt_global.title, g_sub_menu_system_prompt_global.gtm,
		g_sub_menu_system_shell_tbl, number_command);
	return nemgmt_shell_prompt(&g_sub_menu_system_prompt_global, g_sub_menu_system_shell_tbl, number_command);
}

static nemgmt_prompt_t* nemgmt_reset_system_request_handler(uint32_t, void* user_data) {
	runStatus(appOf(user_data), "resetSystem", NEMGMT_API_resetSystem, true);
	return NULL;
}
```

Menu chính cùng khuôn: handler của mỗi dòng là `nemgmt_sub_menu_<tên>_shell_get_global_prompt`, dòng cuối `{NEMGMT_MAIN_MENU_QUIT_ID, "Quit", NULL}`; `nemgmt_main_menu.h` khai báo `nemgmt_prompt_t* nemgmt_main_menu_shell_get_global_prompt(void);`. Thân các handler lệnh chép từ `*Action` hiện có, đổi `return;` thành `return NULL;`.

**`app.h`, `app.cpp`:** bỏ 21 khai báo `*Action`, thêm:

```cpp
inline App& appOf(void* user_data) { return *static_cast<App*>(user_data); }

// A command without parameters whose reply is only the status (was status() in cmd_gpio.cpp).
void runStatus(App& app, const char* name, int (*send)(nemgmt_peer_t, nemgmt_result_cb, void*), bool risky);

// The two functions given to the shell. user_data: the App.
int  readShellLine(char* buf, size_t size, void* user_data);
void shellInputInvalid(void* user_data);
```

| `Console::readLine` | `readShellLine` làm | trả về |
|---|---|---|
| `kLine` | chép vào `buf`; có byte NUL hoặc dài quá `size - 1` thì không dùng | `LINE` hoặc `INVALID` |
| `kTooLong` | `lineTooLong(app)` | `INVALID` |
| `kEnd` | in xuống dòng; mã thoát vẫn 0 | `END` |
| `kSignal` | `interrupted(app)`: mã thoát 130 | `END` |

`shellInputInvalid`: `stdin` không phải terminal thì `stopApp(app, kExitError)`; terminal thì không làm gì, menu hiện lại.

**`main.cpp`:** sau khi mở server, thay `runMenu(app, mainMenu())` bằng:

```cpp
const nemgmt_shell_config_t shell = {readShellLine, shellInputInvalid, &app};
nemgmt_shell_set_config(&shell);
nemgmt_prompt_t* prompt = nemgmt_main_menu_shell_get_global_prompt();
while (prompt != NULL && !app.stop) {
	printNotifies();
	prompt = nemgmt_prompt_dump("   ", prompt);
}
```

`app.stop` giữ nguyên nghĩa: handler gặp Ctrl-C, hết đầu vào giữa lệnh hoặc dòng sai từ pipe đều đặt cờ này; vòng lặp dừng ở mọi cấp menu. Thêm một dòng ở đầu như reference, sau khi `init` xong: `[cmdline] version <NEMGMT_API_getVersion()>`.

**Mã thoát giữ nguyên:** Quit hoặc hết đầu vào ở menu 0; dòng sai từ pipe, hết đầu vào giữa lệnh, không khởi động được 1; `SIGINT`/`SIGTERM` 130.

```mermaid
sequenceDiagram
  participant M as main
  participant S as platform/shell
  participant H as handler (menu con)
  participant C as app, console
  participant A as platform/api
  loop prompt khác NULL và chưa dừng
    M->>M: in notify đã nhận
    M->>S: nemgmt_prompt_dump(prompt)
    S->>S: in tiêu đề, bảng, "Input: "
    S->>C: readShellLine
    alt hết đầu vào hoặc Ctrl-C
      C-->>S: END
      S-->>M: NULL
    else dòng sai
      S->>S: in ERROR: Invalid input data
      S->>C: shellInputInvalid (từ pipe: đặt dừng, mã 1)
      S-->>M: menu hiện tại
    else Back / Quit
      S-->>M: menu cha, hoặc NULL ở menu chính
    else chọn menu con
      S->>H: get_global_prompt
      H-->>S: prompt con, shell gán parent
      S-->>M: prompt con
    else chọn lệnh
      S->>H: handler(tid, App)
      H->>C: hỏi tham số
      H->>A: NEMGMT_API_...(callback)
      H->>C: chờ kết quả hoặc Ctrl-C
      A-->>C: callback trên thread worker: chép kết quả, đánh thức
      C-->>H: có kết quả
      H->>H: in kết quả
      H-->>S: NULL (ở lại menu)
      S-->>M: menu hiện tại
    end
  end
  M->>A: NEMGMT_API_deinit
```

### 4.4 Hiển thị đổi gì

```text

********************Main menu********************
   01. Connection
   02. GPIO
   03. Chip read
   04. RF / DAC
   05. Performance
   06. Firmware
   07. System
   08. Quit

Input: 
```

| | Trước | Sau |
|---|---|---|
| Tiêu đề | `== GPIO ==` | `********************GPIO********************` |
| Dòng menu | `  1 Set` | `   01. Set` |
| Về / thoát | phím `0` | mục cuối, `Back ...` hoặc `Quit` |
| Dấu nhắc | `> ` | `Input: ` |
| Chọn sai | `[cmdline] invalid input: no such menu entry` | `ERROR: Invalid input data` |
| Dòng quá dài ở menu | `[cmdline] line too long, ignored` | dòng đó, rồi `ERROR: Invalid input data` |
| Số hex ở menu (`0x1`) | nhận | không nhận; tham số lệnh vẫn nhận hex |

Số của mục cuối: menu chính **8**; Connection **5**; GPIO **9**; Chip read **4**; RF / DAC **4**; Performance **2**; Firmware **2**; System **2**. Số của các lệnh khác không đổi.

⚠️ **Script đang đưa lệnh qua pipe mà dùng `0` để về hoặc thoát sẽ dừng với mã 1.** Phải đổi sang số ở trên, hoặc bỏ phần thoát và để hết đầu vào ở menu.

**Sửa `tests/cmdline_run.sh`** (chỉ các ca có phím `0` của menu; `0` là tham số lệnh thì giữ):

| Ca | Đầu vào mới |
|---|---|
| `cmdline_basic_commands` | `2\n1\n3\n1\n2\n0\n2\n9\n`; `3\n2\n4\n`; `1\n4\n3\n5\n`; `5\n1\n2\n8\n` |
| `cmdline_bad_numbers` | `api.out`: `2\n1\n100\n1\n1\n0\n2\n9\n8\n`; `key.out`: thêm kiểm có `ERROR: Invalid input data` |
| `cmdline_open_failed_from_pipe` | `1\n1\nnot-an-ip\n\n5\n2\n1\n7\n1\n1\n0\n2\n` |
| `cmdline_all_device_commands` | dòng GPIO kết thúc bằng `9`; chip read bằng `4`; RF / DAC `4\n1\n100\n2\n0\n0\n0\n100\n3\n0\n0\n0\n4\n`; `7\n1\nyes\n2\n8\n` |
| `cmdline_confirm` | `7\n1\nno\n2\n8\n`; `7\n1\nyes\n2\n8\n` |
| `cmdline_args_beat_ini` | `1\n4\n5\n8\n` |
| `cmdline_net_two_ips` | `1\n4\n5\n2\n1\n1\n1\n1\n0\n2\n9\n8\n` |

Các ca còn lại không có phím `0` của menu nên không đổi.

### 4.5 Build

| File | Thay đổi |
|---|---|
| `platform/shell/Makefile` | mới, chép `platform/api/Makefile` |
| `platform/Makefile` (CRLF) | `SUBDIRS` thêm `shell` ở cuối |
| `cmdline/Makefile` | `INC += -I$(ROOT_DIR)/include/ -I$(ROOT_DIR)/platform/shell/`; sửa comment đầu file |
| `tests/Makefile` | `PLATFORM_DIRS` thêm `shell`; `CMDLINE_FLAGS` thêm `-I../platform/shell`; sửa comment dòng 95 |
| `Makefile` gốc, `nemgmt.bb`, `.gitignore` | không đổi: recipe chạy `make` gốc, tên binary và file cài ra như cũ |

## 5. Thứ tự commit

| # | Commit | Ai | File |
|---|---|---|---|
| 1 | `Shell: menu framework in platform/shell` | Long; Vân test | `platform/shell/*`, `platform/Makefile`, `tests/shell_test.cpp`, `tests/Makefile` (`PLATFORM_DIRS`) |
| 2 | `Cmdline: menus after the reference, on platform/shell` | Long; Vân test | `cmdline/*`, `tests/cmdline_run.sh`, `tests/Makefile` (`CMDLINE_FLAGS`) |

Vân viết test từ §4.2 và §4.4 cùng lúc Long code. Quay lui: `git revert` commit 2 rồi 1.

Ước lượng: `platform/shell` khoảng 150 dòng code và Makefile 52 dòng (chép); `cmdline` khoảng 600 dòng trong 10 file menu, thay cho khoảng 390 dòng của 6 file cũ, `app` và `main` thêm khoảng 45; test khoảng 300 dòng.

## 6. Kế hoạch test

Ca đơn vị ở `tests/shell_test.cpp`, include `"shell/nemgmt_shell.h"`; đưa dòng vào bằng `read_line` giả, xem chữ in ra bằng `StdoutCapture`; mỗi ca gọi `nemgmt_shell_set_config(NULL)` khi xong. Các ca này không biên dịch được trên code cũ. Cột "đỏ cũ": `x` là ca chạy được với code cũ và phải đỏ.

| # | Tên ca | Kiểm gì | đỏ cũ |
|---|---|---|---|
| 1 | `shell_dump_format` | chữ in ra đúng từng ký tự như §4.4; dòng `msg_id == 0` không in | |
| 2 | `shell_handler_gets_tid_and_user_data` | dòng thứ 2: `tid == 1`, đúng `user_data`; trả `NULL` thì ở lại menu | |
| 3 | `shell_sub_menu_back_quit` | vào menu con: `parent` được gán; Back về menu chính; Quit trả `NULL` | |
| 4 | `shell_invalid_choice` | `0`, `-1`, `abc`, `2abc`, rỗng, `99999999999999999999`, số lớn hơn bảng, số của dòng kết thúc bảng: in `ERROR`, `invalid_input` gọi đúng một lần, không gọi handler, trả menu hiện tại | |
| 5 | `shell_number_forms` | `1`, `01`, ` 1 ` đều chọn dòng 1 | |
| 6 | `shell_end_of_input` | `END`: trả `NULL`, không in lỗi, không gọi handler | |
| 7 | `shell_unusable_line` | `INVALID`: như chọn sai; `invalid_input` là `NULL` cũng không sập | |
| 8 | `shell_returning_open_menu_keeps_parent` | handler trả về chính menu đó hoặc menu cha: `parent` không đổi, Back và Quit vẫn thoát được | |
| 9 | `shell_default_reader` | `stdin` thay bằng file tạm (`dup2`, `clearerr`): dòng thường; dòng 5000 byte và dòng có NUL là lỗi mà dòng sau còn nguyên; dòng dở dang ở cuối là hết đầu vào | |
| 10 | `cmdline_menu_display` | `cmdline_run.sh`: `2\n9\n8\n`, mã 0; có đúng tiêu đề và mọi dòng của menu chính và GPIO | x |
| 11 | `cmdline_key_zero_is_invalid` | `0\n7\n1\nyes\n`: mã 1, có `ERROR: Invalid input data`, server không nhận request | x |
| 12 | `cmdline_every_menu_and_back` | vào rồi ra cả bảy menu bằng mục cuối, Quit: mã 0, đủ bảy tiêu đề, không có `ERROR` | x |
| 13 | `cmdline_long_line_at_menu` | mở rộng `cmdline_long_line_and_eof`: có cả `line too long, ignored` và `ERROR: Invalid input data`, mã 1 | x |
| 14 | `cmdline_sigint_at_menu` | chờ thấy `Input: ` rồi `kill -INT`: mã 130, `interrupted`, `bye` | x |
| 15 | `cmdline_terminal_bad_key_goes_on` | chạy dưới terminal giả: `printf '99\n8\n' \| script -qec "<lệnh>" /dev/null`: in `ERROR`, menu hiện lại, mã 0. Máy không có `script` thì bỏ qua và in rõ là bỏ qua (WSL hiện có, util-linux 2.41.3) | x |

**Lệnh chạy:** `make -C tests test`; `asan`, `tsan` cho các ca `shell_*` (tsan 5 lần); `apps-check`; `app-run CFG=plain|asan|tsan`; `make` ở gốc. Một lượt đủ bộ khi xong cả hai commit.

**Chưa có ca tự động:** Ctrl-C trên terminal thật; `bitbake` với recipe. [CẦN XÁC NHẬN: `petalinux-build -c nemgmt` sau thay đổi, do Lang chạy.]
