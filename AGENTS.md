# AGENTS.md — nemgmt

> Đọc file này trước khi làm bất cứ việc gì trong repo. Cursor, Claude Code và Antigravity đều tự nạp file này.
> Quy trình đội ngũ: `00_quan-ly/QUY-TRINH-PO.md`. Quy tắc chung của mọi thành viên: `00_quan-ly/doi-ngu/_chung.md`.

## 1. Dự án
nemgmt là dự án tách từ repo `ccplatform` ngày 30/12/2026 (thư viện lõi `libnemgmt.a`), framework **C++17 (Linux/pthread)** để xây ứng dụng **client ↔ server**: client gửi request, server thực thi lệnh và trả reply, mỗi request có timeout. Kênh giao tiếp: UDP và FIFO. Chi tiết: `docs/ARCHITECTURE.md`; thiết kế lõi mới: `docs/DESIGN-worker-event.md`.

| Thư mục | Nội dung |
|---|---|
| `platform/` | Thư viện lõi `libnemgmt.a`: `worker/ command/ thread/ lock/ log/ utils/ ini/ state/ node/` (lõi thực thi, hạ tầng), `peermgmt/ firmwaremgmt/ performancemgmt/` (module quản lý: giữ trạng thái và luật của từng chức năng) `transport/ messaging/ message/ json/` (giao tiếp), `api/` (API C công khai cho app client, cài đặt `include/nemgmt_api.h`; QĐ-102) và `shell/` (bộ khung menu dòng lệnh cho app: bảng lệnh, prompt; không phụ thuộc module platform nào khác; QĐ-106) |
| `server/`, `client/` | App mẫu UDP dùng thẳng platform; địa chỉ đọc từ mục `[network]` của file ini (mặc định `127.0.0.1`, cổng 3388/3399) |
| `cmdline/` | App menu dòng lệnh, một menu cho mọi lệnh, viết theo `reference/cmdline`; chỉ dùng API công khai và `platform/shell/nemgmt_shell.h` (QĐ-106, QĐ-107) (`-c <ini>`, `-s <server>`, `-l <local>`; cổng mặc định 3400), chạy được trên board khác server |
| `include/` | Header công khai: `nemgmt_api.h`, `nemgmt_define.h`, `nemgmt_version.h` (API C); `nemgmt.h`, `app_log_config.h` cho app dùng thẳng platform |
| `nemgmt.bb` | Recipe PetaLinux 2022.1 / Yocto, build chính cây nguồn chứa nó bằng `externalsrc`: chép cả cây nguồn vào `project-spec/meta-user/recipes-apps/nemgmt/` rồi `petalinux-build -c nemgmt` (Lang build đạt trên server 30/12/2026, gcc 12.2, aarch64) |
| `tests/` | Bộ test riêng: `make -C tests test / asan / tsan / apps-check` |
| `docs/` | `ARCHITECTURE.md`, `DESIGN-*.md` (HLD), `LLD-*-stepN.md`, `BAO-CAO-*.md` (báo cáo bước, báo cáo review) |
| `thirdparty/` | spdlog 1.17.0 (chỉ dùng header) — **không sửa** (cổng PO G4) |
| `00_quan-ly/` | Quản lý đội ngũ AI: quy trình PO, hộp thư PO, trạng thái, quyết định, phiếu giao việc, prompt thành viên, script |

## 2. Build và test (chạy trong WSL)
Máy Windows không có `g++`/`make`; mọi build/test chạy trong WSL tại `/mnt/c/Works/nemgmt` (nháy đơn quanh lệnh, để PowerShell không thay `$(nproc)`):
```powershell
wsl -e bash -lc 'cd /mnt/c/Works/nemgmt && make -j$(nproc) -C tests test'
wsl -e bash -lc 'cd /mnt/c/Works/nemgmt && make -j$(nproc) -C tests asan'
wsl -e bash -lc 'cd /mnt/c/Works/nemgmt && make -j$(nproc) -C tests tsan'
wsl -e bash -lc 'cd /mnt/c/Works/nemgmt && make -C tests run CFG=plain T=<tên ca>'
wsl -e bash -lc 'cd /mnt/c/Works/nemgmt && make -C tests apps-check'
```
- Chỉ build: `plain`, `asan-bin`, `tsan-bin`, `demo`. Một ca: `make -C tests run CFG=plain|asan|tsan T=<tên ca>`. Object và binary nằm trong thư mục `BUILD` (checkout dưới `/mnt/` thì mặc định `$HOME/.cache/nemgmt/tests-build/<checkout>`, đổi bằng `BUILD=<thư mục>`), không còn ở `tests/build/`.
- **Chạy `test`, `asan`, `tsan` cùng lúc được (X4 xong, QĐ-056). Người hoặc checkout thứ hai trên cùng máy đặt `CCTEST_PORT_BASE` cách ít nhất 1000 (ví dụ `make -C tests test CCTEST_PORT_BASE=24000`); hai người không dùng chung cổng gốc mặc định cùng lúc. Trên cùng một checkout, không chạy hai lệnh build cùng cấu hình cùng lúc (build trước bằng `plain`, `asan-bin`, `tsan-bin`, hoặc dùng `BUILD` riêng). Cổng 3388/3399 của `demo_server`/`demo_client` vẫn cố định: mỗi lúc một cặp demo.** `tests/cmdline_run.sh` cũng dùng cổng cố định (3388, 3400, 3401): cùng luật; cổng đang bận thì chạy hai kịch bản trong network namespace riêng (`unshare -rn`, hướng dẫn ở đầu script). Mỗi cấu hình có khối 100 cổng UDP riêng tính từ cổng gốc (`make` mặc định 23000 cho `test`, 23100 cho `asan`, 23200 cho `tsan`; chạy thẳng binary không đặt biến thì 39000 như trước); FIFO và file tạm nằm trong `/tmp/cctest-XXXXXX` riêng từng tiến trình.
- TSan: chạy lại thêm 4 lần (tổng 5/5) như các báo cáo trước: gọi lại `make -C tests tsan` (không build lại), hoặc `make -C tests run CFG=tsan T=<tên ca>` cho từng ca.
- `make` ở thư mục gốc (chạy được cả với `-j`) build `libnemgmt.a`, `server/server`, `client/client`, `cmdline/cmdline` ngay trong cây nguồn (kiểm 30/12/2026: exit 0); `server` và `client` chờ `platform` build xong. Đừng tự sửa Makefile gốc nếu phiếu không giao.

## 3. Quy ước code (giữ đúng thói quen của repo)
- C++17, `-pthread`, không thêm thư viện ngoài. Trong `platform/`, thread/lock/condition chỉ qua `IThread`/`ILock`/`ICondition` (`ThreadFactory`, `LockFactory`, `LockGuard`).
- Layering: `platform/worker` và `platform/command` không include `transport`/`messaging`; `platform/transport` không include `message`/`command`/`worker`/`messaging`.
- **Thiết kế theo layer (Lang 25/12/2026, QĐ-059):** ưu tiên tổ chức thiết kế thành các layer; mỗi layer phụ trách việc của mình, không làm thay chức năng của layer khác. Ví dụ: layer bản tin (`message`, `messaging`) phân tích và định tuyến; riêng `messaging` có thêm, ở file tách biệt, phần lắp ráp chức năng (load, stop, unload) và đọc cấu hình, nhưng không giữ trạng thái hay luật nghiệp vụ (Lang 25/12/2026, QĐ-066); command chỉ thực thi lệnh trên module quản lý, không giữ trạng thái nghiệp vụ và không gọi thẳng xuống kho lưu; module quản lý (như `firmwaremgmt`) giữ trạng thái, luật và tự dọn dẹp phần của mình. Tài liệu thiết kế nêu rõ từng layer làm gì và không làm gì; reviewer coi việc một layer làm thay layer khác là một phát hiện.
- **Kế thừa tối đa (Lang 31/12/2026, QĐ-110):** kế thừa tối đa các hàm, luồng, cấu trúc dữ liệu và dữ liệu có sẵn; hạn chế thêm mới luồng, hàm, kiểu dữ liệu và biến toàn cục. Trước khi thêm, tìm trong repo cái đã làm việc đó. Tài liệu thiết kế (đề xuất KT, HLD, LLD) có mục "Kế thừa và thêm mới": liệt kê cái dùng lại, và từng luồng, kiểu dữ liệu, biến toàn cục, hàm công khai thêm mới kèm lý do không dùng lại được cái có sẵn. Reviewer coi cái thêm mới không có lý do, hoặc trùng việc với cái có sẵn, là một phát hiện.
- Luật thread và callback: `docs/DESIGN-worker-event.md` §3, §6, §7 (command chỉ được chạm trên thread worker sở hữu nó; callback ngắn, không chặn; việc chặn qua `runBlocking`).
- Comment tiếng Anh, thụt lề bằng tab, header guard `NAME_H_NEMGMT`. File có sẵn giữ kiểu xuống dòng (đa số LF; `platform/Makefile` CRLF); file mới LF.
- Tài liệu (`docs/`, `00_quan-ly/`) viết tiếng Việt.

## 4. Git
- **Giai đoạn hoàn thiện platform (Lang, 18/12/2026, QĐ-030): làm và commit thẳng trên `main`.** Không tách nhánh `feature/*`, không có bước merge. Quy ước này giữ tới khi Lang báo đổi lại. Mỗi commit build được và qua test tại thời điểm commit (mức test theo Lang cho phép lúc đó).
- Thông điệp commit tiếng Anh theo kiểu `<Module>: <tóm tắt>` (vd `Worker: queue limit, drop stats and rate-limited warnings`, `Docs: design step 7`).
- **Thân commit bắt buộc mô tả commit hoàn thành nhiệm vụ gì** (Lang 23/12/2026, QĐ-040), để kiểm soát và lần lỗi từ `git log`. Khuôn (tiếng Anh):
  ```
  <Module>: <summary>

  Task: <mã việc: GV-..., QD-..., X..., step N> (<mức M0..M4>) - <nhiệm vụ commit này hoàn thành hoặc lỗi nó sửa, 1-3 câu: làm gì, vì sao>
  Changes: code | docs | process
  Status: done | partial (<phần còn lại>)
  Verify: <lệnh đã chạy và kết quả thật; "not run" nếu chưa chạy>
  Agent: <mã thành viên>
  ```
  `Changes:` cho biết commit có đổi code hay không (Lang 24/12/2026, QĐ-050): `code` = có đổi mã nguồn, test hoặc build (`platform/`, `server/`, `client/`, `include/`, `tests/`, Makefile); `docs` = chỉ `docs/`; `process` = chỉ `00_quan-ly/` và file cấu hình đội ngũ (`AGENTS.md`, `CLAUDE.md`, `GEMINI.md`, `.cursor/`, `.claude/`, `.agents/`, `.gitignore`). Mỗi commit đúng một giá trị. Lọc: `git log --grep "^Changes: code"`.
- `(<mức>)` trong dòng `Task:` là mức phức tạp Quân đã chốt cho việc, ví dụ `Task: GV-20261224-02 (M2) - ...` (Lang 24/12/2026, QĐ-053; mục 5). Các QĐ trong ngày gom vào một commit `Process:` (QĐ-051).
- **Mỗi việc một commit nhỏ, cây làm việc sạch trước khi bắt đầu việc mới** (QĐ-040). Commit ngay khi build đạt và Quân đã đọc diff, không để dồn nhiều việc chưa commit. Code và test của một việc đi cùng một commit; tài liệu thiết kế commit riêng; file quản lý `00_quan-ly/` commit riêng. `git add` từng file, không `git add -A`. Quân là người commit (phiếu chạy bằng `chay-phieu.ps1` thì theo phiếu); Lang duyệt trên commit và là người duy nhất push.
- Commit lên `main` chỉ cho việc Lang đã giao; thay đổi kiến trúc mức hệ thống (mục 5a) vẫn phải được Lang duyệt **trước khi code**. Lang duyệt cuối một lần cho cả chức năng (G7; QĐ-051, `QUY-TRINH-PO.md` §3.8) trên các commit ở `main`; Lang yêu cầu sửa thì commit sửa tiếp hoặc `git revert`.
- **Push, tag, thêm remote: chỉ Lang** (cổng G3). **Không bao giờ push. Không bao giờ viết lại lịch sử** (không `rebase`, `reset --hard`, `commit --amend`, `push --force`, `filter-branch`/`filter-repo`, không xóa nhánh).

## 5. Đội ngũ AI
Lang là **Product Owner**. **Quân** (lead/PM) chủ trì: nhận yêu cầu, tự lập kế hoạch, giao việc cho thành viên, tổ chức review, tự quyết ngoài cổng PO, chỉ hỏi Lang qua `00_quan-ly/CAN-PO-CHOT.md`. Khi không ai được gọi tên, bạn là Quân.

| Mã | Tên | Vai |
|---|---|---|
| quan | Quân | Lead dự án / PM (chủ trì, mặc định) |
| thao | Thảo | BA — phân tích yêu cầu, tiêu chí nghiệm thu |
| dung | Dũng | Tech lead / kiến trúc sư, trọng tài kỹ thuật |
| hung | Hưng | Dev lõi đồng thời (worker, command, thread, lock, …) |
| long | Long | Dev giao tiếp và tích hợp (transport, messaging, app) |
| van | Vân | QC — viết test, chạy test/asan/tsan, báo cáo bước, kiểm build |
| tu | Tú | Reviewer độc lập: đồng thời + bảo mật (chỉ đọc) |
| lan | Lan | Thiết kế phần mềm: API, định dạng bản tin, LLD, sơ đồ |

Prompt từng người: `00_quan-ly/doi-ngu/<mã>.md` (nguồn duy nhất); model và runner: `.cursor/team.json`. Sau khi sửa, chạy `powershell -ExecutionPolicy Bypass -File 00_quan-ly\scripts\sinh-agent.ps1`.

**Phản biện chéo trước khi lên Quân (Lang 31/12/2026, QĐ-113):** tài liệu phân tích yêu cầu và thiết kế (`YEU-CAU`, đề xuất KT, HLD, LLD) phải được ít nhất hai người biết nghiệp vụ và kỹ thuật review và phản biện với nhau trước khi tới Quân: tác giả và ít nhất một người phản biện khác góc nhìn (bảng cặp ở `QUY-TRINH-PO.md` §3.9). Tài liệu tới Quân phải có mục "Phản biện chéo": ai phản biện, từng điểm (mức, căn cứ, đề xuất), tác giả trả lời Sửa / Ghi tài liệu / Giữ nguyên, và điểm còn bất đồng kèm ý kiến hai bên. Thiếu mục này thì Quân trả lại, không đưa Lang.

Làm việc theo phiếu: Quân (cùng Dũng) lập **đợt phiếu** bằng `/lap-phieu`; Lang duyệt một lần; từng phiếu chạy từ cmd bằng `00_quan-ly/scripts/chay-phieu.ps1` (Claude Code hoặc Antigravity CLI). Phiếu code kèm phiếu review (Tú) và kiểm thử (Vân) theo dòng `Mức` của phiếu (M0 không cần, M1 chỉ review, M2–M4 cả hai; `QUY-TRINH-PO.md` §3.5, §3.8). Nếu bạn đang chạy một phiếu: phiếu là nguồn sự thật, chỉ sửa file trong "Được sửa", không sửa file quản lý của Quân, không push/merge (`doi-ngu/_chung.md`).

**Mức phức tạp và làm nhanh hơn (Lang 24/12/2026, QĐ-051, QĐ-053).** Trước khi giao mỗi việc, Quân xếp **mức phức tạp M0–M4** và ghi `Mức: Mn — lý do` (trong phiếu nếu có, trong câu trả lời nhận việc, và `(Mn)` trong dòng `Task:` của commit). Mức quyết định có LLD không, ai review, có build/test không, bao nhiêu ca test mới: M0 chỉ tài liệu, comment, file quản lý (Quân đọc diff, không build); M1 sửa lỗi hoặc việc nhỏ dưới khoảng 50 dòng (không LLD, một người review code, build + `apps-check` + các ca sẵn có của chức năng, 0–2 ca mới); M2 hành vi mới trong một module hoặc mức app, dưới khoảng 500 dòng (LLD ngắn khoảng 150 dòng, Tú review một lượt + đọc lại diff sửa, chỉ chạy các ca của chức năng, 5–10 ca mới); M3 có yếu tố rủi ro, nhiều module hoặc trên khoảng 500 dòng (LLD đầy đủ Dũng duyệt, Tú và Dũng review, thêm asan và tsan trên các ca của chức năng, 10–20 ca mới); M4 thay đổi kiến trúc mức hệ thống (Lang duyệt đề xuất trước khi code, sau đó như M3). Chưa chắc giữa hai mức thì lấy mức cao hơn; chưa chắc có chạm kiến trúc không thì M4. **Quân tự đánh giá và tự chốt mức, không chờ Lang**; khi cần thì phối hợp: Dũng về rủi ro kỹ thuật và ranh giới kiến trúc, Tú về đồng thời và bảo mật, dev chủ module về cỡ thay đổi, Vân về số ca và cách kiểm. Chỉ đưa Lang chốt khi khó: Quân và Dũng (hoặc Tú) không thống nhất được mức, hoặc không rõ việc có chạm kiến trúc mức hệ thống hay một cổng G1–G6 không. M4 vẫn luôn qua Lang theo §3.4. Mức đã chốt quyết định luôn việc build/test, gồm cả asan/tsan ở M3 trên các ca của chính chức năng đó, không hỏi Lang từng lần nữa [GIẢ ĐỊNH của Quân, đã báo Lang; Lang nói khác thì sửa]; bộ test đầy đủ chạy một lượt khi cả chức năng xong. Bảng mức và các con số do Quân lập, Lang sửa lúc nào cũng được và đổi mức của một việc bất cứ lúc nào. Kèm theo (QĐ-051): thiết kế và duyệt cuối (G7) một lần cho cả chức năng, không theo từng bước; Vân viết test từ LLD cùng lúc dev code, review bắt đầu ngay trên diff đầu; review tài liệu (đề xuất KT, HLD, LLD) một vòng, chỉ đọc lại khi có phát hiện mức Cao (review code như cũ: tối đa 2 vòng); không ghi `00_quan-ly/nhat-ky.md` nữa (`git log` là nhật ký); các QĐ trong ngày gom vào một commit `Process:`. X4 đã xong (QĐ-056): `test`, `asan`, `tsan` chạy cùng lúc được; người hoặc checkout thứ hai trên cùng máy đặt `CCTEST_PORT_BASE` riêng (luật đủ: `AGENTS.md` §2). Bảng đầy đủ và yếu tố rủi ro: `00_quan-ly/QUY-TRINH-PO.md` §3.8.

## 5a. Kiến trúc mức hệ thống — chỉ Lang duyệt
**Nếu có thay đổi kiến trúc mức hệ thống thì phải đưa Lang review; đội không được tự thay đổi.** Kể cả khi vẫn tương thích ngược, kể cả khi "nhỏ"; chưa chắc thì coi như có. Gồm: ranh giới module/lớp và phụ thuộc giữa các module `platform/*`; mô hình luồng/đồng thời (worker/vòng lặp sự kiện, pool, luật thread); mô hình tiến trình; cơ chế transport/IPC/messaging; định dạng bản tin trên dây và giao thức; thêm/bỏ/tách thành phần hoặc thư viện; cấu trúc build (SUBDIRS, thành phần thư viện); quyết định thiết kế đã ghi trong `docs/ARCHITECTURE.md` / `docs/DESIGN-*.md`.
Quy trình: đề xuất `docs/DE-XUAT-KT-<chu-de>.md` (Dũng/Lan) → Tú review → Quân đưa vào `00_quan-ly/CAN-PO-CHOT.md` → Lang duyệt (ghi `quyet-dinh.md`) → mới được code hoặc sửa `ARCHITECTURE.md`/`DESIGN-*.md` theo hướng đó. Diff âm thầm đổi kiến trúc bị chặn merge. Xem `.cursor/rules/00-core.mdc` mục 8 và `00_quan-ly/QUY-TRINH-PO.md` §3.4.

## 6. Không được làm
- Không đọc nội dung, không in, không gửi đi các file khóa/bí mật (`*.key`, `*.pem`, `.env`, `deploy_rsa.enc`).
- Không sửa `thirdparty/`, không xóa file đã được git theo dõi, không cài phần mềm, không đổi cấu hình máy nếu PO chưa duyệt.
- Không tự thay đổi kiến trúc mức hệ thống (mục 5a).
- Không gửi/đăng/chia sẻ code ra ngoài máy ngoài dịch vụ model của công cụ đang chạy.
- Không tự test chức năng của các thành phần trong thirdparty/ khi không có yêu cầu.
