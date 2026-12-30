# Cần PO chốt — hộp thư của Lang

> Chỉ Quân sửa file này (trừ ô "Quyết định của Lang" và cột "Duyệt?" do Lang điền). Quy trình: `00_quan-ly/QUY-TRINH-PO.md`. Gõ `/po-chot` để Quân tóm tắt và xử lý câu trả lời.

**Cập nhật:** 30/12/2026 — dự án tách từ `ccplatform` (QĐ-101); hộp thư bắt đầu lại, câu hỏi đánh số từ Q-101.
**Tóm tắt:** 1 câu hỏi mang sang (Q-006 của `ccplatform`, chờ thông tin FPGA) · 0 chức năng chờ duyệt · 1 việc Lang tự làm.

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

---

## C. Việc cần Lang tự làm
- Thêm remote và push repo mới (cổng G3): đội không làm.

---

## D. Đã chốt (mới nhất ở trên)

### Q-101 — Đề xuất `platform/api`, `include/`, `cmdline/` (G2 a, G5): **Duyệt**, 30/12/2026 → QĐ-102
- Lang: "duyệt, chọn khuyến nghị cả sáu câu, mạng riêng, IP cố định". Đề xuất: `docs/DE-XUAT-KT-api-cmdline.md` (§10).
- Còn mở: hạn chờ lệnh thiết bị phía FPGA (chưa trả lời).
