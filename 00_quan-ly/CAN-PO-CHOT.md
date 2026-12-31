# Cần PO chốt — hộp thư của Lang

> Chỉ Quân sửa file này (trừ ô "Quyết định của Lang" và cột "Duyệt?" do Lang điền). Quy trình: `00_quan-ly/QUY-TRINH-PO.md`. Gõ `/po-chot` để Quân tóm tắt và xử lý câu trả lời.

**Cập nhật:** 30/12/2026 — dự án tách từ `ccplatform` (QĐ-101); hộp thư bắt đầu lại, câu hỏi đánh số từ Q-101.
**Tóm tắt (31/12/2026):** 2 câu hỏi: Q-102 (client thu thập performance) và Q-006 mang sang (chờ thông tin FPGA) · 0 chức năng chờ duyệt · 4 việc Lang tự làm (mục C).

---

## A. Câu hỏi chờ Lang chốt
*(Chỉ các điểm thuộc cổng G1–G7. Việc không bị chặn vẫn chạy tiếp.)*

### Q-102 — Client thu thập performance: chọn phương án (G1; G2 a nếu chọn c hoặc d)
- Đề xuất: `docs/DE-XUAT-KT-client-perf.md` (Dũng viết, Tú review đạt, không có phát hiện mức Cao). Áp dụng rule QĐ-110.
- Hiện trạng: client đã hỏi server lấy counter theo ba đường (app `client` mỗi 60 s chỉ in log; `NEMGMT_API_getPerformance` hỏi một lần; `cmdline` mục 19). Chưa có: lấy nhiều mẫu theo chu kỳ qua API hay `cmdline`, giữ lịch sử ở client, danh sách counter tổng quát.
- **(1) Thu thập tới mức nào?** (a) giữ nguyên · **(b) `cmdline` mục 19 lấy N mẫu theo chu kỳ bằng API có sẵn, thư viện không đổi, khoảng 35 dòng, M1 (đề xuất)** · (c) thêm hàm API hỏi định kỳ cho app ngoài, khoảng 150 dòng, M3, G2 a · (d) như (c), thư viện giữ N mẫu gần nhất, G2 a.
- **(2) Đặt ở đâu trong menu?** **Ngay mục 19; script đưa lệnh qua pipe dùng mục 19 phải thêm một dòng số mẫu (đề xuất)** · mục menu riêng, số của Quit đổi.
- **(3) API trả danh sách counter tổng quát ngay?** **Chưa, thêm trường khi có counter thứ tư (đề xuất)** · có, nếu Lang đã có danh sách counter sắp thêm.
- [CẦN XÁC NHẬN: Lang có sắp có app riêng, ngoài `cmdline`, cần theo dõi performance liên tục không? Có thì nên chọn (c).]
- **Quyết định của Lang:**

### Q-006 (mang sang từ `ccplatform`) — Kênh xuống FPGA chở gì (G2 a)
- Điểm (1) chặn LLD bước 3a của chức năng bản tin thiết bị. Lang 28/12/2026: chưa có thông tin phía FPGA.
- Nội dung đầy đủ của câu hỏi: `00_quan-ly/CAN-PO-CHOT.md` của repo `ccplatform`.
- **Quyết định của Lang:**

---

## B. Chức năng chờ duyệt cuối (G7)
| # | Chức năng | Commit trên `main` | Báo cáo | Kiểm thử, review | Điểm cần lưu ý | Duyệt? |
|---|---|---|---|---|---|---|
| | (không có) | | | | | |

---

## C. Việc cần Lang tự làm
- Thêm remote và push repo mới (cổng G3): đội không làm.
- Build lại trên server: chép cây nguồn rồi `petalinux-build -c nemgmt -x cleansstate` và `petalinux-build -c nemgmt`; thêm `IMAGE_INSTALL:append = " nemgmt-cmdline"` nếu muốn app menu trong image. Báo lại nếu còn cảnh báo `buildpaths`.
- Chạy thử trên hai board: `server.ini` với `[network] local_ip`, `allowed_clients`; board kia `nemgmt-cmdline -c /etc/nemgmt/cmdline.ini` với `local_ip`, `server_ip`.
- Hạn chờ lệnh thiết bị phía FPGA (1 s thường, 5 s ghi flash và đọc GPIO, 15 s reset): xác nhận hoặc cho số đúng.

---

## D. Đã chốt (mới nhất ở trên)

### G7 — `platform/shell` và `cmdline` một menu: **Duyệt**, 31/12/2026 → QĐ-108
- Lang: "duyệt chức năng shell và cmdline". Commit `9930f6f..879f278` trên `main`; báo cáo `docs/BAO-CAO-buoc-shell-cmdline.md`, thiết kế `docs/LLD-shell-cmdline.md` 1.1.
- Còn mở sau khi duyệt: Ctrl-C trên terminal thật, bitbake và hai board (mục C); menu 26 dòng trên terminal 24 dòng (D1, giữ nguyên); header shell chưa cài qua `nemgmt.bb`.

### G7 — Chức năng API thư viện và `cmdline`: **Duyệt**, 31/12/2026 → QĐ-105
- Lang: "duyệt chức năng API và cmdline". Commit `53bf953..ce817c9` trên `main`; báo cáo `docs/BAO-CAO-buoc-api-cmdline.md`, thiết kế `docs/LLD-api-cmdline.md` 1.2.
- Còn mở sau khi duyệt: bitbake với recipe mới và chạy trên hai board thật (mục C); xác thực trước khi nối phần cứng thật hoặc kho firmware thật (QĐ-102); backlog X38, X39, X40.

### Q-101 — Đề xuất `platform/api`, `include/`, `cmdline/` (G2 a, G5): **Duyệt**, 30/12/2026 → QĐ-102
- Lang: "duyệt, chọn khuyến nghị cả sáu câu, mạng riêng, IP cố định". Đề xuất: `docs/DE-XUAT-KT-api-cmdline.md` (§10).
- Còn mở: hạn chờ lệnh thiết bị phía FPGA (chưa trả lời).
