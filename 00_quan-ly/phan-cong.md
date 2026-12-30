# Phân công — chủ sở hữu thư mục (ccplatform)

> Chỉ Quân sửa. "Chủ" = người được sửa theo phiếu; người khác muốn sửa thì báo Quân. Vai chỉ đọc (Tú) không sửa file nào.

| Thư mục / file | Chủ | Góp ý / duyệt |
|---|---|---|
| `platform/worker`, `command`, `thread`, `lock`, `timer`, `utils`, `log`, `ini`, `state`, `node` | Hưng | Dũng, Tú |
| Ngoại lệ (việc 13, Dũng xác nhận 24/12/2026): `platform/command/FwUpdateCommand.*`, `FwUpdateTypes.h`, `IFwImageSource.h` (command phía client của nâng cấp firmware) | Long | Dũng, Tú |
| `platform/transport`, `messaging`, `message`, `json` | Long | Dũng, Tú |
| `include/`, `platform/include/` (header công khai — đổi không tương thích là G2) | Long (Hưng với phần lõi) | Dũng |
| `server/`, `m2m/`, `client/` (app) | Long | Vân |
| `Makefile`, `platform/Makefile`, Makefile các module (build) — riêng `Makefile.inc` (cờ toàn repo) là G4; đổi `SUBDIRS`/cách gom thư viện là kiến trúc mức hệ thống (G2 a) | dev của module | Dũng, Vân |
| `tests/` (test, `tests/Makefile`) | Vân | Dũng |
| `docs/ARCHITECTURE.md`, `docs/DESIGN-*.md` (đổi kiến trúc mức hệ thống chỉ sau khi Lang duyệt) | Dũng | Lan |
| `docs/DE-XUAT-KT-*.md` (đề xuất kiến trúc hệ thống) | Dũng (hoặc Lan, Dũng soát) | Tú review, Lang duyệt |
| `docs/LLD-*-stepN.md` | Lan | Dũng, dev liên quan |
| `docs/YEU-CAU-*.md` | Thảo | Quân, Dũng |
| `docs/BAO-CAO-buocN-*.md` | Vân | Quân |
| `docs/BAO-CAO-review-*.md` | Quân (gộp ý kiến hội đồng) | Tú, Dũng, Vân |
| `00_quan-ly/` (`nhat-ky.md` giữ làm lịch sử, không ghi nữa, QĐ-051; `doi-ngu/` và `scripts/` chỉ sửa khi Lang yêu cầu) | Quân | — |
| `thirdparty/` | **không ai** (G4) | — |
