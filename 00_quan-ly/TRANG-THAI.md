# Trạng thái — bảng ngắn của Quân

> Chỉ Quân cập nhật. Chi tiết: `ke-hoach.md` (việc), `quyet-dinh.md` (quyết định), `CAN-PO-CHOT.md` (cần Lang). Quy trình: `QUY-TRINH-PO.md`.
> File này chỉ giữ **hiện trạng**, khoảng 40 dòng. Lịch sử: `git log`.

**Cập nhật:** 31/12/2026. Dự án tách từ `ccplatform` tại `71a1d5f` (QĐ-101): repo git mới, đã bỏ MQTT/oneM2M/REST. Chưa có remote.

## Đang chạy
| # | Việc | Người | Trạng thái |
|---|---|---|---|
| 1 | Khung kênh server xuống FPGA (bước 3a, QĐ-115, M4 làm như M3) | Lan viết LLD; Thảo, Dũng, Tú phản biện chéo; rồi Long code, Vân test | LLD đang viết. Từng lệnh cụ thể và bước 3b chờ bàn với đội FPGA |
| | (việc đã xong gần đây) | | Performance: API trả danh sách counter, `cmdline` mục 19 in seq, tuổi, chu kỳ (`fbc2768`, QĐ-112, M3, Tú và Dũng review đạt); phản biện chéo yêu cầu và thiết kế (QĐ-113). Client thu thập performance: Lang chốt giữ nguyên một bản tin, server trả lượt mới nhất (QĐ-111), không code thêm. Rule kế thừa tối đa: QĐ-110. Việc gần nhất: `platform/shell` và `cmdline` một menu (`9930f6f..879f278`), **Lang duyệt cuối 31/12/2026 (QĐ-108)**, sau đó menu hai cột theo yêu cầu của Lang (`63efb42`, QĐ-109, M1); trước đó API và `cmdline` (QĐ-105). Chưa kiểm: Ctrl-C trên terminal thật, bitbake với recipe mới, hai board thật |

## Cần Lang
- **Q-104** (G5, không chặn khung): hai rủi ro phải chốt trước khi bật `enabled = true` với phần cứng thật. Bàn với đội FPGA từng lệnh: mục C.
- `petalinux-build -c nemgmt` với recipe mới (gói `nemgmt-cmdline`), chạy thử trên hai board, hạn chờ lệnh thiết bị phía FPGA (1 s / 5 s / 15 s): mục C.
- Thêm remote và push: Lang tự làm.

## Bước tiếp theo của Quân
1. Chờ yêu cầu mới của Lang, hoặc kết quả `petalinux-build` và chạy thử hai board (có lỗi thì mở việc sửa).
2. Trước khi nối phần cứng thật hoặc kho firmware thật: xác thực (điều kiện của QĐ-102), chưa có việc nào mở.

## Backlog mang sang từ `ccplatform` (chưa xử lý)
| # | Vấn đề | Ghi chú / cổng có thể chạm | Chủ đề xuất |
|---|---|---|---|
| X3 | `apps-check` chỉ kiểm cú pháp `server`, `client`, không link | | Vân, Long |
| X5 | `platform/Makefile` gom `$(OBJ_DIR)/*.o`: object của file đã xóa còn nằm lại trong thư viện | Nên xóa thư viện và gom theo danh sách object | Long, Vân |
| X17 | `platform/node/node_management.cpp`: `it_next` chưa khởi tạo, `erase` không `delete` node, `stop()` dùng `mThread` sau khi thread tự `delete`. Code chết: không ai gọi `start()` | Sửa hoặc bỏ module; bỏ thì chạm G4/G2 | Hưng |
| X18 | `ILog.h` dùng ba lần `printf` nên log các thread xen nhau | Thấp | Hưng |
| X19 | Hết bộ nhớ kéo dài khi `mFired` chưa có capacity: vòng lặp worker quay 100% CPU | `mFired.reserve(k)` trong constructor `Worker`; thêm backoff thì chạm G2 (a) | Hưng, Vân, Dũng |
| X20 | Thread monitor `WorkerManagement::monitorRun`/`collectStats` cấp phát không có `try`: hết bộ nhớ thì `std::terminate` | Cần Dũng xem có chạm mô hình thread monitor không | Hưng, Vân |
| X21 | `client` in `running 0.0.0` khi chưa nhận được version của server; nên in "unknown" | Thấp, mức app | Long |
| X22 | Mỗi vòng truyền firmware khoảng 5–6 ms, cao hơn ước lượng; chưa tìm nguyên nhân | Cần đo trước khi sửa | Long, Vân |
| X25 | Chưa có ca test cho `onException` xin khởi động lại trước `fail()` khi ảnh đã áp dụng | | Vân |
| X26 | `platform/transport/FifoEndpoint.cpp` cấp phát trên thread nhận trước khi vào router; `bad_alloc` ở đó vẫn `std::terminate` | Thấp; `catch` phải xóa `mPending` như nhánh khung hỏng | Long |
| X27 | `Reset()` của `MessageRouter` không đặt lại bộ giới hạn log exception | Thấp, tùy chọn | Long |
| X28 | `SamplePeriodicRequestCommand`: `sendRequest` ném khi timer chưa đặt thì command dừng âm thầm | Thấp (command mẫu) | Hưng |
| X30 | `app-run`: ca cổng bận không chứng minh `Stop`/`Reset` được gọi ở đường thoát sớm | | Vân |
| X32 | Hàm load: thiếu ca cho nhánh đăng ký bản tin hỏng, nhánh hết bộ nhớ; `server` bỏ `stopFirmware()` không ca nào đỏ | | Vân |
| X34 | `server` demo: không in chế độ `[fwdemo]`; `keep_old` hết bộ nhớ lúc tạo kho thì exception ra `main` | Thấp, chỉ demo | Long |
| X35 | Client nâng cấp firmware không có hạn tổng cho giai đoạn truyền | Thêm trước khi có app chạy không người trông hoặc mở cổng ra ngoài `127.0.0.1` | Long |
| X36 | Sửa nhỏ: comment khóa kho, chữ in khi Ctrl+C lúc vừa thành công, ghi chú `server.ini` | Thấp; ghi chú `server.ini` phải xong trước khi dùng kho thật | Long |
| X38 | Test tiêm lỗi cho `init` hỏng ở bước 3 (D9) và `teardown` không dừng được (L4) của `platform/api`; ca cho Ctrl-C lần hai và cho "sau Ctrl-C không dùng dòng còn trong bộ đệm" của `cmdline`; dòng nhắc firmware hết hạn chờ ở bước APPLY | Hiện chỉ kiểm bằng đọc code (A3, B1, B5, V2) | Vân, Long |
| X39 | Makefile của `server`, `client`, `cmdline` không phụ thuộc `lib/libnemgmt.a`: sửa `platform` rồi `make` thì app không link lại | Thấp (S6) | Long |
| X40 | API công khai: tên bước firmware, hàm hỏi "lệnh có thể đã chạy", ví dụ chờ kết quả đồng bộ | Thêm sau vẫn tương thích ngược (S7) | Lan, Long |
| X41 | Log INFO mỗi request firmware phía server chưa giới hạn tần suất | Thấp (L10); xem lại trước khi dùng kho thật | Long |
| X42 | Độ phủ test `platform/api`: vài ca không ép được đường `dropEvents`/`onDrop`, thread của callback firmware/notify, `has_* = 0`; ca 61 assert lỏng khi máy chậm | Thấp (V4–V7) | Vân |
| X37 | Test còn thiếu: giá trị chuẩn CRC-32; `app-run` ngắt `client --fw` phải thoát 130 | Thấp | Vân |

Các điểm "Giữ nguyên" cần nhớ khi động tới bảo mật: F17 (reply không kiểm tra nguồn), F18 (RxThread dừng khi `poll()` lỗi khác EINTR), F19 (`Context&` lưu lại bị dangling) — đổi cách xử lý có thể chạm G5.

## Nhật ký chạy phiếu (tự động, chay-phieu.ps1)
(Mỗi dòng do script ghi sau mỗi lần chạy một phiếu; Quân đọc rồi cập nhật bảng "Đang chạy".)
