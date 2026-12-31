# Cần PO chốt — hộp thư của Lang

> Chỉ Quân sửa file này (trừ ô "Quyết định của Lang" và cột "Duyệt?" do Lang điền). Quy trình: `00_quan-ly/QUY-TRINH-PO.md`. Gõ `/po-chot` để Quân tóm tắt và xử lý câu trả lời.

**Cập nhật:** 30/12/2026 — dự án tách từ `ccplatform` (QĐ-101); hộp thư bắt đầu lại, câu hỏi đánh số từ Q-101.
**Tóm tắt (31/12/2026):** 1 câu hỏi mang sang (Q-006 của `ccplatform`, chờ thông tin FPGA) · 1 chức năng chờ duyệt · 4 việc Lang tự làm (mục C).

---

## A. Câu hỏi chờ Lang chốt
*(Chỉ các điểm thuộc cổng G1–G7. Việc không bị chặn vẫn chạy tiếp.)*

### Q-006 (mang sang từ `ccplatform`) — Kênh xuống FPGA chở gì (G2 a)
- Điểm (1) chặn LLD bước 3a của chức năng bản tin thiết bị. Lang 28/12/2026: chưa có thông tin phía FPGA.
- Nội dung đầy đủ của câu hỏi: `00_quan-ly/CAN-PO-CHOT.md` của repo `ccplatform`.
- **Quyết định của Lang:**

---

## B. Chức năng chờ duyệt cuối (G7)
| # | Chức năng | Commit trên `main` | Báo cáo | Kiểm thử, review | Điểm cần lưu ý | Duyệt? |
|---|---|---|---|---|---|---|
| 1 | Module `platform/shell` (bộ khung menu theo `reference/shell`) và `cmdline` viết lại theo `reference/cmdline`, một menu 21 lệnh và `Quit` (QĐ-106, QĐ-107) | `9930f6f..879f278` (code: `abd9cd8` `d42aac5` `25394f5`) | `docs/BAO-CAO-buoc-shell-cmdline.md`; thiết kế `docs/LLD-shell-cmdline.md` 1.1 (§7: phát hiện review và cách xử lý); `docs/ARCHITECTURE.md` §4.12 | Vân: `test` 396 passed, 0 failed; asan và tsan (5 lượt) trên 29 ca `api_*` và 10 ca `shell_*` đạt; `apps-check` và `make` gốc exit 0; `cmdline_run.sh` 17/17 và `app_run.sh` 12/12 ở ba cấu hình (tsan 5 lượt). Review code: Tú và Dũng đều đạt, không có phát hiện Cao hay TB | (1) Mọi số menu đã đổi, phím `0` không còn: script đưa lệnh qua pipe theo số cũ sẽ chạy sai lệnh. (2) Menu 26 dòng in lại sau mỗi lệnh: trên terminal 24 dòng kết quả bị đẩy khỏi màn hình (D1; sửa thì khác reference). (3) `abd9cd8` đứng riêng không build được `cmdline` (Quân lỡ gộp việc đổi tên file); từ `d42aac5` build bình thường. (4) Chưa kiểm: Ctrl-C trên terminal thật, bitbake, hai board; asan/tsan chỉ chạy trên các ca của chức năng. (5) Header shell chưa cài qua `nemgmt.bb`: app ngoài repo chưa dùng lại được | chờ Lang |

---

## C. Việc cần Lang tự làm
- Thêm remote và push repo mới (cổng G3): đội không làm.
- Build lại trên server: chép cây nguồn rồi `petalinux-build -c nemgmt -x cleansstate` và `petalinux-build -c nemgmt`; thêm `IMAGE_INSTALL:append = " nemgmt-cmdline"` nếu muốn app menu trong image. Báo lại nếu còn cảnh báo `buildpaths`.
- Chạy thử trên hai board: `server.ini` với `[network] local_ip`, `allowed_clients`; board kia `nemgmt-cmdline -c /etc/nemgmt/cmdline.ini` với `local_ip`, `server_ip`.
- Hạn chờ lệnh thiết bị phía FPGA (1 s thường, 5 s ghi flash và đọc GPIO, 15 s reset): xác nhận hoặc cho số đúng.

---

## D. Đã chốt (mới nhất ở trên)

### G7 — Chức năng API thư viện và `cmdline`: **Duyệt**, 31/12/2026 → QĐ-105
- Lang: "duyệt chức năng API và cmdline". Commit `53bf953..ce817c9` trên `main`; báo cáo `docs/BAO-CAO-buoc-api-cmdline.md`, thiết kế `docs/LLD-api-cmdline.md` 1.2.
- Còn mở sau khi duyệt: bitbake với recipe mới và chạy trên hai board thật (mục C); xác thực trước khi nối phần cứng thật hoặc kho firmware thật (QĐ-102); backlog X38, X39, X40.

### Q-101 — Đề xuất `platform/api`, `include/`, `cmdline/` (G2 a, G5): **Duyệt**, 30/12/2026 → QĐ-102
- Lang: "duyệt, chọn khuyến nghị cả sáu câu, mạng riêng, IP cố định". Đề xuất: `docs/DE-XUAT-KT-api-cmdline.md` (§10).
- Còn mở: hạn chờ lệnh thiết bị phía FPGA (chưa trả lời).
