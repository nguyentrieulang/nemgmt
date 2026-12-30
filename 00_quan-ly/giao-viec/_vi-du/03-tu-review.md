# VÍ DỤ minh họa — GV-vi-du-03 (không có hiệu lực, không được chạy)

> Phiếu mẫu đã điền để xem định dạng. "Duyệt bởi" để trống nên `chay-phieu.ps1` sẽ từ chối chạy thật; dùng `-DryRun` để xem script đọc phiếu thế nào.

| Trường | Nội dung |
|---|---|
| Mã | GV-vi-du-03 |
| Đợt | vi-du |
| Loại phiếu | review |
| Mức | M2 — ví dụ: hành vi mới trong một module, không có yếu tố rủi ro |
| Người giao | quan |
| Người nhận | tu (Tú) |
| Runner / model gợi ý | claude / opus |
| Trạng thái | nháp |
| Duyệt bởi | |
| Nhánh | main |
| Tách từ | main |
| Worktree | không |
| Chạy test (WSL) | không |
| Chạm kiến trúc hệ thống | không |
| Cổng PO chạm | không |
| Phụ thuộc phiếu | GV-vi-du-01 |
| Phiếu review kèm | không |
| Phiếu test kèm | không |
| Thông điệp commit | Example: add missing null check |
| Hạn | không |


## Mục tiêu

(Ví dụ) Review các commit của phiếu code trên `main`; chỉ đọc.

## Được sửa

(không — chỉ đọc)

## Cấm sửa

- Mọi file.

## Kế hoạch từng bước

1. `git diff main..feature/vi-du-step1` — Xong khi: đã đọc hết thay đổi.
2. Đối chiếu tiêu chí của phiếu code — Xong khi: có danh sách phát hiện theo mức cao/trung/thấp.

## Lệnh build/test và tiêu chí nghiệm thu

Không chạy lệnh ghi. Báo cáo theo `_chung.md` kèm kết luận Đạt/Chưa đạt.

