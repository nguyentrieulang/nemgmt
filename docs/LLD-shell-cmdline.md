# LLD: bộ khung menu `platform/shell` và app `cmdline` viết lại theo reference

| | |
|---|---|
| Phiên bản | 1.1 (31/12/2026): một menu cho mọi lệnh (QĐ-107), sửa theo review của Tú (F1–F6), khớp code đã commit. Bản 1.0 (`9930f6f`) chia bảy menu con |
| Người viết | Dũng |
| Căn cứ | QĐ-106 (Lang chốt trực tiếp việc thêm `platform/shell` và cách hiển thị); QĐ-107 (Lang: một menu cho tất cả các lệnh); `reference/shell/`, `reference/cmdline/` (chỉ tham khảo, không nằm trong git) |
| Thay | `docs/LLD-api-cmdline.md` §4.9: phần chia file, `menu.h` và cây menu có phím `0`. Các luật vào ra, số, chờ kết quả, hỏi lại, mã thoát ở §4.9 đó **vẫn áp dụng** |
| Code | `abd9cd8` (Shell), `d42aac5` (Cmdline); nền là `175cf2c` |
| Nhánh | `main` (QĐ-030) |
| Mức | M4, Lang đã duyệt điểm kiến trúc; code làm như M3 |

## 1. Bối cảnh cần biết

Trong reference, mỗi menu là một *prompt* (`sdk_prompt_t`) kèm một *bảng lệnh* (`sdk_shell_t[]`). Hàm `shell_dump` của prompt in bảng, đọc một số, gọi handler của dòng đó và trả về prompt kế tiếp. `main` chỉ lặp theo con trỏ prompt cho tới `NULL`. Ta giữ cấu trúc này. Khác reference ở một điểm do Lang chọn (QĐ-107): `cmdline` chỉ có một menu; `platform/shell` vẫn hỗ trợ menu con cho app khác.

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
| d | Một bảng lệnh: 21 lệnh theo thứ tự nhóm cũ, `Quit` là số 22 (§4.3) | Lang chọn (QĐ-107). Mô tả từng dòng tự đủ nghĩa (`GPIO set`, `Read flash id`) | Bảy menu con như reference (bản 1.0) |
| e | Chỉ `menu.cpp`, `menu.h` đổi tên; `cmd_*.cpp` giữ tên và giữ handler | Ít file đổi, lịch sử git liền mạch | Mỗi menu con một file `nemgmt_sub_menu_*` (bản 1.0) |
| f | Hai hàm nối shell với `Console` nằm trong `main.cpp` | `app`, `console`, `callbacks` không cần biết shell (F5) | Đặt trong `app.*` (bản 1.0) |

## 3. Ràng buộc

| Mã | Ràng buộc | Cách kiểm |
|---|---|---|
| C1 | `platform/shell` chỉ include header hệ thống, không include module platform nào | `grep -n '#include "' platform/shell/*` chỉ ra `nemgmt_shell.h` |
| C2 | Không module nào trong `platform/` include shell; `platform/include/nemgmt.h` cũng không | `grep -rn nemgmt_shell platform --include=*.h --include=*.cpp` chỉ ra file trong `platform/shell` |
| C3 | `cmdline` chỉ include `include/nemgmt_*.h`, `nemgmt_shell.h` và header hệ thống | build với đúng hai `-I`: `include`, `platform/shell`. Trong app chỉ `nemgmt_main_menu.h` include `nemgmt_shell.h` |
| C4 | Shell chỉ dùng trên một thread (`main`), không khóa, không tạo thread | review |
| C5 | Callback API không in, không gọi shell (như hiện nay) | review |
| C6 | Luật của `cmdline`, không phải của shell: từ pipe, sau một dòng sai không dòng nào phía sau được đọc thành phím menu. Shell báo qua `invalid_input` rồi vẫn đọc tiếp; app tự dừng vòng lặp | `cmdline_key_zero_is_invalid`, `cmdline_long_line_and_eof`, `cmdline_bad_numbers`, `cmdline_open_failed_from_pipe` |
| C7 | Comment tiếng Anh, tab, guard `NAME_H_NEMGMT`, file mới LF, `platform/Makefile` giữ CRLF; tên `.cpp` trong platform không trùng (mọi `.o` chung một thư mục) | review |

## 4. Thiết kế chi tiết

### 4.1 Layer và thành phần

```mermaid
flowchart TB
  subgraph App["App cmdline"]
    main["main.cpp<br/>tham số, signal, init, vòng lặp prompt, deinit<br/>readShellLine, shellInputInvalid"]
    menu["nemgmt_main_menu<br/>một bảng: 21 lệnh và Quit"]
    cmds["cmd_connection, cmd_gpio,<br/>cmd_device, cmd_firmware<br/>handler của từng lệnh"]
    support["app, console, callbacks<br/>đọc an toàn, hỏi tham số, chờ kết quả"]
  end
  subgraph Lib["libnemgmt.a"]
    shell["platform/shell<br/>in bảng, chọn dòng, chuyển prompt"]
    api["platform/api"]
    rest["messaging, command, worker, ..."]
  end
  main --> shell
  main --> menu
  main --> support
  main --> api
  menu --> shell
  menu --> cmds
  cmds --> support
  cmds --> api
  support --> api
  shell -.->|"gọi qua con trỏ hàm:<br/>đọc dòng, báo dòng sai, handler"| App
  api --> rest
```

Shell và api không biết nhau. `support` không biết shell.

| Layer | Làm | Không làm |
|---|---|---|
| `platform/shell` | in tiêu đề, bảng, dấu nhắc; đọc một dòng qua hàm đã đăng ký; kiểm số; gọi handler; tính prompt kế tiếp | không gọi API, không xử lý signal, không quyết mã thoát, không hỏi tham số lệnh, không ghi log |
| `cmdline`: `main` | khởi động, dừng; nối shell với `Console` bằng hai hàm; lặp theo prompt | không biết lệnh nào |
| `cmdline`: `nemgmt_main_menu` | khai báo bảng lệnh và prompt | không hỏi tham số, không gọi API |
| `cmdline`: `cmd_*` | hỏi tham số, gọi API, in kết quả | không giữ luật của lệnh (API kiểm) |
| `cmdline`: `app`, `console`, `callbacks` | đọc `stdin` cùng pipe tín hiệu và pipe kết quả, trạng thái `App`, mã thoát | không biết có menu nào, không include header shell |

### 4.2 `platform/shell/nemgmt_shell.h`

```cpp
#ifndef NEMGMT_SHELL_H_NEMGMT
#define NEMGMT_SHELL_H_NEMGMT
#include <stddef.h>
#include <stdint.h>

// Text menus: a table of commands and a prompt for each menu. The app runs
//   while (prompt != NULL) prompt = nemgmt_prompt_dump("   ", prompt);
// Not thread safe: use it from one thread only.
// Prompts and tables must live as long as the loop runs: make them static.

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
	// Returns a NEMGMT_SHELL_* code; any other value is taken as NEMGMT_SHELL_END.
	int  (*read_line)(char* buf, size_t size, void* user_data);
	// Called after the error message of a bad choice. May be NULL.
	// The shell goes on to read the next line: an app whose input is a pipe, where the lines that
	// follow may belong to a command, must stop its loop here.
	void (*invalid_input)(void* user_data);
	void* user_data;               // given to the two functions above and to every handler
} nemgmt_shell_config_t;

// Copies *config. NULL: back to the defaults.
void nemgmt_shell_set_config(const nemgmt_shell_config_t* config);

// Prints the title, the rows of the table (numbered by position) and the prompt text.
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
	if (got != NEMGMT_SHELL_LINE && got != NEMGMT_SHELL_INVALID) return NULL;
	const int position = got == NEMGMT_SHELL_LINE ? parsePosition(line) : 0;
	if (position < 1 || position > number_command || shells[position - 1].msg_id == 0) {
		printf("ERROR: Invalid input data\n");
		if (gConfig.invalid_input != NULL) gConfig.invalid_input(gConfig.user_data);
		return parent;
	}
	const nemgmt_shell_t& chosen = shells[position - 1];
	if (chosen.req == NULL) return parent != NULL ? parent->parent : NULL;
	nemgmt_prompt_t* next = chosen.req(static_cast<uint32_t>(position - 1), gConfig.user_data);
	if (next == NULL) return parent;
	// This menu or one above it: its parent stays, or Back would loop.
	for (const nemgmt_prompt_t* p = parent; p != NULL; p = p->parent)
		if (p == next) return next;
	next->parent = parent;
	return next;
}
```

- `read_line` trả mã lạ thì coi như `END`: vòng lặp dừng, không chạy lệnh nào (F2).
- Handler và `Back` với `parent` là `NULL` vẫn an toàn: trả `NULL`, tức là kết thúc (F4).
- `parsePosition`: `strtol` cơ số 10 (nên `01` là 1), cho khoảng trắng hai đầu, phải hết chuỗi, kiểm `errno`, ngoài `1..INT_MAX` thì trả 0.
- Bộ đọc mặc định: `getchar` tới `\n`. Dòng dài hơn bộ đệm hoặc có byte NUL thì đọc bỏ tới hết dòng rồi trả `INVALID`. Gặp `EOF` thì trả `END`, dòng dở dang bị bỏ. Một `\r` cuối dòng được bỏ (F6). Không dùng `fgets`: có byte NUL thì không biết dòng kết thúc ở đâu.
- `nemgmt_shell_dump` in như reference: `"\n********************%s********************\n"`, từng dòng `"%s%02d. %s\n"` (số là vị trí trong bảng), `"\n%s"`, rồi `fflush(stdout)` vì dấu nhắc không có xuống dòng.
- `nemgmt_prompt_dump` trả `NULL` khi prompt là `NULL` hoặc `shell_dump` là `NULL` (F4).
- Prompt và bảng phải sống suốt vòng lặp, nên khai báo tĩnh (F4).

### 4.3 `cmdline/`: một menu

| File | Nội dung | So với trước (`175cf2c`) |
|---|---|---|
| `nemgmt_main_menu.cpp` | id, bảng 22 dòng, prompt, hàm dump | thay `menu.cpp` (`git mv`, viết lại) |
| `nemgmt_main_menu.h` | `nemgmt_main_menu_shell_get_global_prompt` và khai báo 21 handler | thay `menu.h` (`git mv`, viết lại) |
| `cmd_connection.cpp` | handler 1–4 | giữ tên, đổi chữ ký hàm |
| `cmd_gpio.cpp` | handler 5–12 và 21 (reset dùng chung hàm `status()` với save, clear, reload) | như trên |
| `cmd_device.cpp` | handler 13–19 | như trên |
| `cmd_firmware.cpp` | handler 20 | như trên |
| `main.cpp` | thêm `readShellLine`, `shellInputInvalid`, dòng version, vòng lặp prompt | sửa |
| `app.h` | bỏ 21 khai báo `*Action`, thêm `appOf()` | sửa |
| `app.cpp`, `console.*`, `callbacks.*`, `cmdline.ini` | | không đổi |

**G4:** hai đường dẫn cũ mất đi do đổi tên: `cmdline/menu.cpp`, `cmdline/menu.h`.

**Bảng lệnh** (dạng reference: id, mô tả, handler; dòng cuối `{0, NULL, NULL}`):

| Số | Mô tả | Handler (`nemgmt_..._request_handler`) |
|---|---|---|
| 1 | Open server | `open_server` |
| 2 | Close server | `close_server` |
| 3 | Server online? | `online` |
| 4 | Device info | `device_info` |
| 5 | GPIO set | `set_gpio` |
| 6 | GPIO save | `save_gpio` |
| 7 | GPIO read | `read_gpio` |
| 8 | GPIO clear | `clear_gpio` |
| 9 | GPIO reload | `reload_gpio` |
| 10 | GPIO manual test | `manual_test_gpio` |
| 11 | GPIO manual mask | `manual_gpio_mask` |
| 12 | GPIO set cmd | `set_gpio_cmd` |
| 13 | Read flash id | `read_flash_id` |
| 14 | Read RDAC | `read_rdac` |
| 15 | Read MAX2871 | `read_max2871` |
| 16 | Set DAC freq | `set_dac_freq` |
| 17 | Set DAC61416 | `set_dac61416` |
| 18 | Set ADL4355 | `set_adl4355` |
| 19 | Performance (CPU, RAM) | `performance` |
| 20 | Firmware update | `firmware` |
| 21 | Reset device | `reset_device` |
| 22 | Quit | `NULL` |

Khuôn một handler: lấy `App` từ `user_data`, hỏi tham số, gọi API, in kết quả, luôn trả `NULL` (ở lại menu):

```cpp
nemgmt_prompt_t* nemgmt_set_dac_freq_request_handler(uint32_t, void* user_data) {
	App& app = appOf(user_data);
	uint32_t mhz = 0;
	if (!needPeer(app) || !ask(app, "frequency MHz", mhz)) return NULL;
	run(app, "setDacFreq", [&app, mhz] { return NEMGMT_API_setDacFreq(app.peer, mhz, onResult, nullptr); });
	return NULL;
}
```

Thêm lệnh mới: một id, một dòng bảng trước `Quit`, một khai báo, một handler. Số của `Quit` đổi theo.

**Hai hàm nối trong `main.cpp`** (F1, F5):

| `Console::readLine` | `readShellLine` làm | trả về |
|---|---|---|
| `kLine` | dòng dài từ `size` byte trở lên hoặc có byte NUL thì từ chối, không cắt; còn lại chép vào `buf` | `INVALID` hoặc `LINE` |
| `kTooLong` | `lineTooLong(app)` | `INVALID` |
| `kSignal` | `interrupted(app)`: mã thoát 130 | `END` |
| `kEnd` | in xuống dòng; mã thoát vẫn 0 | `END` |

Vì sao không được cắt: `21`, 1500 khoảng trắng rồi `x` mà cắt thì thành `21`, tức là Reset device.

`shellInputInvalid`: `stdin` không phải terminal thì `stopApp(app, kExitError)`; terminal thì không làm gì, menu hiện lại.

**Vòng lặp:**

```cpp
const nemgmt_shell_config_t shell = {readShellLine, shellInputInvalid, &app};
nemgmt_shell_set_config(&shell);
nemgmt_prompt_t* prompt = nemgmt_main_menu_shell_get_global_prompt();
while (prompt != NULL && !app.stop) {
	printNotifies();
	prompt = nemgmt_prompt_dump("   ", prompt);
}
```

`app.stop` giữ nguyên nghĩa: handler gặp Ctrl-C, hết đầu vào giữa lệnh hoặc dòng sai từ pipe đều đặt cờ này. Sau khi `init` xong, app in `[cmdline] version <NEMGMT_API_getVersion()>` như reference.

**Mã thoát giữ nguyên:** Quit hoặc hết đầu vào ở menu 0; dòng sai từ pipe, hết đầu vào giữa lệnh từ pipe, không khởi động được 1; `SIGINT`/`SIGTERM` 130.

```mermaid
sequenceDiagram
  participant M as main
  participant S as platform/shell
  participant H as handler (cmd_*)
  participant C as app, console
  participant A as platform/api
  loop prompt khác NULL và chưa dừng
    M->>M: in notify đã nhận
    M->>S: nemgmt_prompt_dump(prompt)
    S->>S: in tiêu đề, bảng, "Input: "
    S->>M: readShellLine
    M->>C: Console::readLine
    C-->>M: dòng, quá dài, Ctrl-C hoặc hết đầu vào
    alt hết đầu vào hoặc Ctrl-C
      M-->>S: END
      S-->>M: NULL
    else dòng sai
      M-->>S: LINE không phải số dòng, hoặc INVALID
      S->>S: in ERROR: Invalid input data
      S->>M: shellInputInvalid (từ pipe: đặt dừng, mã 1)
      S-->>M: chính menu đó
    else Quit
      M-->>S: LINE "22"
      S-->>M: NULL
    else chọn lệnh
      M-->>S: LINE "1".."21"
      S->>H: handler(tid, App)
      H->>C: hỏi tham số
      H->>A: NEMGMT_API_...(callback)
      H->>C: chờ kết quả hoặc Ctrl-C
      A-->>C: callback trên thread worker: chép kết quả, đánh thức
      C-->>H: có kết quả
      H->>H: in kết quả
      H-->>S: NULL (ở lại menu)
      S-->>M: chính menu đó
    end
  end
  M->>A: NEMGMT_API_deinit
```

Close server và Server online? không có callback: API trả kết quả ngay.

### 4.4 Hiển thị

> **Từ `63efb42` (QĐ-109, Lang 31/12/2026):** menu có hơn 10 dòng được hiện thì `nemgmt_shell_dump` in hai cột, xếp theo cột (nửa đầu bên trái, nửa sau bên phải); từ 10 dòng trở xuống vẫn một cột như reference. Số vẫn là vị trí trong bảng. Menu `cmdline` thành 11 hàng (`01`–`11` trái, `12`–`22` phải), cả khối 14 dòng, vừa terminal 24 dòng. Khối một cột bên dưới là bản trước đó. Ca: `shell_two_columns`, `cmdline_menu_display`. Phát hiện D1 (§7) đóng bằng thay đổi này.

```text

********************Main menu********************
   01. Open server
   02. Close server
   03. Server online?
   04. Device info
   05. GPIO set
   06. GPIO save
   07. GPIO read
   08. GPIO clear
   09. GPIO reload
   10. GPIO manual test
   11. GPIO manual mask
   12. GPIO set cmd
   13. Read flash id
   14. Read RDAC
   15. Read MAX2871
   16. Set DAC freq
   17. Set DAC61416
   18. Set ADL4355
   19. Performance (CPU, RAM)
   20. Firmware update
   21. Reset device
   22. Quit

Input:
```

| | Trước | Sau |
|---|---|---|
| Menu | menu chính và bảy menu con | một menu |
| Tiêu đề | `== GPIO ==` | `********************Main menu********************` |
| Dòng menu | `  1 Set` | `   05. GPIO set` |
| Thoát | phím `0` | `22` |
| Dấu nhắc | `> ` | `Input: ` |
| Chọn sai | `[cmdline] invalid input: no such menu entry` | `ERROR: Invalid input data` |
| Dòng quá dài ở menu | `[cmdline] line too long, ignored` | trên 4096 byte: dòng đó, rồi `ERROR: Invalid input data`; từ 1024 tới 4096 byte: chỉ `ERROR: Invalid input data` |
| Số hex ở menu (`0x1`) | nhận | không nhận; tham số lệnh vẫn nhận hex |

⚠️ **Mọi số menu đã đổi.** Script cũ đưa lệnh qua pipe sẽ chạy sai lệnh, không chỉ sai phím thoát: `2` trước mở menu GPIO, nay là Close server. Phải viết lại script theo bảng ở §4.3.

⚠️ **Mỗi lần hiện menu tốn 26 dòng.** Trên terminal 24 dòng, kết quả của lệnh vừa chạy bị đẩy khỏi màn hình khi menu hiện lại; phải cuộn lên để xem (phát hiện D1, §7).

### 4.5 Build

| File | Thay đổi |
|---|---|
| `platform/shell/Makefile` | mới, giống hệt `platform/api/Makefile` |
| `platform/Makefile` (CRLF) | `SUBDIRS` thêm `shell` ở cuối |
| `cmdline/Makefile` | `INC += -I$(ROOT_DIR)/include/ -I$(ROOT_DIR)/platform/shell/`; comment đầu file |
| `tests/Makefile` | `PLATFORM_DIRS` thêm `shell`; `CMDLINE_FLAGS` thêm `-I../platform/shell`; comment |
| `Makefile` gốc, `nemgmt.bb`, `.gitignore` | không đổi: recipe chạy `make` gốc, tên binary và file cài ra như cũ |

## 5. Commit

| # | Commit | File |
|---|---|---|
| 1 | `abd9cd8` Shell: menu framework platform/shell after reference/shell | `platform/shell/*`, `platform/Makefile`, `tests/shell_test.cpp`, `tests/Makefile` (`PLATFORM_DIRS`) |
| 2 | `d42aac5` Cmdline: one menu on platform/shell, structure and look of reference/cmdline | `cmdline/*`, `tests/cmdline_run.sh`, `tests/Makefile` (`CMDLINE_FLAGS`) |

Quay lui: `git revert` commit 2 rồi 1.

## 6. Test

### Ca đơn vị: `tests/shell_test.cpp`

Đưa dòng vào bằng `read_line` giả, xem chữ in ra bằng `StdoutCapture`. Module mới nên các ca này không biên dịch được trên code cũ.

| # | Tên ca | Kiểm gì |
|---|---|---|
| 1 | `shell_dump_format` | chữ in ra đúng từng ký tự; dòng `msg_id == 0` không in |
| 2 | `shell_handler_gets_tid_and_user_data` | dòng thứ 2: `tid == 1`, đúng `user_data`; trả `NULL` thì ở lại menu |
| 3 | `shell_sub_menu_back_quit` | vào menu con: `parent` được gán; Back về menu trên; Quit trả `NULL`; prompt `NULL` hoặc không có `shell_dump` trả `NULL` |
| 4 | `shell_invalid_choice` | `0`, số âm, chữ, `2abc`, rỗng, số tràn, số lớn hơn bảng, số của dòng kết thúc bảng, `1 2`: in `ERROR`, `invalid_input` gọi đúng một lần, không gọi handler, trả menu hiện tại |
| 5 | `shell_number_forms` | `1`, `01`, khoảng trắng hai đầu, tab và `\r` đều chọn dòng 1 |
| 6 | `shell_end_of_input` | `END` và mã lạ: trả `NULL`, không in lỗi, không gọi handler |
| 7 | `shell_unusable_line` | `INVALID`: như chọn sai; `invalid_input` là `NULL` cũng không sập |
| 8 | `shell_returning_open_menu_keeps_parent` | handler trả về chính menu đó hoặc menu trên: `parent` không đổi, Back và Quit vẫn thoát được |
| 9 | `shell_default_reader` | `stdin` thay bằng file tạm: dòng thường, `\r\n`; dòng 5000 byte và dòng có NUL là lỗi mà dòng sau còn nguyên; dòng dở dang ở cuối là hết đầu vào |
| 10 | `shell_hole_row_keeps_numbers` (*) | dòng `msg_id == 0` ở giữa bảng: không in, không chọn được, dòng sau giữ số |
| | (biên 1023/1024 ký tự của bộ đọc mặc định: kiểm trong `shell_default_reader`; `shell_dump == NULL` và Back với `parent == NULL`: trong `shell_sub_menu_back_quit`) | Vân gộp vào ca sẵn có, theo A1 của Tú |

### Ca chạy app thật: `tests/cmdline_run.sh`

| Tên ca | Đầu vào ở menu | Kiểm gì |
|---|---|---|
| `cmdline_basic_commands` | `5` và 5 tham số; `14`; `4`, `3`; `19`, `22` | GPIO set, RDAC, device info, online, performance, Quit mã 0 |
| `cmdline_two_lines_one_write` | `3\n4\n` trong một lần ghi | cả hai dòng đều được dùng; đóng pipe thì mã 0 |
| `cmdline_long_line_and_eof` | 5000 ký tự; `21\0x`; `21`, 1500 khoảng trắng, `x`; `3` rồi hết; `5` rồi hết giữa lệnh; `21`, `yes` không xuống dòng | dòng không dùng được bị từ chối, không bao giờ thành `21`; hết đầu vào ở menu mã 0, giữa lệnh mã 1; server không nhận request nào |
| `cmdline_bad_numbers` | `5` và tham số sai; `99`; `5\n100\n...\n22` | tham số sai và phím menu sai: mã 1; API từ chối thì app chạy tiếp |
| `cmdline_open_failed_from_pipe` | `1\nnot-an-ip\n\n5\n...` | mở server hỏng thì không lệnh nào phía sau được chạy |
| `cmdline_all_device_commands` | 5–18, 21, 22 | đủ 15 lệnh thiết bị, mỗi lệnh một kết quả |
| `cmdline_confirm` | `21\nno\n22\n`; `21\nyes\n22\n` | hỏi lại trước khi reset |
| `cmdline_sigint_while_waiting` | `21\nyes\n` rồi `SIGINT` | mã 130, báo lệnh có thể đã chạy |
| `cmdline_args_beat_ini` | `4\n22\n` | `-s`, `-l` thắng file ini; tham số dòng lệnh sai |
| `cmdline_config_error` | | cấu hình sai: mã 1 |
| `cmdline_firmware` | `20`, file, version, `yes` | nâng cấp firmware tới khi xong |
| `cmdline_net_two_ips` | `4`, `5`..., `22` | client và server ở hai IP |
| `cmdline_menu_display` | `22\n` | version, tiêu đề, đủ 22 dòng, không có dòng 23, dấu nhắc |
| `cmdline_key_zero_is_invalid` | `0\n21\nyes\n` | mã 1, server không nhận request |
| `cmdline_sigint_at_menu` | `SIGINT` khi đang ở menu | mã 130 |
| `cmdline_terminal_bad_key_goes_on` | `99\n22\n` dưới terminal giả (`script`) | in `ERROR`, menu hiện lại, mã 0. Máy không có `script` thì bỏ qua và in rõ |
| `cmdline_close_and_open` (*) | `2`, `1` với hai dòng trống, `4`, `22`; `2\n2\n22\n` | đóng rồi mở lại server cấu hình; đóng hai lần từ pipe: mã 1 |
| (trong `cmdline_long_line_and_eof`) | `22` và khoảng trắng, 1023 rồi 1024 ký tự | dòng đầu dùng được, dòng sau bị từ chối (Vân gộp, theo A1 của Tú) |

(*) Vân thêm sau `d42aac5`.

Long đã chạy bản `d42aac5` của kịch bản với `cmdline` cũ: 1 ca đạt, 15 ca đỏ (thân commit `d42aac5`). Kết quả chạy đủ bộ, asan, tsan: báo cáo của Vân, `docs/BAO-CAO-buoc-shell-cmdline.md`.

So với bản 1.0: bỏ `cmdline_every_menu_and_back` (không còn menu con; Back do ca 3 và 8 kiểm), gộp `cmdline_long_line_at_menu` vào `cmdline_long_line_and_eof`.

**Lệnh chạy:** `make -C tests test`; `asan`, `tsan` cho các ca `shell_*` (tsan 5 lần); `apps-check`; `app-run CFG=plain|asan|tsan`; `make` ở gốc.

**Chưa có ca tự động:** Ctrl-C trên terminal thật (F7, kiểm tay); `bitbake` với recipe. [CẦN XÁC NHẬN: `petalinux-build -c nemgmt` sau thay đổi, do Lang chạy.]

## 7. Phát hiện review và cách xử lý

**Tú, review LLD 1.0:** đạt kèm sửa.

| Mã | Nội dung | Xử lý |
|---|---|---|
| F1 | Hàm nối không được cắt dòng dài hoặc dòng có NUL | Sửa: `readShellLine` kiểm trước khi chép (§4.3); ca `cmdline_long_line_and_eof` |
| F2 | `read_line` trả mã lạ | Sửa: coi như `END` (§4.2); ca 6 |
| F3 | Sau `invalid_input` shell vẫn đọc tiếp, dễ hiểu nhầm | Sửa: comment ở header; C6 ghi rõ là luật của `cmdline` |
| F4 | Vòng đời prompt và bảng; `parent`, `shell_dump` là `NULL` | Sửa: comment ở header, hai chỗ kiểm `NULL` (§4.2); ca 3 |
| F5 | Hai hàm nối làm `app.*` phụ thuộc shell | Sửa: chuyển sang `main.cpp` (§4.1, §4.3) |
| F6 | Bộ đọc mặc định để lại `\r` | Sửa: bỏ một `\r` cuối dòng (§4.2); ca 9 |
| F7 | Ctrl-C trên terminal thật chưa có ca tự động | Giữ: kiểm tay (§6) |

**Dũng, review code `9930f6f..d42aac5`:** đạt, không có phát hiện Cao hay TB. C1–C7 đúng trên code; không có thay đổi kiến trúc ngoài QĐ-106, QĐ-107.

| Mã | Mức | Nội dung | Đề xuất |
|---|---|---|---|
| D1 | Thấp | Menu 26 dòng đẩy kết quả lệnh khỏi terminal 24 dòng (§4.4). Hệ quả của việc gộp một menu và hiển thị theo reference | Giữ, báo Lang. Muốn sửa thì in hai cột hoặc chờ Enter sau mỗi lệnh khi ở terminal; cả hai đều khác reference |
| D2 | Thấp | Đầu `tests/cmdline_run.sh` chỉ dẫn tới LLD cũ (ca 50–59) | Thêm một dòng trỏ sang §6 của file này |

D2: Vân đã thêm dòng chỉ dẫn. D1: giữ, đã báo Lang.

**Tú, review code `9930f6f..d42aac5`:** đạt, không có phát hiện Cao hay TB. Đường dừng và mã thoát giống bản trước; 21 handler chỉ đổi chữ ký; các lệnh cần xác nhận vẫn đòi `yes`; F1–F6 có trên code.

| Mã | Mức | Nội dung | Xử lý |
|---|---|---|---|
| A1 | Thấp | Chưa có ca kiểm đúng biên bộ đệm 1023/1024 (code đúng ở `cmdline/main.cpp` và `nemgmt_shell.cpp`) | Sửa: Vân thêm vào `cmdline_long_line_and_eof` và `shell_default_reader` |

**Vân, soát test và chạy đủ bộ:** đạt; kết quả và phát hiện V1–V3 (Thấp, giữ nguyên) ở `docs/BAO-CAO-buoc-shell-cmdline.md`.
