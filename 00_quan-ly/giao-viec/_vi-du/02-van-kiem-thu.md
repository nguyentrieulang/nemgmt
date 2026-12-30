# VÍ DỤ minh họa — GV-vi-du-02 (không có hiệu lực, không được chạy)

> Phiếu mẫu đã điền để xem định dạng. "Duyệt bởi" để trống nên `chay-phieu.ps1` sẽ từ chối chạy thật; dùng `-DryRun` để xem script đọc phiếu thế nào.

| Trường | Nội dung |
|---|---|
| Mã | GV-vi-du-02 |
| Đợt | vi-du |
| Loại phiếu | kiem-thu |
| Mức | M2 — ví dụ: hành vi mới trong một module, không có yếu tố rủi ro |
| Người giao | quan |
| Người nhận | van (Vân) |
| Runner / model gợi ý | claude / sonnet |
| Trạng thái | nháp |
| Duyệt bởi | |
| Nhánh | main |
| Tách từ | main |
| Worktree | không |
| Chạy test (WSL) | có |
| Chạm kiến trúc hệ thống | không |
| Cổng PO chạm | không |
| Phụ thuộc phiếu | GV-vi-du-01 |
| Phiếu review kèm | không |
| Phiếu test kèm | không |
| Thông điệp commit | Example: add missing null check |
| Hạn | không |


## Mục tiêu

(Ví dụ) Chạy `make test` trên `main` (sau khi phiếu code đã commit) và viết báo cáo ngắn.

## Được sửa

- `docs/BAO-CAO-vi-du.md`

## Cấm sửa

- `thirdparty/`, `docs/ARCHITECTURE.md`, `docs/DESIGN-*`, mã nguồn (`platform/`, `tests/`, `server/`...)

## Kế hoạch từng bước

1. Chạy test — Xong khi: có kết quả pass/fail.
2. Viết `docs/BAO-CAO-vi-du.md` — Xong khi: có bảng kết quả.

## Lệnh build/test và tiêu chí nghiệm thu

```text
wsl -e bash -lc "cd {WSL_DIR} && make -C tests test"
```

- [ ] Toàn bộ test đạt

