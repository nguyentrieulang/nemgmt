# Hướng dẫn đội ngũ AI — ccplatform

> Bộ này được dựng ngày 14/12/2026 theo cùng mô hình Product Owner với đề tài AI Box (`C:\Works\detai-box-ai`), chỉnh cho dự án phần mềm C++.

## 1. Anh dùng thế nào (Lang = Product Owner)
1. Mở `C:\Works\nemgmt` trong Cursor, chạy **Reload Window** một lần sau khi cài. Mục "Thành viên" trong Explorer sẽ hiện 8 người (extension đọc `.cursor/team.json`).
2. Gõ một câu trong khung Agent: `/yeu-cau Sửa X1 và X3 để make gốc build được server`. Quân lập kế hoạch, chia bước, giao việc, tổ chức review, tự quyết ngoài cổng, rồi báo lại.
2b. **Hết token model mạnh trong Cursor, hoặc muốn xem kế hoạch trước khi agent làm:** gõ `/lap-phieu <yêu cầu>` (tốt nhất trong Claude Code bằng Opus: `claude --model opus`). Quân + Dũng lập **đợt phiếu** (mỗi phiếu có kế hoạch riêng); anh duyệt **một lần** bằng `/po-chot Q-nnn duyệt đợt`; rồi chạy từng phiếu từ cmd (mục 6).
3. Khi rảnh: `/po-chot` để xem và trả lời câu hỏi, duyệt cuối một chức năng, một lần cho cả chức năng theo QĐ-051 ("Duyệt" / "Sửa: …"; việc đã nằm trên `main`, không còn bước merge — QĐ-030). Hoặc mở `00_quan-ly/CAN-PO-CHOT.md`.
4. Xem tiến độ: `/tien-do` hoặc `00_quan-ly/TRANG-THAI.md`.
5. Muốn hỏi nhanh một người: "Dũng ơi, …" (bấm tên trong mục "Thành viên" để điền sẵn).
6. Push lên GitHub: **anh tự làm**. Đội không bao giờ push.

Lần đầu Quân hoặc dev chạy lệnh terminal (git, wsl make), Cursor có thể hỏi duyệt; anh cho phép, hoặc thêm vào danh sách lệnh được phép nếu muốn đỡ bấm.

## 2. Cổng PO — chỉ những việc này Quân mới hỏi anh
| Cổng | Nội dung |
|---|---|
| G1 | Đổi phạm vi / yêu cầu / quyết định đã chốt |
| G2 | **Mọi thay đổi kiến trúc mức hệ thống** (kể cả tương thích ngược, kể cả nhỏ; chưa chắc thì coi như có), hoặc API/ABI công khai không tương thích |
| G3 | Push, tag, release, remote (push: anh tự làm). Commit lên `main` việc anh đã giao không còn là cổng (QĐ-030) |
| G4 | Xóa file đã theo dõi, xóa nhánh, thêm/bỏ thư viện, sửa `thirdparty/`, cài phần mềm, cờ build toàn repo |
| G5 | Quyết định nhạy cảm bảo mật |
| G6 | Bất đồng không giải được sau 2 vòng |
| G7 | Duyệt cuối một chức năng (một lần cho cả chức năng, QĐ-051) |

### Quy tắc của anh về kiến trúc mức hệ thống (14/12/2026)
"Nếu thay đổi kiến trúc dạng system thì phải đưa mình review, không được phép tự thay đổi."
- **Tính là kiến trúc mức hệ thống** khi đổi: ranh giới module/lớp và phụ thuộc giữa các module `platform/*`; mô hình luồng/đồng thời (worker/vòng lặp sự kiện, pool, luật thread); mô hình tiến trình; cơ chế transport/IPC/messaging; định dạng bản tin trên dây và giao thức; thêm/bỏ/tách thành phần hoặc thư viện; cấu trúc build (`SUBDIRS`, thành phần thư viện); quyết định thiết kế trong `docs/ARCHITECTURE.md` / `docs/DESIGN-*.md`.
- **Quy trình:** Dũng/Lan viết đề xuất `docs/DE-XUAT-KT-<chu-de>.md` (bối cảnh, phương án, khuyến nghị, ảnh hưởng, chuyển đổi) → Tú review → Quân đưa vào `CAN-PO-CHOT.md` → anh duyệt bằng `/po-chot`. Trong lúc chờ, không ai code phần đó và không ai sửa `ARCHITECTURE.md`/`DESIGN-*.md` theo hướng đó; việc khác vẫn chạy. Reviewer phải báo diff âm thầm đổi kiến trúc và chặn merge.

## 3. Đội ngũ và model
| Mã | Tên | Vai | Cursor | Claude Code (sau này) | Antigravity (sau này) |
|---|---|---|---|---|---|
| quan | Quân | Lead dự án / PM (chủ trì) | inherit | inherit | inherit |
| thao | Thảo | BA | composer-2.5 | sonnet | flash |
| dung | Dũng | Tech lead / kiến trúc sư | claude-opus-5[effort=high] | opus | pro |
| hung | Hưng | Dev lõi đồng thời | inherit | sonnet | pro |
| long | Long | Dev giao tiếp và tích hợp | inherit | sonnet | pro |
| van | Vân | QC | composer-2.5 | sonnet | flash |
| tu | Tú | Reviewer độc lập (chỉ đọc) | claude-opus-5[effort=high] | opus | pro |
| lan | Lan | Thiết kế phần mềm | inherit | sonnet | pro |

**Runner trong `team.json` vẫn là Cursor cho cả 8 người** (dành cho gọi subagent trong Cursor). Khi chạy theo đợt phiếu thì runner chọn lúc chạy (`-Runner claude|antigravity`), không phụ thuộc trường này. Lý do giữ Cursor: tín dụng Claude API của công ty đang hết. Model Opus của Dũng và Tú tính vào hạn mức Cursor Pro; nếu tốn quá, đổi `tools.cursor` của họ sang `inherit` hoặc `composer-2.5` rồi chạy `sinh-agent.ps1`.

## 4. File và thư mục
| Đường dẫn | Là gì |
|---|---|
| `AGENTS.md` | Bối cảnh repo, build/test WSL, quy ước code, git, đội ngũ (mọi công cụ tự nạp) |
| `CLAUDE.md`, `GEMINI.md` | Sinh tự động, trỏ về `AGENTS.md` và quy trình |
| `.cursor/team.json` | Danh sách thành viên, model, runner (nguồn cho extension và script) |
| `.cursor/agents/`, `.claude/agents/`, `.agents/agents/` | File agent sinh tự động — đừng sửa tay |
| `.cursor/commands/` | `/yeu-cau`, `/po-chot`, `/tien-do`, `/giao-viec`, `/lap-phieu` (nguồn duy nhất của các lệnh) |
| `.claude/commands/`, `.agents/skills/<lệnh>/SKILL.md` | Cùng các lệnh trên cho Claude Code và Antigravity — sinh tự động từ `.cursor/commands/`, đừng sửa tay |
| `.cursor/rules/00-core.mdc` | Quy tắc cứng, luôn áp dụng |
| `00_quan-ly/QUY-TRINH-PO.md` | Quy trình, thẩm quyền, cổng PO, vòng làm việc, mức phức tạp M0–M4 do Quân chốt và các quy định làm nhanh (§3.8) |
| `00_quan-ly/CAN-PO-CHOT.md` | Hộp thư của anh |
| `00_quan-ly/TRANG-THAI.md` | Hiện trạng (khoảng 40 dòng, QĐ-051) + backlog |
| `00_quan-ly/quyet-dinh.md`, `ke-hoach.md`, `phan-cong.md`, `nhat-ky.md` | Nhật ký quyết định, kế hoạch, chủ sở hữu thư mục; `nhat-ky.md` giữ làm lịch sử, đội không ghi nữa (QĐ-051: `git log` là nhật ký), script chạy phiếu cũng không ghi nữa |
| `00_quan-ly/doi-ngu/` | Prompt từng người (nguồn duy nhất) + `_chung.md` |
| `00_quan-ly/giao-viec/` | Phiếu giao việc: mẫu `_MAU.md`, `_MAU-KE-HOACH-DOT.md`; ví dụ `_vi-du/`; mỗi đợt một thư mục `<dot>/` (`KE-HOACH-DOT.md`, phiếu, `*.ketqua.md`); `log/` (log chạy phiếu, tự ghi) |
| `00_quan-ly/scripts/` | `sinh-agent.ps1`, `chay-phieu.ps1` (chạy một phiếu đã duyệt), `giao-viec.ps1` và `giao-viec-nhieu.ps1` (cũ, không dùng khi chưa có phép) |

Tài liệu kỹ thuật vẫn ở `docs/` như cũ: `YEU-CAU-*.md` (mới, Thảo), `DE-XUAT-KT-*.md` (mới, đề xuất kiến trúc hệ thống), `DESIGN-*.md`, `LLD-*-stepN.md`, `BAO-CAO-buocN-*.md`, `BAO-CAO-review-*.md`.

## 5. Sửa đội ngũ
- Sửa prompt: `00_quan-ly/doi-ngu/<mã>.md` hoặc `_chung.md`. Sửa model/runner/chỉ đọc: `.cursor/team.json`. Sau đó:
  `powershell -ExecutionPolicy Bypass -File 00_quan-ly\scripts\sinh-agent.ps1` (thêm `-DryRun` để xem trước).
- Thêm người: thêm mục vào `team.json` + file `00_quan-ly/doi-ngu/<mã>.md`, chạy lại script.

## 6. Chạy phiếu từ cmd (Claude Code hoặc Antigravity)
Luồng: `/lap-phieu` → anh duyệt đợt (`/po-chot`) → anh chạy từng phiếu bằng `chay-phieu.ps1` → Quân đọc kết quả. Script **từ chối** phiếu chưa được anh duyệt, phiếu code thiếu phiếu review/kiểm thử kèm, phiếu chạm kiến trúc hệ thống mà không phải đề xuất kiến trúc, phụ thuộc chưa xong, hoặc đang có phiếu khác chạy test. Script **không push, không merge**, và chỉ commit cục bộ trên nhánh của phiếu.

### 6.1 Chuẩn bị một lần
1. **Claude Code**: cài và đăng nhập **tài khoản cá nhân**: chạy `claude` rồi gõ `/login` (đừng dùng khóa API của công ty — đã hết tiền).
   - Biến môi trường `ANTHROPIC_API_KEY` (nếu có) **ghi đè** đăng nhập tài khoản. Script cảnh báo và mặc định **gỡ biến này khỏi tiến trình con** (không đổi máy); thêm `-GiuApiKey` nếu thật sự muốn dùng khóa.
2. **Antigravity CLI** (`agy`): chạy `agy` một lần để đăng nhập (chế độ không tương tác dùng thông tin đã lưu).
3. Mở cmd hoặc PowerShell: `cd C:\Works\nemgmt`.

### 6.2 Lập và duyệt đợt phiếu
- Trong Claude Code (Opus): `claude --model opus` rồi `/lap-phieu Sửa X1 và X3 để make gốc build được server`. (Trong Cursor: `/lap-phieu …` nếu còn token.) Quân tạo `00_quan-ly/giao-viec/<dot>/` và một mục "Duyệt đợt phiếu" trong `CAN-PO-CHOT.md`.
- Anh đọc `KE-HOACH-DOT.md` và các phiếu; trả lời `/po-chot Q-nnn duyệt đợt` (hoặc "Sửa: …", "Bỏ phiếu X"). Quân ghi `Trạng thái = đã duyệt` và "Duyệt bởi = Lang (PO) …" vào từng phiếu.
- Dùng Opus để **lập kế hoạch**, Sonnet (claude) hoặc Gemini (antigravity) để **thực thi** cho tiết kiệm.

### 6.3 Chạy một phiếu (lệnh chính xác)
Thử trước (không ghi gì, không gọi CLI; in kế hoạch và mọi lý do sẽ bị từ chối):
```powershell
powershell -ExecutionPolicy Bypass -File 00_quan-ly\scripts\chay-phieu.ps1 -Phieu 00_quan-ly\giao-viec\<dot>\01-hung-code.md -Runner claude -DryRun
```
Chạy thật bằng Claude Code (model theo "Runner / model gợi ý" của phiếu; ghi đè bằng `-Model sonnet|opus|haiku`):
```powershell
powershell -ExecutionPolicy Bypass -File 00_quan-ly\scripts\chay-phieu.ps1 -Phieu 00_quan-ly\giao-viec\<dot>\01-hung-code.md -Runner claude
```
Chạy thật bằng Antigravity (`-Model` nếu muốn đổi model; `-AgyMode auto` cho phép agy tự chạy lệnh an toàn — xem 6.5):
```powershell
powershell -ExecutionPolicy Bypass -File 00_quan-ly\scripts\chay-phieu.ps1 -Phieu 00_quan-ly\giao-viec\<dot>\01-hung-code.md -Runner antigravity -TuCommit
```
Từ 18/12/2026 (QĐ-030) mọi phiếu làm thẳng trên `main`: **không còn `-Worktree`**, các phiếu ghi/commit chạy tuần tự trong thư mục dự án (script từ chối `-Worktree` và phiếu ghi `Worktree = có`).

Tham số: `-Phieu` (file phiếu) · `-Runner claude|antigravity` · `-Model` · `-DryRun` · `-TuCommit` (script tự `git add` file được phép và commit theo "Thông điệp commit" + `Agent: <id>` nếu không vi phạm) · `-GiuApiKey` · `-TimeoutMinutes 45` · `-MaxBudgetUsd` (claude; giới hạn chi phí) · `-MaxTurns N` (mặc định không truyền: cờ `--max-turns` không có trong `claude --help` bản 2.1.347, chưa kiểm chứng) · `-AgyMode accept-edits|auto|plan`.
Mã thoát: 0 xong · 1 CLI lỗi · 2 thiếu CLI · 3 bị từ chối · 4 git/khóa test không cho chạy · 5 vi phạm phạm vi sau khi chạy.

### 6.4 Thứ tự cho một phiếu code
1. Phiếu `code` (Hưng/Long) → 2. phiếu `kiem-thu` (Vân, chạy test ở mức của việc) → 3. phiếu `review` (Tú) → Quân đặt phiếu code `xong` khi 2 và 3 đạt. Phiếu kèm theo dòng `Mức` của phiếu code (QĐ-053, `QUY-TRINH-PO.md` §3.8): M0 không cần phiếu kèm; M1 chỉ cần phiếu `review`; M2, M3, M4 cần cả `review` và `kiem-thu`. Phiếu không có dòng `Mức` (phiếu cũ) hoặc giá trị không đọc được: script coi là M3 và in một dòng cảnh báo. Phiếu sau chỉ chạy được khi phiếu nó phụ thuộc đã `đã trả kết quả` hoặc `xong`.

### 6.5 Script làm gì và để lại gì
- Nhánh: dòng `Nhánh` của phiếu phải là `main` (QĐ-030; script từ chối giá trị khác). Đang ở nhánh khác thì script chuyển về `main`; cây làm việc phải sạch (file đã theo dõi). Không tạo nhánh, không worktree. Phiếu `review` không đổi nhánh.
- Log thô: `00_quan-ly/giao-viec/log/<mã>-<giờ>.log`; kết quả (câu trả lời cuối của agent): `<phiếu>.ketqua.md`; thêm một dòng vào cuối `TRANG-THAI.md` (mục "Nhật ký chạy phiếu") (không ghi `nhat-ky.md` nữa, QĐ-051); đổi `Trạng thái` của phiếu (`đang chạy` → `đã trả kết quả` | `lỗi` | `bị chặn`).
- Sau khi chạy: so file đã đổi (kể cả commit mới) với mục "Được sửa"/"Cấm sửa" của phiếu; file ngoài phạm vi, file bị cấm cứng (`thirdparty/`, `ARCHITECTURE.md`, `DESIGN-*`, file quản lý, cấu hình đội) hoặc đổi nhánh → **bị chặn**, mã thoát 5. Commit sai mẫu `<Module>: …`/thiếu `Agent:` → cảnh báo.
- Claude: chặn bằng `--disallowedTools` các lệnh `git push/remote/rebase/reset/merge/tag/clean/commit --amend/worktree` và sửa `thirdparty`, `ARCHITECTURE.md`, `DESIGN-*`, `00_quan-ly`, cấu hình đội. Phiếu chỉ đọc chạy `--permission-mode dontAsk`.
- **Antigravity (chưa kiểm chứng trên máy này):** các cờ `-p --agent --output-format json --print-timeout --mode --model` lấy từ tài liệu Antigravity CLI. Chế độ `accept-edits` tự duyệt sửa file nhưng **vẫn hỏi trước khi chạy lệnh terminal** (git, `wsl make`) — khi chạy không tương tác lệnh đó có thể bị từ chối, nên dùng `-TuCommit` (script commit hộ) cho phiếu code, và để Vân chạy test bằng Claude, hoặc thử `-AgyMode auto` (cần tài khoản cá nhân, sandbox; `wsl` có chạy được trong sandbox không là chưa biết). Không có cơ chế `--disallowedTools` tương đương: việc chặn dựa vào kiểm phạm vi sau khi chạy và vào quy tắc trong prompt.

### 6.5a Chạy song song, khóa thư mục, và đánh dấu lại phiếu bị chặn nhầm (sửa 15/12/2026)
- **Không chạy hai phiếu song song trong cùng một thư mục làm việc** (kể cả phiếu review chỉ đọc). Mỗi thư mục làm việc có một khóa `00_quan-ly/giao-viec/log/.dir-<băm>.lock` (ghi PID, mã phiếu, giờ bắt đầu). Phiếu thứ hai chạy vào cùng thư mục sẽ bị **TỪ CHỐI** (mã thoát 4) và in phiếu đang giữ khóa. Thêm `-Cho` nếu muốn script chờ tới khi khóa được nhả (tối đa 240 phút). Khóa cũ mà tiến trình đã kết thúc (máy tắt, cửa sổ bị đóng) được tự xóa. Khóa luôn được nhả khi script kết thúc.
- **Không chạy song song phiếu ghi/commit** (QĐ-030: tất cả trên `main`, cùng một thư mục, script giữ khóa thư mục). Vẫn chỉ **một** phiếu chạy test tại một lúc (khóa `.test-lock` giữ nguyên, QĐ-056). Khi gọi `make` bằng tay thì `test`, `asan`, `tsan` chạy cùng lúc được từ khi X4 xong; người hoặc checkout thứ hai đặt `CCTEST_PORT_BASE` riêng (`AGENTS.md` §2).
- Các lần chạy cùng ghi `TRANG-THAI.md`, phiếu, ketqua trong repo chính; việc ghi này được xếp hàng bằng khóa ngắn `.write-lock` và **không** bị tính là vi phạm của lần chạy khác. Kiểm phạm vi bỏ qua mọi file dưới `00_quan-ly/giao-viec/` và chỉ bỏ qua các **dòng do script ghi** trong `TRANG-THAI.md`; nếu agent tự sửa nội dung khác trong file đó, hoặc sửa `nhat-ky.md` (script không còn ghi file này, QĐ-051), thì vẫn bị chặn. (Trước bản sửa này, một phiếu chạy song song trong cùng thư mục có thể làm phiếu chỉ đọc bị "bị chặn" nhầm.)
- **Đánh dấu lại phiếu bị chặn nhầm mà không chạy lại** (chỉ PO làm, sau khi xem `.ketqua.md` và xác nhận không có vi phạm thật):
```powershell
powershell -ExecutionPolicy Bypass -File 00_quan-ly\scripts\chay-phieu.ps1 -DanhDauLai -Phieu 00_quan-ly\giao-viec\<dot>\<phiếu>.md -TrangThai "đã trả kết quả" -LyDo "<lý do>"
```
  Cần có sẵn `<phiếu>.ketqua.md`. Lệnh đổi dòng `Trạng thái` của phiếu, ghi thêm mục "Đánh dấu lại thủ công (PO)" vào ketqua, và một dòng vào `TRANG-THAI.md`. Không chạy CLI, không đổi nhánh. Thêm `-DryRun` để xem trước. `-TrangThai` nhận: đã trả kết quả, xong, đã duyệt, lỗi, bị chặn, hủy.

### 6.6 `giao-viec.ps1` (cũ)
Chỉ dùng khi anh cho phép. Nó không có cổng "đã duyệt" của phiếu. Luồng chuẩn là `chay-phieu.ps1`.

## 7. Commit bộ này hay không
Bộ đội ngũ **chưa được commit**. Anh chọn:
- Commit vào repo (đội ngũ đi theo code; lưu ý remote là GitHub nên prompt và quy trình sẽ lên GitHub khi anh push), hoặc
- Thêm vào `.git/info/exclude` (chỉ máy này, không đổi file `.gitignore` của repo):
  `00_quan-ly/`, `.cursor/`, `.claude/`, `.agents/`, `AGENTS.md`, `CLAUDE.md`, `GEMINI.md`.
Đội commit thẳng trên `main` (QĐ-030); bộ này chưa commit thì các file của bộ vẫn nằm ngoài git (an toàn).
