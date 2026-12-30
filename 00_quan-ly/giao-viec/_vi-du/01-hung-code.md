# VÍ DỤ minh họa — GV-vi-du-01 (không có hiệu lực, không được chạy)

> Phiếu mẫu đã điền để xem định dạng. "Duyệt bởi" để trống nên `chay-phieu.ps1` sẽ từ chối chạy thật; dùng `-DryRun` để xem script đọc phiếu thế nào.

| Trường | Nội dung |
|---|---|
| Mã | GV-vi-du-01 |
| Đợt | vi-du |
| Loại phiếu | code |
| Mức | M2 — ví dụ: hành vi mới trong một module, không có yếu tố rủi ro |
| Người giao | quan |
| Người nhận | hung (Hưng) |
| Runner / model gợi ý | claude / sonnet |
| Trạng thái | nháp |
| Duyệt bởi | |
| Nhánh | main |
| Tách từ | main |
| Worktree | không |
| Chạy test (WSL) | không |
| Chạm kiến trúc hệ thống | không |
| Cổng PO chạm | không |
| Phụ thuộc phiếu | không |
| Phiếu review kèm | GV-vi-du-03 |
| Phiếu test kèm | GV-vi-du-02 |
| Thông điệp commit | Example: add missing null check |
| Hạn | không |


## Mục tiêu

(Ví dụ) Thêm kiểm tra tham số rỗng cho một hàm tiện ích. Không đổi API công khai.

## Bối cảnh (tóm tắt để không cần lịch sử chat)

- Dự án ccplatform, C++17; xem AGENTS.md.
- Đây chỉ là ví dụ định dạng.

## File đầu vào (đọc trước khi làm)

- `platform/example/util.cpp` — nơi sửa (ví dụ)

## Được sửa

- `platform/example/util.cpp`
- `tests/example_test.cpp`

## Cấm sửa

- `thirdparty/`, `docs/ARCHITECTURE.md`, `docs/DESIGN-*`

## Kế hoạch từng bước

1. Đọc hàm cần sửa — Xong khi: tóm tắt được hành vi hiện tại.
2. Thêm kiểm tra tham số — Xong khi: tham số rỗng trả lỗi, không crash.
3. Thêm test — Xong khi: test mới có trong `tests/example_test.cpp`.
4. Commit theo mẫu — Xong khi: `git log -1` đúng mẫu.

## Lệnh build/test và tiêu chí nghiệm thu

```text
wsl -e bash -lc "cd {WSL_DIR} && make -C tests test"
```

- [ ] Test chạy xong, không test lỗi

## Báo cáo

Theo `00_quan-ly/doi-ngu/_chung.md`.

