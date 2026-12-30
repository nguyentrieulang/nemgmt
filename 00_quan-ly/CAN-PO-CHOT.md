# Cần PO chốt — hộp thư của Lang

> Chỉ Quân sửa file này (trừ ô "Quyết định của Lang" và cột "Duyệt?" do Lang điền). Quy trình: `00_quan-ly/QUY-TRINH-PO.md`. Gõ `/po-chot` để Quân tóm tắt và xử lý câu trả lời.

**Cập nhật:** 30/12/2026 — dự án tách từ `ccplatform` (QĐ-101); hộp thư bắt đầu lại, câu hỏi đánh số từ Q-101.
**Tóm tắt:** 1 mục duyệt mới (Q-101, đề xuất API và `cmdline`) · 1 câu hỏi mang sang (Q-006 của `ccplatform`, chờ thông tin FPGA) · 0 chức năng chờ duyệt · 1 việc Lang tự làm.

---

## A. Câu hỏi chờ Lang chốt
*(Chỉ các điểm thuộc cổng G1–G7. Việc không bị chặn vẫn chạy tiếp.)*

### Q-101 — Duyệt đề xuất kiến trúc: `platform/api`, `include/`, `cmdline/` (G2 a, G5) — 30/12/2026
- **Yêu cầu của Lang:** làm cho nemgmt ba phần theo mẫu trong `reference/`: `platform/api` (API thư viện export cho client), `cmdline/` ở gốc (chương trình menu dòng lệnh), `include/` ở gốc (header công khai); `cmdline` chạy trên board khác `server`, cần cấu hình ip, port của server.
- **Đề xuất:** `docs/DE-XUAT-KT-api-cmdline.md` (Dũng; 630 dòng, 5 hình). Trang đọc: `docs/web/DE-XUAT-KT-api-cmdline.html`.
- **Review:** Tú, ba lượt (F1–F27; hai mức Cao F1, F2 đã đóng; không còn phát hiện Cao hay TB chưa xử lý; kết luận ở §9 của đề xuất). Tú chỉ đọc code, chưa chạy thử.
- **Khuyến nghị (phương án A):** API C mỏng, bất đồng bộ, kết quả qua callback (`NEMGMT_API_*`); header công khai `include/nemgmt_api.h`, `nemgmt_define.h`, `nemgmt_version.h`; `cmdline` chỉ dùng API công khai; thêm 2 command phía client; mục ini `[network]` dùng chung cho `server`, `client`, `cmdline`; `server` lọc gói theo IP nguồn. Không thêm thread, không đổi bản tin trên dây.
- **Cỡ việc ước lượng:** khoảng 3050 dòng kể cả test, khoảng 44 ca test; sau khi duyệt làm như M3 (LLD đầy đủ, Tú và Dũng review, asan và tsan).
- **Lang cần biết trước khi duyệt:** 13 trong 15 lệnh thiết bị chưa có command phía client; `server` chưa nối phần cứng nên 4 lệnh đọc trả lỗi khi demo; `client` và `server` hiện ghi cứng `127.0.0.1`, nên việc này sửa cả `server`; lọc IP không phải là xác thực.
- **Sáu câu hỏi** (bảng đủ ở §8 của đề xuất; đội khuyến nghị (a) ở cả sáu):
  1. Kiểu API: (a) C + callback như mẫu; (b) C++.
  2. Tên hàm: (a) `NEMGMT_API_setGpio`; (b) `nemgmt_set_gpio`.
  3. Lệnh đợt đầu: (a) đủ, gồm 13 lệnh thiết bị chưa có command phía client; (b) chỉ các lệnh đã có command.
  4. `client/`: (a) giữ cách viết, thêm đọc `[network]`; (b) không đụng tới; (c) viết lại trên API.
  5. Bản PetaLinux: (a) `nemgmt-cmdline` là gói riêng, header ở gói `-dev`; (b) gộp vào gói `nemgmt`; (c) không cài.
  6. **(G5)** Mở cổng ra mạng: (a) chấp nhận bốn rủi ro còn lại (§6.3), kèm năm biện pháp bắt buộc; (b) như (a) nhưng danh sách IP chỉ cảnh báo; (c) làm xác thực xong mới mở. Khuyến nghị (a) với hai điều kiện: hai board ở trên mạng điều khiển tách riêng (mạng chung thì khuyến nghị (c)); phải có xác thực trước khi nối phần cứng thật hoặc dùng kho firmware thật.
- **Bốn rủi ro còn lại ở câu 6:** (1) máy cùng mạng giả được IP thì RESET, SET_GPIO được ngay bằng một gói và phát lại được gói cũ; (2) ai bắt được gói thì đọc được hết, kể cả ảnh firmware; (3) firmware không xác thực nguồn gốc; (4) máy cùng mạng làm nghẽn được server, làm giả được notify và trạng thái online.
- **[CẦN XÁC NHẬN]:** hai board nằm trên mạng riêng hay mạng chung với máy khác? IP cố định hay cấp động? Bên FPGA đã xác nhận hạn chờ 1 s, 5 s, 15 s của lệnh thiết bị chưa?
- **Trong lúc chờ:** không ai code phần này, không sửa `ARCHITECTURE.md`/`DESIGN-*.md` theo hướng này.
- **Quyết định của Lang:**

### Q-006 (mang sang từ `ccplatform`) — Kênh xuống FPGA chở gì (G2 a)
- Điểm (1) chặn LLD bước 3a của chức năng bản tin thiết bị. Lang 28/12/2026: chưa có thông tin phía FPGA.
- Nội dung đầy đủ của câu hỏi: `00_quan-ly/CAN-PO-CHOT.md` của repo `ccplatform`.
- **Quyết định của Lang:**

---

## B. Chức năng chờ duyệt cuối (G7)
| # | Chức năng | Commit trên `main` | Báo cáo | Kiểm thử, review | Điểm cần lưu ý | Duyệt? |
|---|---|---|---|---|---|---|

---

## C. Việc cần Lang tự làm
- Thêm remote và push repo mới (cổng G3): đội không làm.

---

## D. Đã chốt (mới nhất ở trên)
