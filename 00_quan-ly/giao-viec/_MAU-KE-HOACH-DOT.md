# Kế hoạch đợt phiếu <dot> (mẫu)

> Quân viết file này khi chạy `/lap-phieu`, lưu ở `00_quan-ly/giao-viec/<dot>/KE-HOACH-DOT.md`. `<dot>` = `yyyymmdd-<chu-de-khong-dau>`.
> **Lập kế hoạch nên dùng model mạnh (Opus trong Claude Code); thực thi dùng Sonnet (claude) hoặc Gemini (antigravity).**

| Trường | Nội dung |
|---|---|
| Đợt | <dot> |
| Yêu cầu gốc | <trích yêu cầu của Lang, kèm mã YC trong TRANG-THAI> |
| Người lập | quan (kỹ thuật: dung) |
| Ngày lập | <dd/mm/yyyy> |
| Trạng thái đợt | chờ duyệt |
| Mục duyệt | CAN-PO-CHOT mục A, Q-<nnn> |

## Mục tiêu và phạm vi

<Làm gì; không làm gì.>

## Kiểm tra cổng

- Kiến trúc mức hệ thống (G2a): <không / có → chỉ phiếu de-xuat-kt, không có phiếu code phụ thuộc cho tới khi Lang duyệt>
- API công khai không tương thích (G2b), thêm/xóa thư viện hoặc file (G4), bảo mật (G5): <không / liệt kê>
- Nhánh: mọi phiếu làm thẳng trên `main` (QĐ-030), không merge. Push (G3): không nằm trong đợt này; chỉ Lang làm.

## Bảng phiếu

| # | Mã | Loại | Người nhận | Runner / model | Nhánh | Phụ thuộc | Chạy test | Worktree |
|---|---|---|---|---|---|---|---|---|
| 01 | GV-<dot>-01 | code | hung | claude / sonnet | main | không | không | không |
| 02 | GV-<dot>-02 | kiem-thu | van | claude / sonnet | main | GV-<dot>-01 | có | không |
| 03 | GV-<dot>-03 | review | tu | claude / opus | main | GV-<dot>-01 | không | không |

Mỗi phiếu code có đủ phiếu kiểm thử (Vân) và phiếu review (Tú). Phiếu chạm kiến trúc: không có (hoặc chỉ loại de-xuat-kt).

## Thứ tự và song song

1. <nhóm 1: phiếu ghi/commit chạy tuần tự trên `main` (không còn worktree); chỉ phiếu review chỉ đọc mới chạy song song được>
2. <nhóm 2: tuần tự (mọi phiếu chạy test một lúc một phiếu: khóa `.test-lock` của script giữ nguyên, QĐ-056)>

## Rủi ro và cách xử lý

- <...>

## Lệnh chạy (sau khi Lang duyệt)

```powershell
cd C:\Works\nemgmt
# thử trước (không ghi gì):
powershell -ExecutionPolicy Bypass -File 00_quan-ly\scripts\chay-phieu.ps1 -Phieu 00_quan-ly\giao-viec\<dot>\01-<id>-code.md -Runner claude -DryRun
# chạy thật:
powershell -ExecutionPolicy Bypass -File 00_quan-ly\scripts\chay-phieu.ps1 -Phieu 00_quan-ly\giao-viec\<dot>\01-<id>-code.md -Runner claude
```

(Quân liệt kê một lệnh cho từng phiếu theo đúng thứ tự.)

## Kết quả đợt

(Quân cập nhật khi các phiếu chạy xong: phiếu nào đạt, phiếu nào cần sửa; sau đó tổng hợp để Lang duyệt bước.)
