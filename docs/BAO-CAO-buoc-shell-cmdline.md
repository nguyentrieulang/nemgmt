# Báo cáo bước: kiểm thử `platform/shell` và `cmdline` một menu (QĐ-106, QĐ-107, M3)

| Mục | Giá trị |
|---|---|
| Ngày | 31/12/2026 |
| Người kiểm | Vân (soát độc lập test của Long) |
| Nhánh | `main`; commit được kiểm `abd9cd8`, `d42aac5` |
| HEAD lúc chạy | `2a16b7d` (sau `d42aac5` không đổi `platform/`, `cmdline/`, `tests/`, `include/`, `server/`, `client/`), cộng sửa test chưa commit của bước này |
| Môi trường | WSL2 (kernel 6.18.58.1), g++ 15.2.0, 8 luồng build; `BUILD=$HOME/.cache/nemgmt/tb-van`, `CCTEST_PORT_BASE=27000` |
| Đặc tả | `docs/LLD-shell-cmdline.md` (§6) |

**Kết luận: Đạt.** Mọi lệnh đã chạy đều exit 0, không có ca đỏ, không có báo cáo sanitizer. Không sửa code sản phẩm.

## 1. Kết quả

Có hai lượt. Lượt 1 chạy trước khi gộp ca biên theo yêu cầu của Quân; lượt 2 chạy trên bản test cuối cho các phần bị ảnh hưởng.

| Lệnh | Lượt | Kết quả |
|---|---|---|
| `make -j8 -C tests test` | 2 | 396 passed, 0 failed; `ledger_oom` 14 nhóm passed, 0 failed (lượt 1: 397 passed, hơn một ca vì ca biên còn tách riêng) |
| asan, 29 ca `api_*` | 1 | 29/29 passed |
| asan, 10 ca `shell_*` | 2 | 10/10 passed |
| tsan, 29 ca `api_*`, 5 lượt | 1 | 29/29 passed mỗi lượt |
| tsan, 10 ca `shell_*`, 5 lượt | 2 | 10/10 passed mỗi lượt |
| `make -C tests apps-check` | 1 | exit 0 |
| `make -j8` ở gốc (tại cây làm việc) | 1 | exit 0 |
| `make -j8` trên bản chép sạch các file git theo dõi | 2 | exit 0, 0 dòng `warning:` |
| `tests/cmdline_run.sh` plain, asan | 2 | 17 passed, 0 failed mỗi cấu hình |
| `tests/cmdline_run.sh` tsan, 5 lượt | 2 | 17 passed, 0 failed cả 5 |
| `tests/app_run.sh` plain, asan | 1 | 12 passed, 0 failed mỗi cấu hình |
| `tests/app_run.sh` tsan, 5 lượt | 1 | 12 passed, 0 failed cả 5 |

Cách chạy:
- asan/tsan: build `asan-bin`, `tsan-bin`, rồi gọi thẳng `run_tests_asan|tsan <tên ca>` cho từng ca với `CCTEST_PORT_BASE` 27400/27500.
- Hai kịch bản app chạy trong `unshare -rn` vì cổng 3388 đang do một tiến trình `server` khác (pid 358404) giữ; không đụng tới tiến trình đó. Đích `make -C tests app-run` chưa chạy.
- Không có ca `[SKIP]`: ca dùng `script` (terminal giả) có chạy.

## 2. Phạm vi và ca thêm

Soát `tests/shell_test.cpp` và `tests/cmdline_run.sh` so với `platform/shell/nemgmt_shell.{h,cpp}`, `cmdline/main.cpp`, `cmdline/nemgmt_main_menu.cpp`.

### 2.1 Ca mới (2)

| Ca | Kiểm gì |
|---|---|
| `shell_hole_row_keeps_numbers` | Dòng `msg_id == 0` ở giữa bảng: không hiện, không chọn được, các dòng khác giữ số |
| `cmdline_close_and_open` | Mục 2 "Close server" trước đó chưa có ca: đóng, mở lại với địa chỉ cấu hình, gọi device info; đóng hai lần từ pipe thì exit 1 |

### 2.2 Bổ sung vào ca có sẵn

| Ca | Thêm |
|---|---|
| `shell_default_reader` | Dòng 1023 ký tự dùng được, 1024 ký tự bị từ chối (A1 của Tú) |
| `cmdline_long_line_and_eof` | `22` + 1021 dấu cách: exit 0; `22` + 1022 dấu cách: exit 1 và `ERROR: Invalid input data` (A1) |
| `shell_invalid_choice` | Giá trị `4294967297` (vượt `INT_MAX` nhưng không `ERANGE`; ca cũ không bắt được khi bỏ kiểm `INT_MAX`) |
| `shell_sub_menu_back_quit` | Prompt có `shell_dump == NULL`; dòng Back với `parent == NULL` |
| Đầu `tests/cmdline_run.sh` | Một dòng trỏ tới `docs/LLD-shell-cmdline.md` §6 (D2 của Dũng) |

**Danh sách ca cuối so với bốn tên Dũng đã ghi vào LLD §6:** giữ `shell_hole_row_keeps_numbers`, `cmdline_close_and_open`; **bỏ** `shell_default_reader_line_limit` (gộp vào `shell_default_reader`) và `cmdline_menu_line_limit` (gộp vào `cmdline_long_line_and_eof`). Cần sửa LLD §6 cho khớp. Tổng: 10 ca `shell_*`, 17 ca trong `cmdline_run.sh`.

### 2.3 Thử đột biến (trên bản chép của `nemgmt_shell.cpp`, bộ test cuối)

| Đột biến | Kết quả |
|---|---|
| Bỏ kiểm `value > INT_MAX` | đỏ: `shell_invalid_choice` |
| Biên dòng lệch một (cả hai phía) | đỏ: `shell_default_reader` |
| Bỏ kiểm `msg_id == 0` | đỏ: `shell_invalid_choice`, `shell_hole_row_keeps_numbers` |
| Bỏ kiểm `shell_dump != NULL` | chương trình test chết giữa chừng, không in tổng kết |
| Bỏ cắt `\r` cuối dòng | **vẫn xanh** (xem V1) |

Biên ở `cmdline/main.cpp:80` chưa thử đột biến. "Đỏ trên code cũ" không áp dụng: `platform/shell` là thành phần mới.

## 3. Phát hiện

| Mã | Mức | Nội dung | Đề xuất |
|---|---|---|---|
| V1 | Thấp | `platform/shell/nemgmt_shell.cpp:24` cắt `\r`, nhưng qua API công khai không quan sát được: `parsePosition` đã bỏ qua khoảng trắng cuối, và `\r` vẫn tính vào giới hạn 1023. Không phải lỗi; không viết được ca phân biệt | Giữ nguyên |
| V2 | Thấp | `nemgmt_shell.h` ghi `parent` "not NULL", code vẫn xử lý `NULL` cho dòng Back; ca mới khóa hành vi phòng thủ này | Giữ nguyên; nếu bỏ xử lý `NULL` thì bỏ luôn phần kiểm đó |
| V3 | Thấp | Có ca dựa vào thời gian: `cmdline_sigint_while_waiting` chờ cố định 0.5 s sau câu hỏi rồi mới `kill`; `cmdline_basic_commands` chờ 1.5 s cho mẫu hiệu năng; `cmdline_firmware` chờ 1 s cho notify. Không chập chờn trong các lượt này, có thể đỏ khi máy quá tải | Ghi nhận |

## 4. Chưa kiểm

- Ctrl-C và Ctrl-D trên terminal thật (chỉ có `kill -INT` và `script`).
- Build bằng bitbake/PetaLinux.
- Hai board (chỉ loopback, hai địa chỉ `127.0.0.x`).
- asan/tsan cho phần còn lại của bộ test (ngoài `shell_*`, `api_*`).
