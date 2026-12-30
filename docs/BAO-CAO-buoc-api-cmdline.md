# Báo cáo bước 5: kiểm thử cuối "API thư viện, header công khai, app cmdline" (QĐ-102, M3)

| Mục | Giá trị |
|---|---|
| Ngày | 30/12/2026 |
| Người kiểm | Vân (không tự viết test hay code của chức năng này) |
| Nhánh | `main`; dải commit `53bf953..4f168b7` |
| HEAD lúc chạy | `3f7d8e2` (lượt 1) và `4f168b7` (lượt 2), xem §1 |
| Môi trường | WSL2 (kernel 6.18.58.1), g++ 15.2.0, 8 luồng build; `BUILD=$HOME/.cache/nemgmt/tb-van`, `CCTEST_PORT_BASE=27000` |
| Đặc tả | `docs/LLD-api-cmdline.md` bản 1.2 (§5 bước, §6 kế hoạch 67 ca) |

**Kết luận: Đạt.** Mọi lệnh đã chạy đều exit 0, không có ca đỏ hay chập chờn, không có báo cáo sanitizer. Còn các khoảng trống test ở §4 và những gì chưa kiểm ở §6.

## 1. Kết quả

Trong lúc chạy, HEAD đổi từ `3f7d8e2` sang `4f168b7`. Commit code duy nhất ở giữa là `6883e8b` (chỉ `cmdline/*`, comment trong `include/`, `nemgmt.bb`, `tests/cmdline_run.sh`); `platform/` và các `*_test.cpp` không đổi (`git diff --stat 3f7d8e2 HEAD`; diff của `include/` chỉ là comment). Các commit còn lại chỉ đổi `docs/`.

### 1.1 Lượt 1, trên `3f7d8e2` (bộ đơn vị, vẫn có giá trị cho HEAD mới)

| Lệnh (`make -j8 -C tests <đích> BUILD=... CCTEST_PORT_BASE=27000`) | Kết quả |
|---|---|
| `test` | exit 0; 385 passed, 0 failed; `ledger_oom` 14 nhóm passed, 0 failed; `api-header-check`, `api-c-check` chạy trong đích này |
| `asan` | exit 0; 385 passed, 0 failed; không có báo cáo sanitizer |
| `tsan`, lượt 1 đến 5 | exit 0 cả 5; mỗi lượt 385 passed, 0 failed; không có báo cáo sanitizer |

`asan` và `tsan` của bộ `*_test.cpp` **không chạy lại** trên `4f168b7` vì mã nguồn chúng biên dịch không đổi (ngoài comment trong header).

Ở lượt 1 còn chạy `apps-check`, `make` gốc và hai kịch bản app; các bước này chạy sát lúc `6883e8b` được commit nên không dùng làm kết quả, đã thay bằng lượt 2.

### 1.2 Lượt 2, trên `4f168b7`

| Lệnh | Kết quả |
|---|---|
| `make -j8 -C tests test` | exit 0; 385 passed, 0 failed |
| `make -C tests apps-check` | exit 0 |
| `make -j8` ở gốc (không `make clean`) | exit 0; 0 dòng `warning:` |
| `make -C tests demo` và các binary demo asan, tsan | exit 0 |
| `tests/app_run.sh` plain, asan | 12 passed, 0 failed mỗi cấu hình |
| `tests/app_run.sh` tsan, 5 lượt | 12 passed, 0 failed cả 5 |
| `tests/cmdline_run.sh` plain, asan | 11 passed, 0 failed mỗi cấu hình |
| `tests/cmdline_run.sh` tsan, 5 lượt | 11 passed, 0 failed cả 5 |

Hai kịch bản chạy trực tiếp trong network namespace riêng (`unshare -rn sh -c 'ip link set lo up && ...'`) vì cổng `127.0.0.1:3388` của máy đang do một tiến trình `server` khác giữ (không đụng tới). Đích `make -C tests app-run` **chưa chạy**.

### 1.3 Kiểm tay thêm (không phải ca tự động)

`demo_cmdline` với `demo_server` (bản plain, `4f168b7`, namespace riêng), đi qua đủ 15 mục lệnh thiết bị, đóng và mở lại server, device info:

- Server nhận đủ 15 MsgID; tham số trên dây đúng thứ tự ở set GPIO (7, 1, 2, 0, 4), manual test (1), mask (11, 22, 33), set cmd (3, 44), DAC freq (100), DAC61416 (1, 2, 3, 400), ADL4355 (1, -5, 1).
- Bốn lệnh đọc trả `device fail` (server chưa nối phần cứng); lệnh ghi trả `ok`.
- Đóng server rồi gọi lệnh cần peer từ pipe: in `no server open`, exit 1 (đúng B2). Đóng rồi mở lại: device info trả `ok`.

## 2. Phạm vi đã làm (theo commit)

| Bước LLD | Commit |
|---|---|
| 1a `DeviceRequestCommand`, `PerfGetCommand` | `4274617` |
| 1b giới hạn in của responder | `c6d1b37`, `c666aae` |
| 2a header công khai, chuyển bộ đọc `[log]` | `c874354`, `4b4bc82` |
| 2b `platform/api` | `153dcec`, `5459eaf`, `d394304` |
| 3a `[network]`, bộ lọc nguồn | `0b016c2` |
| 3b server, client lấy địa chỉ từ `[network]` | `02ba4f1`, `581c752` |
| 4 app `cmdline/`, recipe | `31d04a7`, `6883e8b` |
| Tài liệu | `b1ea4e0`, `3f7d8e2`, `1407b2d`, `d926bed`, `4f168b7` |

## 3. Soát ca test theo LLD §6

Đủ 67/67 ca có trong code, không ca nào của LLD bị thiếu. 47 ca đơn vị có dòng `PASS` đúng tên trong cả 8 log (`test`, `asan`, `tsan` 1 đến 5 của lượt 1, `test` của lượt 2).

| Số | Tên TEST / ca script | File (`tests/`) |
|---|---|---|
| 1 | `devreq_sends_each_msgid` | `device_request_test.cpp` |
| 2 | `devreq_status_and_timeout` | như trên |
| 3 | `devreq_wrong_reply_is_bad_reply` | như trên |
| 4 | `devreq_cancelled_on_shutdown` | như trên |
| 5 | `devreq_factory_throw_and_invalid` | như trên |
| 6 | `perfget_once` | như trên |
| 7 | `perfget_cancelled_and_timeout` | như trên |
| 8 | đích `api-header-check` | `api_header_c.c` |
| 9 | `net_ini_defaults_and_values` | `net_ini_test.cpp` |
| 10 | `net_ini_unknown_key_fails` | như trên |
| 11 | `net_ini_bad_address` | như trên |
| 12 | `net_ini_allowed_list` | như trên |
| 13 | `filter_allow_all_unchanged` | `source_filter_test.cpp` |
| 14 | `filter_empty_list_drops_all` | như trên |
| 15 | `filter_ip_and_port` | như trên |
| 16 | `filter_counted_remove` | như trên |
| 17 | `filter_active_before_open` | như trên |
| 18 | `filter_add_remove_race` | như trên |
| 19 | `callstate_both_orders` | `api_call_test.cpp` |
| 20 | `callstate_race_exactly_once` | như trên |
| 21 | `api_before_init` | `api_basic_test.cpp` |
| 22 | `api_init_twice_and_reinit` | như trên |
| 23 | `api_init_port_busy_cleans_up` | như trên |
| 24 | `api_init_bad_config` | như trên |
| 25 | `api_bad_args_no_callback` | như trên |
| 26 | `api_addresses` | như trên |
| 27 | `api_no_blocking_pool` | như trên |
| 28 | `api_peer_limit_and_close` | như trên |
| 29 | `api_all_device_commands` | `api_command_test.cpp` |
| 30 | `api_info_and_perf` | như trên |
| 31 | `api_firmware_e2e` | như trên |
| 32 | `api_close_pending_still_called` | như trên |
| 33 | `api_two_peers_same_addr` | như trên |
| 34 | `api_close_last_blocks_source` | `api_basic_test.cpp` |
| 35 | `api_online` | như trên |
| 36 | `api_deinit_cancels_pending` | `api_threads_test.cpp` |
| 37 | `api_calls_during_deinit` | như trên |
| 38 | `api_openpeer_vs_deinit_reinit` | như trên |
| 39 | `api_double_init_deinit_threads` | như trên |
| 40 | `api_callback_never_on_caller` | như trên |
| 41 | `api_deinit_refused_in_callbacks` | như trên |
| 42 | `api_callback_throw` | như trên |
| 43 | `api_call_from_callback` | `api_command_test.cpp` |
| 44 | `app_net_allowed_ip_works` | `app_run.sh` |
| 45 | `app_net_other_ip_dropped` | như trên |
| 46 | `app_net_refuses_without_list` | như trên |
| 47 | `app_net_fw_needs_allow` | như trên |
| 48 | `app_net_bad_key_exits` | như trên |
| 49 | `app_net_client_loopback_local` | như trên |
| 50 | `cmdline_basic_commands` | `cmdline_run.sh` |
| 51 | `cmdline_two_lines_one_write` | như trên |
| 52 | `cmdline_long_line_and_eof` | như trên |
| 53 | `cmdline_bad_numbers` | như trên |
| 54 | `cmdline_confirm` | như trên |
| 55 | `cmdline_sigint_while_waiting` | như trên |
| 56 | `cmdline_args_beat_ini` | như trên |
| 57 | `cmdline_config_error` | như trên |
| 58 | `cmdline_firmware` | như trên |
| 59 | `cmdline_net_two_ips` | như trên |
| 60 | đích `api-c-check` | `api_header_c.c` |
| 61 | `devresp_print_limit` | `device_request_test.cpp` |
| 62 | `api_deinit_cancels_queued` | `api_threads_test.cpp` |
| 63 | `api_openclose_vs_commands` | như trên |
| 64 | `api_queue_full_busy` | như trên |
| 65 | `fw2_client_load_not_queued` | `fw2_client_test.cpp` |
| 66 | `cmdline_open_failed_from_pipe` | `cmdline_run.sh` |
| 67 | `app_net_client_drops_other_source` | `app_run.sh` |

## 4. Phát hiện khi soát test (ca yếu, khoảng trống)

Không phát hiện lỗi code. Các điểm dưới đây là về độ phủ.

| Mã | Mức | Điểm | Đề xuất |
|---|---|---|---|
| V1 | TB | Bảng đổi kết quả firmware sang `NEMGMT_ERR_FW_*` (`platform/api/ApiResult.cpp:60-69`) không có ca nào đi qua API: ca 31 chỉ đường thành công, ca 36 chỉ `CANCELLED`; `api_basic_test.cpp` chỉ kiểm tên mã. Đổi nhầm hai dòng trong bảng thì bộ test vẫn xanh | Thêm ca API cho ít nhất: ảnh không đọc được, version bị từ chối, server bận |
| V2 | TB | B1 (sau Ctrl-C không dùng dòng còn trong bộ đệm, chặn một `yes` gửi sẵn xác nhận reset) không có ca tự động; dòng nhắc "server may still apply" của firmware cũng không (Long đã ghi trong `6883e8b`) | Backlog: ép được thì thêm ca cho B1 ở mức `Console` |
| V3 | TB | Ca script của `cmdline` chỉ gửi 3 trong 15 lệnh thiết bị (set GPIO, read RDAC, reset). 12 mục còn lại nối sai hàm hoặc sai thứ tự tham số thì không bị bắt. Đã kiểm tay ở §1.3: đúng | Thêm một ca đi hết menu và so dòng `fields` của server |
| V4 | Thấp | Ca 36 (nửa sau), 42, 62: không ép được đường bỏ khỏi hàng đợi (`dropEvents`/`onDrop`), vì worker chạy lệnh đang chờ cũng cho `CANCELLED` (comment trong test đã ghi). LLD §6 ca 62 ghi "đường `dropEvents`" | Ghi vào LLD là đường này chỉ được ca 19 bảo đảm |
| V5 | Thấp | Ca 38 không chứng minh được `openPeer` đã thật sự chồng lên `deinit`; ca 40 không kiểm thread của callback firmware và notify | Backlog |
| V6 | Thấp | Ca 61: khi loạt 30 request mất từ 900 ms trở lên thì chỉ còn assert lỏng `>= 21` | Chấp nhận |
| V7 | Thấp | Ca 30, 31 không có đường `has_* = 0` (counter hoặc fwVersion vắng) ở mức API | Backlog |

Đã biết và đã chấp nhận: không có ca tiêm lỗi cho D9 và teardown hỏng; đường nhập từ terminal của `cmdline` và Ctrl-C lần hai (L6) không có ca tự động.

**Đỏ trên code cũ:** các ca LLD đánh dấu `x` (44 đến 49, 65) Vân **chưa** chạy trên code cũ.

## 5. Sai khác so với LLD

- LLD bản 1.2 đã ghi các chỗ lệch phát sinh khi code (đọc ảnh không xếp được thì `Internal`; `cmdline_run.sh` dùng cổng cố định 3388/3400/3401; thêm ca 64 đến 67).
- Còn lại: mô tả đường của ca 62 (V4).

## 6. Chưa kiểm được

- `bitbake` / `petalinux-build -c nemgmt` với recipe mới: **chưa chạy** (máy này không có PetaLinux).
- Chưa chạy trên hai board thật (kịch bản chạy tay ở LLD §6): tường lửa, MTU, mất gói, độ trễ, địa chỉ nguồn khi nhiều card.
- [CẦN XÁC NHẬN: bên FPGA xác nhận hạn chờ lệnh thiết bị 1 s / 5 s / 15 s chưa?]
- Đường terminal thật của `cmdline` (gõ tay, `isatty` đúng): chưa chạy.
