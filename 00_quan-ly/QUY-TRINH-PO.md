# Quy trình làm việc theo mô hình Product Owner (PO) — nemgmt

> Áp dụng từ 14/12/2026. Quy tắc cứng ở `.cursor/rules/00-core.mdc` và `AGENTS.md` §4, §6 (không push, không viết lại lịch sử, không sửa `thirdparty/`, không đọc file khóa, **không tự thay đổi kiến trúc mức hệ thống**) **luôn thắng file này**.

> **Giai đoạn hoàn thiện platform (Lang, 18/12/2026, QĐ-030): làm và commit thẳng trên `main`, không tách nhánh `feature/*`, không có bước merge.** Chi tiết ở §3.7; chỗ nào trong file này còn nói "nhánh" hoặc "merge" thì đọc theo §3.7.

## 1. Vai trò
| Ai | Vai | Làm gì |
|---|---|---|
| **Lang** | **Product Owner (PO)** | Nêu mục tiêu (một câu cũng được), chốt các việc ở "cổng PO" (mục 3), duyệt cuối một lần cho cả chức năng (G7, §3.8). **Không giao việc từng người, không chép prompt.** |
| **Quân** | **Lead dự án / PM, chủ trì** (được ủy quyền) | Biến yêu cầu thành kế hoạch và backlog, chọn người, giao việc, tổ chức review chéo, tích hợp, quản lý nhánh, chốt mọi việc ngoài cổng PO và ghi lý do, gom câu hỏi cho PO. |
| Dũng | Tech lead / kiến trúc sư, **trọng tài kỹ thuật** | Giữ HLD (`docs/DESIGN-*.md`, `ARCHITECTURE.md`), duyệt LLD, review thiết kế trong code, phân xử tranh chấp kỹ thuật. |
| Thảo | BA | Biến yêu cầu thành phạm vi, user story, tiêu chí nghiệm thu đo được. |
| Lan | Thiết kế phần mềm | Viết LLD theo mức của việc (§3.8), một lần cho cả chức năng: API, định dạng bản tin, sơ đồ, kế hoạch test. |
| Hưng | Dev lõi đồng thời | Code `platform/worker command thread lock timer utils log ini state node`. |
| Long | Dev giao tiếp và tích hợp | Code `platform/transport messaging message json`, `include/` và các app. |
| Vân | QC | Viết test, chạy test/asan/tsan/apps-check trong WSL, viết báo cáo bước, kiểm build (gộp vai DevOps/release). |
| Tú | Reviewer độc lập (chỉ đọc) | Review đồng thời, vòng đời, bảo mật, dữ liệu mạng không tin cậy. |

Thành viên báo cáo cho **Quân**, không hỏi PO trực tiếp.

## 2. Dòng chảy một yêu cầu
1. **PO nêu yêu cầu**: `/yeu-cau <một câu>` trong Cursor (hoặc nói với Quân).
2. **Quân ghi lại** vào `TRANG-THAI.md`: mục tiêu, phạm vi, tiêu chí xong, giả định. Yêu cầu lớn/mơ hồ → giao Thảo viết `docs/YEU-CAU-<chu-de>.md` (phạm vi, ngoài phạm vi, tiêu chí nghiệm thu). Không hỏi lại PO nếu giả định hợp lý được và không chạm cổng.
3. **Kế hoạch**: Quân chia thành các **bước** (stepN) như các đợt trước (`feature/worker-event-step1…7`), ghi `ke-hoach.md` và `phan-cong.md`: việc, R (người làm), C (người góp ý), thứ tự, việc song song, điều kiện xong, nhánh.
4. **Mỗi việc** được Quân xếp mức phức tạp M0–M4 (§3.8) rồi đi theo vòng ở mục 4, đầy đủ hay rút gọn tùy mức. Quân giao việc bằng phiếu `00_quan-ly/giao-viec/<yyyymmdd>-<nn>-<id>.md` rồi chạy theo mục 7: **mặc định theo đợt phiếu** (`/lap-phieu` → Lang duyệt cả đợt một lần → chạy từng phiếu từ cmd bằng `chay-phieu.ps1`); chỉ khi Lang cho phép mới gọi subagent ngay trong Cursor.
5. **Dừng ở cổng hoặc bàn giao.** Gặp việc thuộc cổng PO: Quân ghi câu hỏi vào `CAN-PO-CHOT.md` (kèm lựa chọn và đề xuất) rồi **làm tiếp mọi việc không bị chặn**. Chức năng đã xong và qua review (một lần cho cả chức năng, không theo từng bước; §3.8) → mục B "Chờ duyệt" (nhánh, commit, báo cáo).
6. **PO duyệt** bằng `/po-chot`: trả lời câu hỏi, "Duyệt" hoặc "Sửa: …". Việc đã nằm trên `main` (§3.7) nên không có bước merge; "Sửa: …" thì đội commit sửa tiếp trên `main` (hoặc `git revert`). Không push.

Một lượt chat có thể chưa chạy hết một yêu cầu lớn. Khi đó Quân ghi trạng thái vào `TRANG-THAI.md`; PO gõ `/yeu-cau tiếp tục`.

## 3. Ma trận thẩm quyền

### 3.1 Ai tự quyết được gì
| Loại quyết định | Thành viên | Dũng | Quân | PO |
|---|---|---|---|---|
| Cách viết code, tên biến/hàm nội bộ, cấu trúc test trong phạm vi phiếu | ✔ | | | |
| Chi tiết LLD trong khuôn HLD; thêm API mới **tương thích ngược mà không đổi kiến trúc mức hệ thống**; cờ build cục bộ trong `tests/` | đề xuất (Lan) | ✔ | | |
| Giải bất đồng kỹ thuật | | ✔ (lần 1) | ✔ (sau 2 vòng, không chạm cổng) | khi chạm cổng |
| Thứ tự việc, chia bước, ai làm, nhánh, số vòng review, ưu tiên backlog | | | ✔ | |
| Đánh giá mức phức tạp của việc M0–M3 (§3.8, QĐ-053; M4 theo §3.4) | góp ý khi Quân hỏi (dev chủ module: cỡ thay đổi; Vân: số ca, cách kiểm; Tú: đồng thời, bảo mật) | góp ý (rủi ro kỹ thuật, ranh giới kiến trúc) | ✔ | khi khó: Quân và Dũng (hoặc Tú) không thống nhất, hoặc không rõ có chạm kiến trúc hay cổng G1–G6 không |
| Commit trên `main` cho việc Lang đã giao (§3.7); không mở nhánh `feature/*` | ✔ (dev, QC, theo phiếu; Quân đọc diff trước) | | ✔ | |
| Các cổng G1–G7 | | | đề xuất | ✔ |

### 3.2 Cổng PO (chỉ những điểm này mới hỏi Lang)
| Cổng | Khi nào | Ví dụ |
|---|---|---|
| **G1 Phạm vi / yêu cầu** | Đổi mục tiêu, thêm/bỏ tính năng, đổi tiêu chí nghiệm thu đã chốt, đổi một quyết định đã chốt (vd `DESIGN-worker-event.md` §11) | Đổi giới hạn hàng đợi 10 000 đã chốt |
| **G2 Kiến trúc mức hệ thống hoặc API/ABI công khai** | **(a) Mọi thay đổi kiến trúc mức hệ thống (§3.4) — kể cả tương thích ngược, kể cả "nhỏ"; chưa chắc thì coi như có.** (b) Thay đổi **không tương thích ngược** ở header app dùng (`nemgmt.h`, `ICommand`, `Context`, `WorkerManagement`, `MessageRouter`, `IEndpoint`…) | Đổi chữ ký `onMessage`; thêm một luồng nền mới cho timer; đổi header 12 → 16 byte; đưa `server` vào `SUBDIRS` gốc kèm đổi cách gom thư viện |

> G2 (a) là **quy tắc cứng** của Lang (14/12/2026): thay đổi kiến trúc mức hệ thống phải đưa Lang review, đội không được tự thay đổi. Theo quy trình §3.4.
| **G3 Push / release** | Push, tag, release, thêm/sửa remote, mọi thao tác với remote. **Push: đội không bao giờ làm, kể cả khi được duyệt — Lang tự push.** Commit lên `main` cho việc Lang đã giao không còn là cổng (§3.7) | Push `main`, gắn tag phát hành |
| **G4 Xóa file, phụ thuộc, thirdparty, máy** | Xóa file đã được git theo dõi, xóa nhánh, thêm/bỏ/nâng thư viện ngoài, sửa `thirdparty/`, thêm phụ thuộc hệ thống, cài phần mềm, đổi toolchain hoặc cờ build toàn repo (`Makefile.inc`) | Bỏ `platform/node` khỏi build và xóa code (X17) |
| **G5 Quyết định nhạy cảm bảo mật** | Chấp nhận rủi ro bảo mật mức Cao/Trung bình còn mở, đổi mô hình tin cậy (xác thực peer, quyền FIFO, TLS, khóa, credential), mở cổng mạng ra ngoài `127.0.0.1` | Giữ nguyên F17 (reply không kiểm tra nguồn) cho bản phát hành |
| **G6 Bất đồng không giải được** | Sau 2 vòng vẫn bất đồng và điểm đó chạm G1–G5; hoặc Dũng và Tú cùng xếp mức Cao mà quan điểm trái nhau | Dũng muốn giữ API, Tú nói API đó không an toàn |
| **G7 Duyệt cuối một chức năng** | Một lần cho cả chức năng, không theo từng bước nội bộ (QĐ-051, §3.8). Trước khi đặt "xong": các commit trên `main`, báo cáo bước, báo cáo review | Nâng cấp firmware (bốn bước nội bộ) đã xong và qua review |

Ngoài 7 cổng: **Quân tự quyết**, ghi vào `quyet-dinh.md`. Riêng G2 (a) không được "tạm làm theo khuyến nghị": xem §3.4. PO lật lại bất kỳ quyết định nào bằng `/po-chot`.

### 3.3 Hai loại chỗ trống
- **Quyết định thiết kế còn thiếu**: Quân/Dũng chọn phương án khuyến nghị, làm theo, đánh dấu `[GIẢ ĐỊNH Q-nnn]` trong LLD/báo cáo nếu câu hỏi đang mở ở cổng PO. **Trừ khi** phương án đó là thay đổi kiến trúc mức hệ thống: khi đó không được làm theo khuyến nghị trước, phải theo §3.4.
- **Sự thật còn thiếu** (môi trường triển khai, phiên bản broker, yêu cầu hiệu năng thật, deadline): **không giả định**; ghi `[CẦN XÁC NHẬN: …]` và đưa vào hộp thư PO.

### 3.4 Thay đổi kiến trúc mức hệ thống (quy tắc cứng của Lang, 14/12/2026)

> "Nếu thay đổi kiến trúc dạng system thì phải đưa mình review, không được phép tự thay đổi."

**Định nghĩa.** Một thay đổi là *thay đổi kiến trúc mức hệ thống* khi nó đổi một trong các thứ sau của nemgmt:
- ranh giới module/lớp và phụ thuộc giữa các module `platform/*` (layering, ai được include ai);
- mô hình luồng/đồng thời: worker/vòng lặp sự kiện, pool, cách chọn worker, cách lập lịch timer, luật thread và callback;
- mô hình tiến trình (số tiến trình, cách tiến trình nói chuyện với nhau, khởi động/dừng hệ thống ở mức tiến trình);
- cơ chế transport/IPC/messaging (`IEndpoint` UDP/FIFO, `MessageRouter`, heartbeat, …);
- định dạng bản tin trên dây và giao thức (header 12 byte, MsgID, khung FIFO, TID);
- thêm, bỏ hoặc tách thành phần/module/thư viện (kể cả đưa `thirdparty` mới vào);
- cấu trúc build: `SUBDIRS`, cách gom `libnemgmt.a`, thêm/bỏ thư mục khỏi build;
- các quyết định thiết kế đã ghi trong `docs/ARCHITECTURE.md` hoặc `docs/DESIGN-*.md` (kể cả § "Các quyết định đã chốt").

Áp dụng **kể cả khi thay đổi vẫn tương thích ngược** và **kể cả khi trông "nhỏ"**. **Khi chưa chắc** một thay đổi có thuộc định nghĩa hay không, **coi như có** (làm theo quy trình này).

*Không* phải kiến trúc mức hệ thống (đội tự quyết như trước): sửa lỗi giữ nguyên hành vi và cấu trúc; refactor bên trong một module không đổi ranh giới/phụ thuộc/luật thread; thêm test; thêm API mới tương thích ngược nằm trong khuôn thiết kế hiện có; sửa tài liệu cho khớp code hiện tại mà không đổi quyết định thiết kế.

**Quy trình bắt buộc:**
1. **Phát hiện.** Bất kỳ ai (Thảo, Lan, dev, Vân, Tú, Dũng, Quân) thấy một việc là hoặc có thể là thay đổi kiến trúc mức hệ thống thì **dừng phần đó** và báo Quân trong báo cáo.
2. **Đề xuất.** Quân giao **Dũng** viết `docs/DE-XUAT-KT-<chu-de>.md` (Lan có thể viết, Dũng soát) theo khuôn `00_quan-ly/doi-ngu/de-xuat-kt.md`: bối cảnh, các mục định nghĩa áp dụng, các phương án (kể cả "giữ nguyên"), khuyến nghị, ảnh hưởng, kế hoạch chuyển đổi.
3. **Tú review** đề xuất (chỉ đọc): tính đúng, rủi ro đồng thời/bảo mật, phương án bị bỏ sót. Quân chép kết luận vào mục 7 của đề xuất.
4. **Trình Lang.** Quân đưa vào `CAN-PO-CHOT.md` mục A như một mục cổng **G2 (kiến trúc mức hệ thống)**, kèm đường dẫn đề xuất và khuyến nghị.
5. **Trong lúc chờ:** **không ai code** phần thay đổi đó, **không sửa `docs/ARCHITECTURE.md` / `docs/DESIGN-*.md`** theo hướng đó, không viết LLD dựa trên nó như đã chốt (nếu cần thì ghi `[CHỜ DUYỆT KT Q-nnn]`). Việc **không phụ thuộc** vào thay đổi này vẫn làm tiếp.
6. **Lang quyết:** Duyệt (phương án nào) / Sửa / Từ chối. Quân ghi vào `quyet-dinh.md` (người quyết = Lang (PO)) và mục D của `CAN-PO-CHOT.md`. Chỉ sau khi duyệt, Dũng mới cập nhật `ARCHITECTURE.md`/`DESIGN-*.md`, Lan viết LLD và dev code, **đúng phương án Lang duyệt**.
7. **Review và commit lên `main`:** mọi reviewer phải kiểm tra diff có **âm thầm** đổi kiến trúc mức hệ thống mà không có QĐ duyệt của Lang không. Nếu có: ghi phát hiện **mức Cao — "đổi kiến trúc chưa được duyệt"**, Quân **không commit phần đó lên `main`** (lỡ commit thì `git revert`; §3.7) cho tới khi thay đổi được hoàn tác hoặc Lang duyệt qua quy trình trên. "Duyệt" một chức năng (G7) không thay cho việc duyệt đề xuất kiến trúc.

### 3.5 Duyệt đợt phiếu (làm việc theo phiếu, chạy từ cmd)
Khi token model mạnh trong Cursor hết, hoặc Lang muốn xem kế hoạch trước khi agent làm, Quân (cùng Dũng) lập **đợt phiếu** bằng `/lap-phieu` (nên chạy bằng model mạnh: Opus trong Claude Code). Mỗi phiếu là một file tự đủ trong `00_quan-ly/giao-viec/<dot>/` (mẫu `_MAU.md`) có kế hoạch từng bước riêng; `KE-HOACH-DOT.md` tóm tắt cả đợt.
1. **Một mục duyệt**: Quân đưa **một** mục "Duyệt đợt phiếu <dot>" vào `CAN-PO-CHOT.md` mục A (bảng phiếu, cổng chạm, rủi ro, đề xuất). Lang trả lời bằng `/po-chot Q-nnn duyệt đợt` (hoặc "Sửa: …", "Bỏ phiếu X").
2. **Sau khi Lang duyệt**, Quân đặt trên mọi phiếu của đợt `Trạng thái = đã duyệt` và `Duyệt bởi = Lang (PO) dd/mm/yyyy, Q-nnn`; ghi `quyet-dinh.md`. **Script `chay-phieu.ps1` từ chối chạy** phiếu chưa có hai điều đó. Sửa phạm vi phiếu (file được sửa, cổng chạm, bước) sau khi duyệt → quay lại `chờ duyệt` và hỏi lại Lang; sửa chữ nhỏ thì không cần.
3. **Duyệt đợt không thay các cổng khác**: đề xuất kiến trúc (G2a) vẫn do Lang duyệt riêng (phiếu chạm kiến trúc chỉ được là loại `de-xuat-kt`, chỉ ghi `docs/DE-XUAT-KT-*.md`, không code); không có bước merge (§3.7), push (G3) chỉ Lang làm; G4/G5 phải được nêu rõ trong mục duyệt thì phiếu mới được chạm.
4. **Phiếu `code` kèm phiếu `review` (Tú) và phiếu `kiem-thu` (Vân) theo mức của phiếu** (dòng `Mức`, §3.8, QĐ-053): M0 không cần phiếu kèm; M1 cần phiếu `review`, không cần phiếu `kiem-thu` (dev tự build, `apps-check`, chạy các ca sẵn có); M2, M3, M4 cần cả hai. Phiếu không có dòng `Mức` hoặc giá trị không đọc được: script coi là M3 và in cảnh báo; phiếu code chỉ "xong" khi các phiếu kèm của mức đó đạt (không còn phát hiện Cao/TB chưa xử lý; kiểm thử ở mức của việc đạt). Script từ chối chạy phiếu code thiếu phiếu kèm mà mức của nó đòi.
5. **Chạy từng phiếu** do Lang (hoặc người Lang chỉ định) thực hiện từ cmd: `chay-phieu.ps1 -Phieu <file> -Runner claude|antigravity` (HUONG-DAN.md). Script chạy phiếu thẳng trên `main` (§3.7; không tạo nhánh, không worktree), chạy CLI, ghi log, kiểm phạm vi file, ghi `TRANG-THAI.md` (không ghi `nhat-ky.md` nữa, QĐ-051), nhắc runner mức của phiếu; **không push, không merge**. Quân đọc kết quả ở `<phiếu>.ketqua.md` rồi cập nhật trạng thái, giao phiếu sửa nếu cần.

### 3.6 Hình trong tài liệu thiết kế (quy định của Lang, 15/12/2026)

Tài liệu thiết kế phải có hình vẽ trong chính file, để người review nhìn lớp và luồng trước khi đọc chi tiết. Áp dụng cho đề xuất kiến trúc `docs/DE-XUAT-KT-*.md`, HLD `docs/DESIGN-*.md` và `docs/ARCHITECTURE.md` khi viết hoặc sửa phần thiết kế, và LLD `docs/LLD-*-stepN.md`.

- **Thiết kế theo layer (Lang 25/12/2026, QĐ-059):** ưu tiên tổ chức thiết kế thành các layer; mỗi layer phụ trách việc của mình, không làm thay chức năng của layer khác. Hình đích vẽ theo layer; phần chữ nêu rõ từng layer làm gì và không làm gì. Reviewer coi việc một layer làm thay layer khác là một phát hiện (`AGENTS.md` §3).
- **Kế thừa tối đa (Lang 31/12/2026, QĐ-110):** kế thừa tối đa các hàm, luồng, cấu trúc dữ liệu và dữ liệu có sẵn; hạn chế thêm mới luồng, hàm, kiểu dữ liệu và biến toàn cục. Trước khi thêm, tìm trong repo cái đã làm việc đó. Tài liệu thiết kế (đề xuất KT, HLD, LLD) có mục "Kế thừa và thêm mới": liệt kê cái dùng lại, và từng luồng, kiểu dữ liệu, biến toàn cục, hàm công khai thêm mới kèm lý do không dùng lại được cái có sẵn. Reviewer coi cái thêm mới không có lý do, hoặc trùng việc với cái có sẵn, là một phát hiện.
- Hình dùng khối mermaid (flowchart hoặc sequence), nhãn tiếng Việt, đặt ngay cạnh đoạn chữ nó minh họa.
- Mỗi tài liệu có ít nhất một hình các lớp hoặc thành phần, và một hình luồng chính.
- Đề xuất đổi cấu trúc thì có một hình hiện trạng và một hình đích.
- Bảng không thay hình. Thiếu hình thì chưa đưa review.
- **Xuất ra web cho Lang đọc (Lang 28/12/2026, QĐ-073):** mỗi khi HLD, đề xuất KT hoặc LLD được viết hay sửa, Quân chạy `python 00_quan-ly/scripts/xuat-web.py` rồi báo Lang đường dẫn trang (`docs/web/<tên file>.html`, danh sách ở `docs/web/index.html`). Thư mục `docs/web/` là file sinh ra, không commit; trang cần mạng để nạp thư viện hiển thị markdown và mermaid, không gửi nội dung dự án đi đâu.

### 3.7 Làm thẳng trên `main` (quy định của Lang, 18/12/2026, QĐ-030)

> "Hiện nay đang trong giai đoạn hoàn thiện platform nên hãy làm luôn trong nhánh main, không phải tách nhánh và merge vào."

Áp dụng tới khi Lang báo đổi lại.

- **Không mở nhánh `feature/*`, không merge.** Mọi việc Lang đã giao được sửa và commit thẳng trên `main`. Các nhánh `feature/*` cũ để nguyên, không xóa (G4).
- **Trước khi commit:** dev sửa trên cây làm việc, không tự commit; Quân đọc diff, có review (Tú, Dũng khi cần) và kiểm thử ở mức Lang cho phép, rồi Quân commit (hoặc commit hộ, dòng cuối `Agent: <mã>`). Mỗi commit vẫn phải build được.
- **Kỷ luật commit (Lang 23/12/2026, QĐ-040; khuôn đầy đủ ở `AGENTS.md` §4):** mỗi việc một commit nhỏ, commit ngay khi build đạt và Quân đã đọc diff; cây làm việc sạch trước khi bắt đầu việc mới. Thân commit bắt buộc có `Task:` (mã việc GV/QĐ/X/bước và nhiệm vụ commit hoàn thành), `Changes:` (code | docs | process), `Status:` (done | partial), `Verify:` (lệnh và kết quả thật, hoặc "not run"), dòng cuối `Agent: <mã>`. Code + test của một việc đi cùng; tài liệu thiết kế và file quản lý `00_quan-ly/` commit riêng; `git add` từng file.
- **Review đọc diff nào:** thay cho `main..HEAD` của nhánh là diff cây làm việc so với `HEAD` (trước commit) hoặc dải commit của bước trên `main`.
- **Duyệt cuối (G7):** Lang duyệt trên các commit đã ở `main`. "Sửa: …" → commit sửa tiếp hoặc `git revert`; không viết lại lịch sử.
- **Chặn merge (§3.4 bước 7)** đọc là: không commit lên `main` phần đổi kiến trúc chưa được duyệt; lỡ commit thì `git revert`.
- **Không đổi:** không push (Lang tự push), không viết lại lịch sử, thay đổi kiến trúc mức hệ thống phải được Lang duyệt trước khi code (§3.4), các cổng G1, G2, G4, G5, G6.
- **Chạy phiếu bằng `chay-phieu.ps1` (§3.5, §7):** script đã theo quy ước này (18/12/2026): dòng `Nhánh` của phiếu phải là `main`, script không tạo nhánh, từ chối `-Worktree` và phiếu ghi `Worktree = có`; các phiếu ghi/commit chạy tuần tự trong thư mục dự án.
- **Không chạy song song** hai việc cùng sửa cây làm việc `main` trên cùng file. Chạy test: `test`, `asan`, `tsan` chạy cùng lúc được (X4 xong, QĐ-056): người hoặc checkout thứ hai trên cùng máy đặt `CCTEST_PORT_BASE` cách ít nhất 1000, trên một checkout không build cùng cấu hình cùng lúc, mỗi lúc một cặp demo (luật đủ: `AGENTS.md` §2).

### 3.8 Làm nhanh hơn và mức phức tạp của việc (Lang 24/12/2026, QĐ-051, QĐ-053)

> "duyet ca 6 muc, lam X4 luon" · "Nen co danh gia muc do phuc tap cua nhiem vu de chot xe chi review code, co can build va test hay khong, so luong bao nhieu test case" · "ban co kha nang danh gia duoc do phuc tap cua thay doi khong hoac phoi hop voi cac thanh vien khac de dua ra danh gia, neu kho qua moi can toi chot"

Căn cứ (số đo bước 4 nâng cấp firmware, 24/12/2026): lượt có build/test trên `/mnt/c` mất khoảng 53 phút (riêng link hai demo khoảng 11 phút), lượt chỉ đọc/viết khoảng 7 phút; LLD bước 4 dài 546 dòng cho khoảng 900 dòng code và test; một chức năng chia bốn bước, mỗi bước một LLD, một vòng review, một lần chờ duyệt; cùng một sự kiện ghi vào năm file quản lý. Chỗ nào trong file này còn trái mục này thì đọc theo mục này.

**(1) Mức phức tạp của việc (QĐ-053; thay cho "ba cỡ việc" ở mục 2 của QĐ-051: nhỏ = M1, thường = M2, kiến trúc = M4).** Trước khi giao mỗi việc, Quân đánh giá mức phức tạp và ghi một dòng `Mức: Mn — lý do` vào phiếu (nếu có), vào câu trả lời nhận việc, và vào dòng `Task:` của commit dạng `(M2)`. Mức quyết định: có LLD không, ai review, có build/test không, bao nhiêu ca test mới.

| Mức | Khi nào | Thiết kế | Review | Build / test | Số ca test mới |
|---|---|---|---|---|---|
| M0 | Chỉ tài liệu, comment, file quản lý; không đổi hành vi | không | Quân đọc diff | không build (có đụng file code thì `apps-check`) | 0 |
| M1 | Sửa lỗi hoặc việc nhỏ trong một module hay mức app, khoảng dưới 50 dòng, không có yếu tố rủi ro | không LLD | chỉ review code, một người (Tú; việc rất nhỏ thì Quân) | build + `apps-check`; chạy các ca sẵn có của chức năng đó | 0–2 (sửa lỗi thì 1 ca tái hiện, đỏ trên code cũ) |
| M2 | Hành vi mới trong một module hoặc mức app, khoảng dưới 500 dòng, không có yếu tố rủi ro | LLD ngắn, khoảng 150 dòng | Tú, một lượt + đọc lại diff sửa | build + `apps-check`; chỉ chạy các ca của chức năng | 5–10 |
| M3 | Có ít nhất một yếu tố rủi ro, hoặc nhiều module, hoặc trên khoảng 500 dòng | LLD đầy đủ, Dũng duyệt | Tú và Dũng | như M2, thêm asan và tsan (5 lần) trên các ca của chức năng; một lượt đủ bộ khi cả chức năng xong | 10–20 |
| M4 | Thay đổi kiến trúc mức hệ thống (§3.4) | đề xuất KT, Lang duyệt trước khi code; sau đó như M3 | như M3 | như M3 | như M3 |

- **Yếu tố rủi ro** (có một cái là từ M3 trở lên): luồng/khóa/timer/vòng đời/thứ tự dừng hệ thống; phân tích dữ liệu từ mạng không tin cậy; thao tác hệ file hoặc tiến trình khi chạy bằng root; đổi header công khai app dùng; đổi định dạng trên dây (cái cuối là M4).
- Số dòng chỉ là ước lượng lúc nhận việc; trong lúc làm thấy mức sai thì Quân nâng hoặc hạ và ghi lý do.
- Chưa chắc giữa hai mức thì lấy mức cao hơn; chưa chắc có chạm kiến trúc không thì M4 (không đổi so với §3.4).
- LLD ngắn của M2 chỉ gồm API, trạng thái, danh sách ca test, và vẫn có hình theo §3.6.
- **Ai chốt mức:** Quân tự đánh giá và tự chốt mức M0–M4 cho từng việc, không chờ Lang. Khi cần thì phối hợp: Dũng về rủi ro kỹ thuật và ranh giới kiến trúc, Tú về đồng thời và bảo mật, dev chủ module về cỡ thay đổi, Vân về số ca và cách kiểm. Chỉ đưa Lang chốt khi khó: Quân và Dũng (hoặc Tú) không thống nhất được mức, hoặc không rõ việc có chạm kiến trúc mức hệ thống hay một cổng G1–G6 không. M4 vẫn luôn qua Lang theo §3.4 (không đổi). Quân báo mức và lý do một dòng trong câu trả lời nhận việc để Lang thấy và đổi được; bảng mức và các con số do Quân lập, Lang sửa lúc nào cũng được.
- **Mức quyết định luôn build/test:** mức đã chốt quyết định luôn việc build/test, gồm cả asan/tsan ở M3 trên các ca của chính chức năng đó: Quân hiểu lời Lang là đã ủy quyền, không hỏi từng lần nữa [GIẢ ĐỊNH của Quân, đã báo Lang; Lang nói khác thì sửa]. Bộ test đầy đủ: một lượt khi cả chức năng xong (như bảng). Thay phần tương ứng của QĐ-025, QĐ-026.

**(2) Build nhanh hơn (QĐ-051 mục 1).** Thư mục build của `tests/` đặt trên hệ file Linux của WSL (không dưới `/mnt/c`), `make -j`, theo dõi phụ thuộc header. Chỉ sửa `tests/Makefile`, không cài phần mềm. Giao Vân; lệnh build trong tài liệu được cập nhật ở chính commit đổi Makefile, trước đó giữ lệnh hiện có.

**(3) Thiết kế và duyệt cuối một lần cho cả chức năng (mục 3).** Thiết kế (HLD, LLD) viết một lần cho cả chức năng; duyệt cuối (G7) một lần cho cả chức năng, không theo từng bước; câu hỏi cho Lang gom một lượt. Việc vẫn có thể chia thành nhiều commit hoặc bước nội bộ.

**(4) Làm song song (mục 4).** Vân viết test từ LLD cùng lúc dev code; review bắt đầu ngay trên diff đầu, không chờ test xong. X4 đã xong phần chính (`535ad65`, QĐ-052), luật "mỗi lúc một người chạy test" bỏ (QĐ-056). Luật mới: Chạy `test`, `asan`, `tsan` cùng lúc được (X4 xong, QĐ-056). Người hoặc checkout thứ hai trên cùng máy đặt `CCTEST_PORT_BASE` cách ít nhất 1000 (ví dụ `make -C tests test CCTEST_PORT_BASE=24000`); hai người không dùng chung cổng gốc mặc định cùng lúc. Trên cùng một checkout, không chạy hai lệnh build cùng cấu hình cùng lúc (build trước bằng `plain`, `asan-bin`, `tsan-bin`, hoặc dùng `BUILD` riêng). Cổng 3388/3399 của `demo_server`/`demo_client` vẫn cố định: mỗi lúc một cặp demo. Khóa `.test-lock` của `chay-phieu.ps1` giữ nguyên (§7).

**(5) Bớt ghi chép (mục 5).** Thôi ghi `00_quan-ly/nhat-ky.md`: thân commit đã có `Task`, `Changes`, `Agent`, `git log` là nhật ký. File giữ lại làm lịch sử, không xóa (G4); `chay-phieu.ps1` và `giao-viec.ps1` cũng không ghi nữa (script đã sửa 24/12/2026); `chay-phieu.ps1` vẫn ghi trạng thái phiếu vào mục "Nhật ký chạy phiếu" cuối `TRANG-THAI.md`. `TRANG-THAI.md` chỉ giữ hiện trạng, khoảng 40 dòng. Các QĐ trong ngày gom vào một commit `Process:`.

**(6) Review tài liệu một vòng (mục 6).** Đề xuất KT, HLD, LLD: một vòng; chỉ đọc lại khi có phát hiện mức Cao. Review code giữ như cũ: tối đa 2 vòng, một vòng đọc lại diff sửa.

**Không đổi:** không push, không viết lại lịch sử, làm thẳng trên `main`, khuôn thân commit, kiến trúc mức hệ thống phải Lang duyệt trước khi code (§3.4), các cổng G1–G6, không sửa `thirdparty/`, hình trong tài liệu thiết kế (§3.6), test mới fail trên code cũ khi có thể, không bịa kết quả.

### 3.9 Phản biện chéo yêu cầu và thiết kế trước khi lên Quân (Lang 31/12/2026, QĐ-113)

> "về phân tích yêu cầu và thiết kế tôi nghĩ cần phải có ít nhất 2 người trong đội biết về nghiệp vụ và kỹ thuật review và phản biện với nhau trước khi đưa lên Lead hoặc PM"

Áp dụng cho mọi tài liệu phân tích yêu cầu và thiết kế: `docs/YEU-CAU-*.md`, `docs/DE-XUAT-KT-*.md`, HLD (`docs/DESIGN-*.md`, phần thiết kế của `ARCHITECTURE.md`), LLD. Việc mức M0, M1 không có các tài liệu này nên không áp dụng.

| Tài liệu | Tác giả | Phản biện góc nghiệp vụ | Phản biện góc kỹ thuật |
|---|---|---|---|
| Yêu cầu (`YEU-CAU`) | Thảo | (tác giả giữ góc nghiệp vụ) | Dũng: khả thi, đụng kiến trúc hay quyết định đã chốt; M3, M4 thêm Lan: thiết kế được không |
| Đề xuất KT, HLD | Dũng (hoặc Lan) | Thảo: đúng lời và mục đích của Lang, phạm vi, tiêu chí nghiệm thu, có làm thừa hay thiếu so với yêu cầu | Tú: đồng thời, bảo mật, phương án bị sót |
| LLD | Lan (hoặc dev chủ module) | Thảo: phạm vi và tiêu chí nghiệm thu khớp yêu cầu | Dũng: đúng HLD, layer, kế thừa (QĐ-110); M3, M4 thêm Tú |

- **Ít nhất hai người:** tác giả và ít nhất một người phản biện; phải có đủ cả góc nghiệp vụ và góc kỹ thuật giữa những người tham gia. Tác giả không tự phản biện bản của mình. [GIẢ ĐỊNH của Quân về cách đếm "2 người": tính cả tác giả; Lang nói khác thì sửa.]
- **Phản biện với nhau, không chỉ đọc:** người phản biện nêu từng điểm theo khuôn của `_chung.md` (điểm, mức, lý do và căn cứ, đề xuất) và phải tự trả lời câu "tài liệu này có giải đúng điều Lang hỏi không"; tác giả trả lời từng điểm Sửa / Ghi tài liệu / Giữ nguyên kèm lý do; người phản biện xác nhận hoặc giữ ý kiến. Một vòng, thêm vòng thứ hai chỉ khi còn điểm mức Cao (như §3.8 mục 6). Hết vòng mà còn bất đồng: ghi nguyên ý kiến hai bên, Dũng phân xử nếu là kỹ thuật và Dũng không phải một bên, còn lại Quân quyết (§4 "Khi bất đồng").
- **Quân trong vòng này chỉ chuyển thư** giữa tác giả và người phản biện (các vai vẫn không gọi nhau trực tiếp), không quyết nội dung và không đưa Lang. Quân chỉ nhận tài liệu khi nó có mục "Phản biện chéo": ai phản biện, bảng điểm và trả lời, điểm còn bất đồng. Thiếu thì trả lại.
- **Sau đó mới tới Quân:** Quân đọc, chốt phần ngoài cổng PO, rồi mới đưa `CAN-PO-CHOT.md` nếu chạm cổng. Bước Tú review đề xuất KT ở §3.4 bước 3 nằm trong vòng phản biện này (thêm Thảo), không phải một vòng riêng.
- Không đổi: review code (§3.8, §4 điểm 6), các cổng G1–G7, mức M0–M4.

## 4. Vòng làm một việc (bản đầy đủ, mức M3; giống cách repo đã làm ở bước 2–7)
> Từ 24/12/2026 (QĐ-051, QĐ-053; §3.8): vòng dưới đây là bản đầy đủ cho việc mức M3 (M4 thêm quy trình §3.4 ở trước). Việc mức M0, M1, M2 bỏ bớt theo bảng mức ở §3.8. Thiết kế viết một lần cho cả chức năng; các "bước" chỉ còn là chia nội bộ (commit); chờ duyệt (điểm 8) một lần cho cả chức năng.

1. **Yêu cầu** (Thảo, khi cần): `docs/YEU-CAU-<chu-de>.md`.
2. **HLD** (Dũng): xác nhận bước nằm trong HLD hiện có, hay là thay đổi kiến trúc mức hệ thống (§3.4). Nếu là thay đổi kiến trúc mức hệ thống: làm quy trình §3.4 (đề xuất → Tú → Lang) trước; chỉ cập nhật `docs/DESIGN-<chu-de>.md` sau khi Lang duyệt. HLD và đề xuất KT có hình theo §3.6.
3. **LLD** (Lan, Dũng duyệt; một lần cho cả chức năng; M1 không có LLD, M2 là LLD ngắn khoảng 150 dòng gồm API, trạng thái, danh sách ca test; duyệt một vòng, chỉ đọc lại khi có phát hiện mức Cao): `docs/LLD-<chu-de>-stepN.md` theo khuôn các LLD hiện có (khuôn đầy đủ dùng cho M3, M4), có hình theo §3.6: bảng đầu (phiên bản, HLD, code nền, nhánh), §1 bối cảnh, §2 phạm vi / ngoài phạm vi / chỗ khác HLD, §3 ràng buộc, §4 thiết kế chi tiết, kế hoạch test (tên test). LLD chạm G2 (API công khai không tương thích, hoặc kiến trúc mức hệ thống chưa được Lang duyệt) → dừng, hỏi PO trước khi code.
4. **Code + test** thẳng trên `main` (§3.7): Vân viết test từ LLD **cùng lúc** dev code, không chờ code xong (test mới phải **fail trên code cũ** khi có thể), Hưng/Long code cho test qua. Không hai người sửa một file cùng lúc. Commit nhỏ, mỗi commit build và qua test.
5. **Kiểm thử** (Vân, trong WSL; chạy tới đâu theo mức của việc, §3.8; `test`, `asan`, `tsan` chạy cùng lúc được, QĐ-056; đủ bộ như sau): `test`, `asan`, `tsan` (+4 lần chạy lại), `apps-check`. Viết `docs/BAO-CAO-buocN-<chu-de>.md`: kết quả (bảng lệnh/kết quả), phạm vi đã làm, log rút gọn, sai khác so với LLD.
6. **Hội đồng review** (ai review theo mức của việc, §3.8; bắt đầu ngay trên diff đầu, không chờ test xong; song song, độc lập, chỉ đọc diff của việc: cây làm việc so với `HEAD`, hoặc dải commit của bước trên `main`):
   - Tú — đồng thời, vòng đời, dừng hệ thống, bảo mật, dữ liệu mạng không tin cậy;
   - Dũng — đúng HLD/LLD, an toàn API, layering;
   - Vân — test, build, app mẫu, test phụ thuộc thời gian.
   Mỗi phát hiện: mã F#, mức (Cao/TB/Thấp), trích file:dòng, đề xuất. Quân gộp (đánh dấu ×2 khi hai người cùng thấy) và **kiểm chứng trên code trước khi sửa**.
7. **Sửa** (dev chủ file): trả lời từng F# — Sửa / Ghi tài liệu / Giữ nguyên (kèm lý do). Sau khi sửa, **một vòng đọc lại diff sửa** (Tú hoặc Dũng). Review code tối đa **2 vòng**; review tài liệu (đề xuất KT, HLD, LLD) **một vòng**, chỉ đọc lại khi có phát hiện mức Cao (§3.8). Báo cáo: `docs/BAO-CAO-review-<chu-de>-stepN.md` (hội đồng, bảng phát hiện, kiểm chứng, kết quả test sau sửa, các vấn đề ngoài phạm vi).
8. **Chờ duyệt** (G7, G3): Quân đưa vào `CAN-PO-CHOT.md` mục B, một lần cho cả chức năng, khi mọi bước nội bộ đã xong (§3.8).

**Khi bất đồng:** Dũng phán quyết một lần → sau 2 vòng Quân quyết và ghi `quyet-dinh.md` kèm ý kiến bên thua → chạm G1–G5 hoặc Dũng và Tú cùng mức Cao trái nhau → G6, hỏi PO, tạm làm theo khuyến nghị.

**Khi làm theo đợt phiếu:** các bước 2–8 trên được cụ thể hóa thành phiếu: HLD/LLD `tai-lieu` hoặc `de-xuat-kt` → code `code` → `kiem-thu` (Vân) → `review` (Tú, Dũng) → sửa. Phiếu nào phụ thuộc kết quả phiếu trước ghi ở "Phụ thuộc phiếu"; script chỉ cho chạy khi phiếu đó đã `đã trả kết quả` hoặc `xong`. Một phiếu `bị chặn` (vi phạm phạm vi) không được coi là đạt: Quân xem diff, hoàn tác phần ngoài phạm vi hoặc hỏi Lang.

## 5. File Quân quản lý
| File | Dùng để |
|---|---|
| `00_quan-ly/CAN-PO-CHOT.md` | **Hộp thư PO**: câu hỏi cần chốt, chức năng chờ duyệt cuối, đã chốt |
| `00_quan-ly/TRANG-THAI.md` | **Bảng trạng thái**: yêu cầu hiện tại, đang chạy, bị chặn, backlog. Chỉ giữ hiện trạng, khoảng 40 dòng; lịch sử xem `git log` (QĐ-051) |
| `00_quan-ly/quyet-dinh.md` | **Nhật ký quyết định** (mới nhất ở trên) |
| `00_quan-ly/ke-hoach.md`, `phan-cong.md` | Kế hoạch bước, bảng chủ sở hữu thư mục |
| `00_quan-ly/nhat-ky.md` | Giữ làm lịch sử, **đội không ghi nữa** (QĐ-051): thân commit đã có `Task`, `Changes`, `Agent`, `git log` là nhật ký. Hai script chạy phiếu cũng không ghi nữa |
| `00_quan-ly/giao-viec/<dot>/` | Một đợt phiếu: `KE-HOACH-DOT.md` + phiếu `NN-<id>-<loai>.md` + `<phiếu>.ketqua.md` (script ghi). Mẫu: `_MAU.md`, `_MAU-KE-HOACH-DOT.md`; ví dụ: `_vi-du/` |
| `00_quan-ly/giao-viec/log/` | Log thô mỗi lần chạy phiếu (script ghi) và khóa `.test-lock` |

## 6. PO dùng hằng ngày
1. `/yeu-cau <một câu>` — Quân chạy hết khả năng và dừng ở cổng. Hoặc `/lap-phieu <yêu cầu>` — Quân chỉ lập đợt phiếu để anh duyệt trước, rồi anh chạy từng phiếu từ cmd (§3.5, §7).
2. `/po-chot` — trả lời câu hỏi; "Duyệt" hoặc "Sửa: …" cho chức năng chờ duyệt cuối (một lần cho cả chức năng, §3.8).
3. `/tien-do` hoặc mở `TRANG-THAI.md`.
4. Vẫn được gọi thẳng một người ("Dũng ơi, …") khi muốn hỏi nhanh.

## 7. Cách Quân giao việc
- **Mặc định (từ 15/12/2026, khi token model mạnh trong Cursor đã hết): đợt phiếu chạy từ cmd** (§3.5). Quân + Dũng lập phiếu bằng `/lap-phieu` (nên chạy `claude --model opus` rồi gõ lệnh; thực thi từng phiếu bằng Sonnet hoặc Gemini để tiết kiệm). Lang duyệt cả đợt một lần; từng phiếu được chạy bằng `00_quan-ly/scripts/chay-phieu.ps1` qua Claude Code (`claude -p`, **tài khoản cá nhân đã đăng nhập**, không dùng `ANTHROPIC_API_KEY` của công ty đã hết tiền) hoặc Antigravity CLI (`agy -p`).
- **Giao ngay trong Cursor (subagent)** chỉ dùng khi Lang cho phép (ví dụ khi hạn mức Cursor có lại): Quân gọi "Dùng subagent hung đọc phiếu 00_quan-ly/giao-viec/<file>.md và làm theo"; việc độc lập gọi song song (tối đa 3), hai việc cùng chạy test thì việc thứ hai đặt `CCTEST_PORT_BASE` cách ít nhất 1000 và không build cùng cấu hình cùng lúc trên một checkout (`AGENTS.md` §2, QĐ-056).
- `giao-viec.ps1` (cũ, giao theo `runner` trong `team.json`, không có cổng duyệt phiếu) vẫn còn nhưng **không dùng** khi chưa có Lang cho phép; luồng chuẩn là `chay-phieu.ps1`.
- Không chạy song song phiếu ghi/commit: tất cả trên `main`, cùng một thư mục (§3.7; không còn `-Worktree`), script giữ khóa thư mục. **Phiếu chạy bằng script vẫn mỗi lúc một phiếu chạy test** (khóa `giao-viec/log/.test-lock` giữ nguyên, QĐ-056: các phiếu chạy tuần tự trong một thư mục); ngoài script thì `test`, `asan`, `tsan` chạy cùng lúc được (`AGENTS.md` §2). Hai phiếu không được sửa cùng file.
- Model Opus (Dũng, Tú) tốn hạn mức: Quân chỉ giao họ HLD/duyệt LLD, phân xử và hội đồng review; việc tra cứu nhanh giao người khác.
