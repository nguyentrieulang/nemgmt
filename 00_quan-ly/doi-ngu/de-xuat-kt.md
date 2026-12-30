# Đề xuất kiến trúc hệ thống — khuôn

<!-- Copy file này thành docs/DE-XUAT-KT-<chu-de>.md (tên không dấu, không khoảng trắng).
     Người viết: Dũng (hoặc Lan, Dũng soát). Bắt buộc khi một thay đổi là "thay đổi kiến trúc mức hệ thống"
     hoặc khi chưa chắc nó có phải hay không. Xem 00_quan-ly/QUY-TRINH-PO.md §3.4. -->

# Đề xuất kiến trúc hệ thống: <chủ đề>

| | |
|---|---|
| Mã | KT-yyyymmdd-nn |
| Người viết | Dũng / Lan |
| Ngày | dd/mm/yyyy |
| Liên quan | yêu cầu của PO, bước stepN, nhánh |
| Trạng thái | nháp / đã qua Tú review / chờ Lang / đã duyệt (QĐ-xxx) / bị từ chối / cần sửa |

## 1. Bối cảnh
Vì sao cần thay đổi; yêu cầu nào dẫn tới nó; hiện trạng trong code và trong \`docs/ARCHITECTURE.md\`, \`docs/DESIGN-*.md\` (§).

Hình (bắt buộc, quy định `QUY-TRINH-PO.md` §3.6): mermaid trong file này, nhãn tiếng Việt.

1. Hình hiện trạng (ai đang ôm việc gì).
2. Hình đích (các lớp hoặc thành phần).
   Vẽ theo layer và ghi mỗi layer làm gì, không làm gì: mỗi layer phụ trách việc của mình, không làm thay chức năng của layer khác (Lang 25/12/2026, QĐ-059).
3. Một sequence của luồng chính.

Đặt mỗi hình ngay trên đoạn chữ giải thích hình đó. Thiếu hình thì chưa đưa review.

## 2. Vì sao đây là thay đổi kiến trúc mức hệ thống
Đánh dấu các mục áp dụng (xem định nghĩa ở \`00_quan-ly/QUY-TRINH-PO.md\` §3.4):
- [ ] Ranh giới module/lớp hoặc phụ thuộc giữa các module \`platform/*\` (layering)
- [ ] Mô hình luồng/đồng thời (worker/vòng lặp sự kiện, pool, luật thread)
- [ ] Mô hình tiến trình
- [ ] Cơ chế transport/IPC/messaging
- [ ] Định dạng bản tin trên dây và giao thức
- [ ] Thêm/bỏ/tách thành phần hoặc thư viện
- [ ] Cấu trúc build (SUBDIRS, thành phần \`libccplatform.a\`)
- [ ] Quyết định thiết kế đã ghi trong \`docs/ARCHITECTURE.md\` / \`docs/DESIGN-*.md\`
- [ ] Chưa chắc — coi như có

## 3. Các phương án
| Phương án | Mô tả | Ưu | Nhược / rủi ro |
|---|---|---|---|
| (a) Giữ nguyên | | | |
| (b) … | | | |
| (c) … | | | |

## 4. Khuyến nghị
Phương án …, vì …

## 5. Ảnh hưởng
Module/file, API công khai, tương thích ngược, tài liệu kiến trúc cần cập nhật (\`ARCHITECTURE.md\` §, \`DESIGN-*.md\` §), test, build, hiệu năng, bảo mật.

## 6. Kế hoạch chuyển đổi
Các bước stepN, thứ tự, nhánh, cách giữ hệ thống chạy được giữa các bước, cách quay lui.

## 7. Review của Tú
(Tú chỉ đọc, trả báo cáo; Quân chép vào đây.) Kết luận: Đồng ý / Đồng ý có điều kiện / Không đồng ý — kèm phát hiện.

## 8. Quyết định của Lang (PO)
_(Lang điền, hoặc Quân ghi lại từ  \`/po-chot\`: Duyệt phương án … / Sửa: … / Từ chối) — ghi ở \`00_quan-ly/quyet-dinh.md\` QĐ-xxx._
