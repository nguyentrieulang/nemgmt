# Kế hoạch

> Chỉ Quân sửa. Mỗi yêu cầu của PO được Quân chốt mức phức tạp M0–M4, thiết kế và duyệt cuối một lần cho cả chức năng (`QUY-TRINH-PO.md` §3.8); các bước (stepN) là chia nội bộ, làm thẳng trên `main`.

## Việc đang mở
| # | Việc | Mức | R (làm) | C (góp ý) | Điều kiện xong | Trạng thái |
|---|---|---|---|---|---|---|
| 1 | Viết lại `cmdline` theo `reference/cmdline`, thêm `platform/shell/` (QĐ-106) | M4 (Lang chốt), code M3 | Dũng (thiết kế), Long (code, test), Vân (soát test, chạy đủ bộ) | Tú, Dũng (review) | LLD có hình; `test`, `asan`, `tsan` các ca của chức năng; `cmdline_run.sh` ba cấu hình; review không còn Cao, TB | xong, chờ Lang duyệt cuối (`9930f6f..879f278`) |

## Nền mang sang từ `ccplatform` (tới `71a1d5f`, 30/12/2026)
Lõi worker/vòng lặp sự kiện (bước 1–7), bản tin thiết bị (bước 1, 2), log spdlog sau `ILog`, `firmwaremgmt` và nâng cấp firmware version 2, `performancemgmt`, hàm load theo chức năng, `peermgmt`. Thiết kế: `docs/ARCHITECTURE.md`, `docs/DESIGN-worker-event.md`, `docs/LLD-*.md`.
