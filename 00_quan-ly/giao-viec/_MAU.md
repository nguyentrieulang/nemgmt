# Phiếu giao việc (mẫu tự đủ)

> **Cách dùng (Quân):** sao chép file này vào `00_quan-ly/giao-viec/<dot>/NN-<id>-<loại>.md` (tên không dấu, không khoảng trắng), điền mọi chỗ `<...>`. Phiếu phải **tự đủ**: người nhận (một agent mới, chưa từng đọc cuộc chat) chỉ cần phiếu + AGENTS.md + prompt của mình là làm được.
> Các dòng trong bảng đầu do **script đọc** (`chay-phieu.ps1`): giữ nguyên tên trường, mỗi trường một dòng, giá trị không chứa ký tự `|`. Hai mục `## Được sửa` và `## Cấm sửa` cũng do script đọc: mỗi file/thư mục là một gạch đầu dòng, đặt trong dấu huyền ngược.
> Quy tắc bắt buộc: **phiếu loại `code` kèm phiếu `review` (Tú) và phiếu `kiem-thu` (Vân) theo dòng `Mức`** (QĐ-053: M0 không cần phiếu kèm, M1 chỉ cần `review`, M2–M4 cần cả hai; thiếu dòng `Mức` thì script coi là M3); phiếu code chỉ "xong" khi cả hai đạt. Phiếu **chạm kiến trúc mức hệ thống** (QUY-TRINH-PO §3.4) chỉ được là loại `de-xuat-kt` (viết `docs/DE-XUAT-KT-<chu-de>.md`, không code); nghi ngờ thì coi là có.
> Vòng đời `Trạng thái`: `nháp` → `chờ duyệt` (Quân đã gom vào CAN-PO-CHOT mục A) → `đã duyệt` (Lang duyệt đợt; Quân điền "Duyệt bởi") → `đang chạy` → `đã trả kết quả` | `lỗi` | `bị chặn` (vi phạm phạm vi) → `xong` (Quân ghi khi review + kiểm thử đạt). **Script từ chối chạy nếu chưa `đã duyệt` và chưa có "Lang" ở "Duyệt bởi".**

| Trường | Nội dung |
|---|---|
| Mã | GV-<dot>-<nn> |
| Đợt | <dot> |
| Loại phiếu | code |
| Mức | M<0..4> — <lý do> |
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
| Phiếu review kèm | GV-<dot>-<nn+1> |
| Phiếu test kèm | GV-<dot>-<nn+2> |
| Thông điệp commit | <Module>: <tóm tắt tiếng Anh, thì hiện tại> |
| Hạn | không |

Giải thích trường: `Loại phiếu` = code | kiem-thu | review | de-xuat-kt | tai-lieu. `Mức` = mức phức tạp M0–M4 Quân chốt cho việc, kèm lý do (Lang 24/12/2026, QĐ-053; bảng ở `QUY-TRINH-PO.md` §3.8): quyết định có LLD không, ai review, build/test tới đâu, bao nhiêu ca test mới; người nhận làm đúng mức đó, thấy mức sai thì báo Quân; script đọc trường này (lấy `M` và chữ số đầu) để biết phiếu code cần phiếu kèm nào và để nhắc runner làm đúng mức; thiếu hoặc không đọc được thì coi là M3 và in cảnh báo. `Phiếu review kèm`/`Phiếu test kèm` = mã phiếu, hoặc `không` khi mức không đòi. `Runner / model gợi ý` = claude / (opus|sonnet|haiku) hoặc antigravity / (để trống, dùng model của agent); Quân **lập kế hoạch bằng model mạnh (Opus)**, còn **thực thi nên dùng Sonnet (claude) hoặc Gemini (antigravity)**; phiếu khó mới ghi opus. `Nhánh` = luôn `main` (Lang 18/12/2026, QĐ-030: làm thẳng trên `main`, không tách nhánh, không merge; script từ chối giá trị khác). `Worktree` = luôn `không` (không còn dùng; các phiếu chạy tuần tự trong thư mục dự án). `Chạy test (WSL)` = có nếu phiếu chạy `make test|asan|tsan` (script giữ khóa `.test-lock`: mỗi lúc một phiếu như vậy chạy, QĐ-056). `Cổng PO chạm` = không, hoặc liệt kê G1–G7 đã được Lang duyệt trong đợt này (ghi Q-nnn). `Phụ thuộc phiếu` = các Mã phải ở trạng thái `đã trả kết quả`/`xong` trước khi chạy. Phiếu kiem-thu chạy trên `main` sau khi phiếu code đã commit; phiếu review đọc dải commit của phiếu code trên `main` (ghi rõ trong phiếu, vd `git diff <commit trước>..HEAD`).

## Mục tiêu

<Một đoạn: làm gì, để đạt điều gì. Ghi rõ "không nằm trong phạm vi" nếu dễ hiểu nhầm.>

## Bối cảnh (tóm tắt để không cần lịch sử chat)

- Dự án: ccplatform, C++17; đọc AGENTS.md và prompt của bạn (`.claude/agents/<id>.md` hoặc `.agents/agents/<id>.md`).
- Yêu cầu gốc của Lang (trích): <...>
- Quyết định đã chốt liên quan (QĐ-nnn): <...>
- Trạng thái hiện tại của mã/tài liệu liên quan: <vài dòng, kèm đường dẫn>
- Giả định: <...>

## File đầu vào (đọc trước khi làm)

- `<đường dẫn>` — <vì sao cần đọc>

## Được sửa

- `<file hoặc thư mục/ hoặc mẫu*>`

## Cấm sửa

- `thirdparty/`, `docs/ARCHITECTURE.md`, `docs/DESIGN-*` (luôn cấm) và: `<các đường dẫn khác không được đụng>`

## Kế hoạch từng bước

> Kế hoạch do Quân lập cùng Dũng (kỹ thuật). Làm đúng thứ tự; mỗi bước có "Xong khi".

1. <Bước 1> — Xong khi: <kiểm tra được>
2. <Bước 2> — Xong khi: <...>
3. <Bước n> — Xong khi: <...>

## Lệnh build/test và tiêu chí nghiệm thu

Thư mục làm việc trong WSL là `{WSL_DIR}` (script thay đúng đường dẫn).

```text
wsl -e bash -lc 'cd {WSL_DIR} && make -j$(nproc) -C tests test'
```

Tiêu chí nghiệm thu (đo được, tích khi đạt):

- [ ] <Ví dụ: `make -C tests test` chạy xong, 0 test lỗi>
- [ ] <Ví dụ: không cảnh báo mới ở `make apps-check`>
- [ ] <Ví dụ: file ngoài mục "Được sửa" không đổi>

Chạy `test`, `asan`, `tsan` cùng lúc được (X4 xong, QĐ-056; luật đủ ở `AGENTS.md` §2); phiếu chạy bằng `chay-phieu.ps1` vẫn mỗi lúc một phiếu chạy test (khóa `.test-lock`). Lệnh để trong nháy đơn (PowerShell không thay `$(nproc)`). Một ca: `make -C tests run CFG=plain|asan|tsan T=<tên ca>`; chỉ build: `plain`, `asan-bin`, `tsan-bin`, `demo`.

## Git

- Nhánh: `main` (không tạo nhánh, không đổi nhánh). Commit cục bộ theo mẫu: `<Module>: <tóm tắt>` và dòng cuối `Agent: <id>` (nhóm commit nhỏ, đúng bước). Thân commit bắt buộc có `Task:` (mã việc và nhiệm vụ commit hoàn thành), `Changes:` (code | docs | process), `Status:`, `Verify:` theo khuôn `AGENTS.md` §4 (Lang 23/12/2026, QĐ-040).
- Tuyệt đối không `push`, `merge`, `rebase`, `reset`, `commit --amend`, xóa nhánh, đổi remote. Không có bước merge (QĐ-030); push chỉ Lang làm.

## Dừng và báo ngay khi

- Cần đổi kiến trúc mức hệ thống, API công khai không tương thích, thêm/xóa thư viện, đụng thirdparty, hoặc quyết định bảo mật (G2/G4/G5).
- Tiêu chí nghiệm thu không đạt sau 2 lần sửa.
- Phát hiện việc ngoài phạm vi: ghi vào báo cáo, **không tự làm**.

## Phiếu đi kèm (chỉ phiếu code)

- Review: `<Mã phiếu review>` (Tú) — Kiểm thử: `<Mã phiếu kiem-thu>` (Vân). Phiếu code chỉ "xong" khi cả hai đạt (không còn phát hiện mức cao/trung chưa xử lý; kiểm thử ở mức của việc đạt, `QUY-TRINH-PO.md` §3.8).

## Báo cáo (trả lời cuối của bạn được script lưu thành `<phiếu>.ketqua.md`)

Dùng định dạng báo cáo trong `00_quan-ly/doi-ngu/_chung.md`, tiếng Việt, gồm: (1) Việc đã làm theo từng bước; (2) File đã đổi (đường dẫn); (3) Lệnh đã chạy và kết quả (dán đoạn cuối); (4) Tiêu chí nghiệm thu: đạt/không; (5) Commit đã tạo (băm + dòng đầu); (6) Vấn đề, giả định, việc ngoài phạm vi phát hiện; (7) Đề xuất bước kế tiếp.

## Ghi chú của Quân sau khi nhận kết quả

(Quân điền: đạt/chưa, phiếu sửa tiếp, link tới review/kiểm thử.)
