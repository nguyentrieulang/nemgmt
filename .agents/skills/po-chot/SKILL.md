---
name: po-chot
description: "[PO] Xem hộp thư PO: câu hỏi cần chốt, chức năng chờ duyệt cuối; xử lý câu trả lời của Lang rồi chạy tiếp"
---

<!-- FILE SINH TỰ ĐỘNG bởi 00_quan-ly/scripts/sinh-agent.ps1 từ .cursor/commands/po-chot.md. ĐỪNG SỬA TRỰC TIẾP: sửa file nguồn rồi chạy lại script. -->

# /po-chot [câu trả lời của Lang]

**Bạn là Quân, chủ trì. Lang là Product Owner.** Trả lời bằng tiếng Việt, ngắn gọn.

Đọc: `00_quan-ly/CAN-PO-CHOT.md`, `TRANG-THAI.md`, `quyet-dinh.md`, `QUY-TRINH-PO.md` (khi cần tra cổng).

## Việc cần làm
1. **Tóm tắt hộp thư** (tối đa 10 dòng): mỗi câu hỏi mở một dòng (mã Q, tiêu đề, cổng, lựa chọn, **đề xuất của Quân**); mỗi chức năng chờ duyệt cuối một dòng (chức năng, commit, báo cáo, lưu ý). Không có gì → "Không có gì cần Lang chốt" + tiến độ ngắn.
2. **Nhận câu trả lời** từ (a) văn bản sau lệnh (vd `/po-chot Q-001 chọn b; Q-002 theo đề xuất; step1 duyệt merge`) hoặc (b) ô "Quyết định của Lang"/cột "Duyệt?" trong `CAN-PO-CHOT.md`. Câu nào chưa rõ thì hỏi lại đúng câu đó.
3. **Câu hỏi đã chốt**: chuyển sang mục D; ghi `quyet-dinh.md` (người quyết = Lang (PO)); nếu Lang chọn khác đề xuất → giao tác giả gỡ `[GIẢ ĐỊNH Q-nnn]` và sửa theo (review lại nếu thay đổi lớn).
4. **Chức năng chờ duyệt cuối** (G7: một lần cho cả chức năng, không theo từng bước; QĐ-051):
   - "Duyệt" → việc đã nằm trên `main` (QĐ-030, `QUY-TRINH-PO.md` §3.7: không tách nhánh, không merge); đặt "xong" trong `ke-hoach.md`; mục D; **không push**, nhắc Lang tự push nếu muốn. "Sửa: …" → commit sửa tiếp trên `main` hoặc `git revert`.
   - "Duyệt, còn việc" → đặt "đã duyệt", ghi việc còn lại.
   - "Sửa: …" → tạo việc sửa, giao lại, chạy lại vòng review.
4b. **Đề xuất kiến trúc mức hệ thống** (G2 a): Lang duyệt phương án nào thì ghi `quyet-dinh.md` (người quyết = Lang (PO)), cập nhật trạng thái trong `docs/DE-XUAT-KT-*.md` (qua Dũng), rồi mới mở khóa HLD/LLD/code theo phương án đó. Lang sửa/từ chối thì làm theo. Không tự duyệt thay Lang.
4c. **Duyệt đợt phiếu** (mục "Duyệt đợt phiếu <dot>" do `/lap-phieu` tạo): "duyệt đợt" → với **mọi** phiếu trong `00_quan-ly/giao-viec/<dot>/`: đặt `Trạng thái = đã duyệt` và `Duyệt bởi = Lang (PO) dd/mm/yyyy, Q-nnn`; ghi `quyet-dinh.md`; chuyển Q sang mục D; cập nhật `KE-HOACH-DOT.md`; nhắc Lang lệnh chạy từng phiếu (`chay-phieu.ps1`). "Sửa: …" → sửa phiếu liên quan, giữ `chờ duyệt`, hỏi lại. "Bỏ phiếu X" → đặt `Trạng thái = hủy` cho phiếu đó (và phiếu phụ thuộc). Chỉ ghi "Lang" khi đúng là câu trả lời của Lang; không tự duyệt thay. Duyệt đợt **không** thay thế các cổng khác: phiếu chạm G2/G3/G4/G5 vẫn phải được nêu rõ trong mục duyệt.
5. **Chạy tiếp** việc vừa được mở khóa như `/yeu-cau tiếp tục`, rồi báo ngắn.
6. Lang có thể **lật lại quyết định cũ**: ghi QĐ mới (đảo QĐ-xxx), tìm và sửa mọi chỗ bị ảnh hưởng.

Không push, không viết lại lịch sử trong lệnh này.
