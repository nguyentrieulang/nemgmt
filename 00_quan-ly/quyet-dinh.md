# Nhật ký quyết định

> Chỉ Quân ghi. Mới nhất ở trên. Mỗi quyết định Quân (hoặc Dũng) tự chốt ngoài cổng PO đều có một mục ở đây; quyết định của PO ghi người quyết = "Lang (PO)". Quyết định thiết kế lớn vẫn phải được phản ánh vào `docs/DESIGN-*.md` (§ "Các quyết định đã chốt") hoặc LLD tương ứng. Quy trình: `00_quan-ly/QUY-TRINH-PO.md`.

> **Dự án này tách từ repo `ccplatform` ngày 30/12/2026.** Các mã QĐ-001 đến QĐ-077 và Q-001 đến Q-015 còn được nhắc trong quy trình, prompt đội ngũ và tài liệu thiết kế là quyết định của dự án `ccplatform`; nội dung đầy đủ nằm ở `00_quan-ly/quyet-dinh.md` và `CAN-PO-CHOT.md` của repo đó, các báo cáo `docs/BAO-CAO-*.md` được nhắc cũng nằm ở đó. Quyết định của dự án này đánh số tiếp từ **QĐ-101**, câu hỏi cho PO từ **Q-101**.

**Mẫu một mục:**
```
### QĐ-101 — <tiêu đề> — dd/mm/yyyy
- **Người quyết:** Quân | Dũng | Lang (PO)
- **Quyết định:** …
- **Lý do và căn cứ:** … (file/dòng, LLD, kết quả test)
- **Đã cân nhắc:** (a) … (b) …
- **Ảnh hưởng:** module/file/nhánh nào
- **Đảo ngược được không:** có/không; nếu đổi thì phải sửa …
- **Bên không đồng ý:** <vai> — <ý kiến tóm tắt> (nếu có)
```

---

### QĐ-115 — Q-103: làm khung kênh server xuống FPGA trước, từng lệnh bàn với đội FPGA sau — 31/12/2026
- **Người quyết:** Lang (PO): "ban đầu chúng ta làm khung đã nhé, sau này từng lệnh cụ thể chúng ta sẽ thảo luận với đội fpga sau. Theo tôi được biết các lệnh chỉ là đơn giản ghi vào memory là trả về OK luôn".
- **Quyết định:** duyệt hướng của `docs/DE-XUAT-KT-kenh-fpga.md` bản 2.1 để làm **khung** (bước 3a, mức M4 làm như M3): `TidTable` theo kênh, `DeviceHwMsg`, `DeviceLink`, responder gửi thật, mục `[device]` (mặc định tắt trả FAIL, `simulate`, `enabled`), test bằng `IEndpoint` giả. Không chờ trả lời của bên FPGA mới code khung (thay câu "3a chưa code cho tới khi có trả lời câu 5 và câu 4" của đề xuất).
- **Để sau, bàn với đội FPGA từng lệnh:** dạng VALUE và dạng trả lời của từng lệnh (kể cả `TAG, LENGTH, VALUE` hay không), hạn chờ từng lệnh, kênh vật lý và khung GFP (bước 3b). Khung phải để phần đóng và mở bản tin của từng lệnh ở một chỗ thay được mà không đụng `DeviceLink`.
- **Sự thật Lang cho biết ("theo tôi được biết", chưa có xác nhận của đội FPGA):** lệnh chỉ ghi vào bộ nhớ rồi trả OK ngay.
- **Quân hiểu từ lời Lang [GIẢ ĐỊNH của Quân, Lang nói khác thì sửa]:** (1) FPGA bận thì FAIL ngay, không làm hàng chờ 1 s: lệnh trả OK ngay nên hiếm khi bận; (2) bỏ các phần thêm so với QĐ-032 (luồng nhận riêng, chia/ghép mảnh, heartbeat FPGA, tin FPGA tự gửi): "khung" là phần tối thiểu; (3) trong khung, trả lời của FPGA cho lệnh ghi được coi là OK khi đúng TAG, lệnh đọc trả dữ liệu thô chờ bàn từng lệnh.
- **Chưa quyết (G5), không chặn khung:** hai rủi ro ở điểm (3) của Q-103 (gói UDP giả reset/xóa flash khi chưa xác thực client; ghép nhầm trả lời trễ). `[device]` mặc định tắt nên khung không đưa byte nào xuống phần cứng; Lang phải chốt trước khi bật `enabled = true` với phần cứng thật (Q-104).
- **Ảnh hưởng:** `platform/command`, `messaging`, `worker/TidTable`, `server`, `cmdline`, `tests`; sau khi code: `ARCHITECTURE.md`, `DESIGN-worker-event.md`, đề xuất gốc theo §5.2 của đề xuất.
- **Đảo ngược được không:** có, `git revert` từng commit; `[device]` tắt thì hành vi chỉ khác ở chỗ lệnh thiết bị trả FAIL thay OK giả.

### QĐ-114 — Q-006: kênh xuống FPGA chở dạng phần cứng `TAG + VALUE + 0D 0A` — 31/12/2026
- **Người quyết:** Lang (PO): "Q-006 chỉ là binary thôi". Quân hỏi lại vì câu này khớp được nhiều phương án (bản tin nhị phân 14 byte; khối byte thô; dạng phần cứng); Lang chọn "Dạng phần cứng TAG + VALUE + 0D 0A".
- **Quyết định:** phương án (B) của Q-006 điểm (1): trên kênh server xuống FPGA, server đóng format phần cứng `TAG + VALUE + 0D 0A`, đặt trong khung GFP. Bản tin 14 byte với trường rời chỉ dùng giữa client và server (QĐ-034 của `ccplatform`).
- **Hệ quả:** TID không tới FPGA; `TidTable` và luật "reply đúng kênh" nằm ở server. Bước 3a, 3b của bản tin thiết bị phải có đề xuất sửa `docs/DE-XUAT-KT-ban-tin-thiet-bi.md` (G2 a, qua phản biện chéo QĐ-113) trước khi viết LLD.
- **Còn mở:** hạn chờ lệnh thiết bị phía FPGA (1 s / 5 s / 15 s), mục C của hộp thư. Các điểm (2)–(5) của Q-006 là giả định của code bước 2 đã có, Lang chưa nói khác.
- **Đảo ngược được không:** có, trước khi bước 3a được code.

### QĐ-113 — Yêu cầu và thiết kế phải qua phản biện chéo của ít nhất hai người trước khi lên Quân — 31/12/2026
- **Người quyết:** Lang (PO): "về phân tích yêu cầu và thiết kế tôi nghĩ cần phải có ít nhất 2 người trong đội biết về nghiệp vụ và kỹ thuật review và phản biện với nhau trước khi đưa lên Lead hoặc PM nhé. Hãy tổ chức đội như thế".
- **Quyết định:** tài liệu `YEU-CAU`, đề xuất KT, HLD, LLD chỉ tới Quân sau khi tác giả và ít nhất một người phản biện khác góc đã phản biện với nhau, đủ cả góc nghiệp vụ và góc kỹ thuật. Cặp (Quân lập, `QUY-TRINH-PO.md` §3.9): `YEU-CAU` Thảo viết, Dũng phản biện (M3, M4 thêm Lan); đề xuất KT, HLD Dũng viết, Thảo và Tú phản biện; LLD Lan viết, Thảo và Dũng phản biện (M3, M4 thêm Tú). Tài liệu phải có mục "Phản biện chéo"; thiếu thì Quân trả lại. Trong vòng này Quân chỉ chuyển thư.
- **Lý do và căn cứ:** lời Lang. Ví dụ cùng ngày: đề xuất `DE-XUAT-KT-client-perf.md` chỉ qua Tú (góc kỹ thuật), khuyến nghị lấy N mẫu ở `cmdline`; Lang chốt ngược lại là giữ một bản tin (QĐ-111). Một người phản biện góc nghiệp vụ sẽ hỏi "Lang có cần số mẫu không" trước khi trình.
- **[GIẢ ĐỊNH của Quân]:** "ít nhất 2 người" tính cả tác giả; một vòng, vòng hai chỉ khi còn điểm mức Cao (giữ QĐ-051); M0, M1 không có tài liệu loại này nên không áp dụng. Lang sửa được.
- **Ảnh hưởng:** `QUY-TRINH-PO.md` §3.9 (mới), `AGENTS.md` §5, `_chung.md`, prompt của Quân, Thảo, Dũng, Lan, Tú và file agent sinh ra. Thay bước "Tú review đề xuất" đơn lẻ ở §3.4 bằng vòng có thêm Thảo.
- **Đảo ngược được không:** có.

### QĐ-112 — Làm nốt hai điểm về performance ở `cmdline` và API — 31/12/2026
- **Người quyết:** Lang (PO): "làm nốt đi nhé" (hai điểm còn lại nêu ở QĐ-111).
- **Quyết định:** (1) mục 19 của `cmdline` in thêm số thứ tự lượt đo, tuổi mẫu, chu kỳ đo của server; (2) `nemgmt_perf_t` thêm ở cuối danh sách counter tổng quát (id, giá trị), các trường cũ giữ nguyên. Bản tin và phía server không đổi (QĐ-111).
- **Mức:** M3 (Quân): nhỏ nhưng sửa header công khai. Long code, Tú và Dũng review, Vân chạy asan/tsan.
- **Đảo ngược được không:** có.

### QĐ-111 — Client thu thập performance: giữ nguyên một bản tin, server trả lượt mới nhất — 31/12/2026
- **Người quyết:** Lang (PO), trả lời Q-102: "ý kiến tôi thế này, chỉ có một bản tin yêu cầu performance thôi, không cần số mẫu. Server nhận được trả về dữ liệu chu kỳ thu thập mới nhất".
- **Quyết định:** Phương án (a) của `docs/DE-XUAT-KT-client-perf.md`: chỉ một bản tin yêu cầu performance, không có số mẫu hay chu kỳ ở phía hỏi; server trả dữ liệu của lượt thu thập mới nhất. Không làm (b) lấy N mẫu ở `cmdline`, (c) hàm API hỏi định kỳ, (d) giữ lịch sử ở client, (e) bản tin đọc lịch sử.
- **Lý do và căn cứ:** đây là cách đang chạy: `PERF_GET` 0x1301/0x2301, `PerfQueryCommand` lấy `latest()` của `PerformanceMgmt` (`docs/ARCHITECTURE.md` §4.10); app `client`, `NEMGMT_API_getPerformance` và `cmdline` mục 19 đều dùng bản tin này. Không đổi code.
- **Ảnh hưởng:** không có thay đổi code. Hai điểm Dũng và Tú thấy khi đọc code, chưa làm, chờ Lang nếu muốn: dòng in của `cmdline` mục 19 bỏ mất số thứ tự lượt và tuổi mẫu dù API đã trả; API chỉ nhận ba counter cố định.
- **Đảo ngược được không:** có.

### QĐ-110 — Rule thiết kế và code: kế thừa tối đa; `cmdline` giữ như hiện tại — 31/12/2026
- **Người quyết:** Lang (PO): "Bạn nên thêm một rule trong thiết kế và code để dùng từ nay về sau nhé: Kế thừa tối đa các hàm, luồng và các cấu trúc dữ liệu, các dữ liệu có sẵn, hạn chế thêm mới luồng, hàm và kiểu dữ liệu mới, biến toàn cục mới". Về `cmdline` dài hơn reference: "để thế cũng được nhé".
- **Quyết định:** (1) Rule "Kế thừa tối đa" áp dụng cho mọi thiết kế và code từ nay: dùng lại hàm, luồng, cấu trúc dữ liệu và dữ liệu có sẵn; hạn chế thêm luồng, hàm, kiểu dữ liệu, biến toàn cục mới. (2) `cmdline` giữ nguyên như QĐ-108, không viết lại cho giống hẳn reference.
- **Cách áp dụng (Quân lập, Lang sửa được):** [GIẢ ĐỊNH của Quân] tài liệu thiết kế có mục "Kế thừa và thêm mới" (cái dùng lại; từng luồng, kiểu dữ liệu, biến toàn cục, hàm công khai thêm mới kèm lý do); reviewer coi cái thêm mới không có lý do hoặc trùng việc với cái có sẵn là một phát hiện.
- **Ảnh hưởng:** `AGENTS.md` §3, `00_quan-ly/doi-ngu/_chung.md`, `QUY-TRINH-PO.md` §3.6, prompt của Dũng, Lan, Tú (và file agent sinh ra). Tài liệu đầu tiên áp dụng: `docs/DE-XUAT-KT-client-perf.md` (thu thập performance phía client, Dũng đang viết).
- **Đảo ngược được không:** có.

### QĐ-109 — Menu dài in thành hai cột — 31/12/2026
- **Người quyết:** Lang (PO): "in menu thành hai cột cho vừa terminal 24 dòng" (sau khi duyệt QĐ-108; đóng phát hiện D1 của Dũng).
- **Quyết định:** `nemgmt_shell_dump` in hai cột, xếp theo cột, khi có hơn 10 dòng được hiện. **Quân quyết kèm theo:** ngưỡng 10 và giữ một cột cho menu ngắn như reference [GIẢ ĐỊNH, đã báo Lang]. Mức M1: Long code và chạy các ca của chức năng, Quân đọc diff.
- **Ảnh hưởng:** `platform/shell/nemgmt_shell.cpp` (commit `63efb42`); menu `cmdline` còn 14 dòng. Số lệnh không đổi. Bề rộng cột tính theo byte: mô tả có dấu tiếng Việt sẽ lệch cột.
- **Kiểm chứng:** Long, plain: 11 ca `shell_*` đạt, `cmdline_run.sh` 17/17. Asan, tsan, đủ bộ chưa chạy lại sau thay đổi này.
- **Đảo ngược được không:** có.

### QĐ-108 — Duyệt cuối (G7) `platform/shell` và `cmdline` một menu — 31/12/2026
- **Người quyết:** Lang (PO): "duyệt chức năng shell và cmdline".
- **Quyết định:** module `platform/shell` và `cmdline` viết lại theo `reference/cmdline` với một menu (QĐ-106, QĐ-107) là xong. Commit `9930f6f..879f278` trên `main`.
- **Lý do và căn cứ:** `CAN-PO-CHOT.md` mục B (31/12/2026); `docs/BAO-CAO-buoc-shell-cmdline.md`; review Tú và Dũng đạt.
- **Ảnh hưởng:** không đổi code. Còn mở, không thuộc phần đã duyệt: Ctrl-C trên terminal thật, bitbake, hai board (việc của Lang); D1 menu 26 dòng trên terminal 24 dòng (giữ nguyên, Lang chưa yêu cầu sửa); header shell chưa cài qua `nemgmt.bb`.
- **Đảo ngược được không:** có; commit sửa tiếp trên `main` hoặc `git revert`.

### QĐ-107 — `cmdline` chỉ có một menu cho tất cả các lệnh — 31/12/2026
- **Người quyết:** Lang (PO): "tôi nghĩ bạn làm một menu thôi cho tất cả các lệnh" (nói khi Long đang code theo QĐ-106).
- **Quyết định:** `cmdline` có một bảng lệnh duy nhất: 21 lệnh theo thứ tự nhóm cũ và `Quit` là số 22; không còn menu con. `platform/shell` vẫn hỗ trợ menu con cho app khác.
- **Quân quyết kèm theo:** chỉ `menu.cpp`, `menu.h` đổi tên thành `nemgmt_main_menu.cpp`, `nemgmt_main_menu.h` (`git mv`); bốn file `cmd_*.cpp` giữ tên và giữ handler; không tạo `nemgmt_sub_menu_*`. Mô tả từng dòng tự đủ nghĩa (`GPIO set`, `Read flash id`, `Reset device`...).
- **Thay:** phần chia menu con và bảng đổi tên sáu file của `docs/LLD-shell-cmdline.md` bản đầu (`9930f6f`); Dũng sửa LLD cho khớp.
- **Ảnh hưởng:** `cmdline/nemgmt_main_menu.cpp`, `tests/cmdline_run.sh` (commit `d42aac5`). Số menu đổi hết: script nào đưa lệnh qua pipe theo số cũ sẽ chạy sai lệnh (ví dụ `2` trước mở menu GPIO, nay là Close server).
- **Đảo ngược được không:** có; shell còn hỗ trợ menu con.

### QĐ-106 — Viết lại `cmdline` theo `reference/cmdline`, bộ khung menu `shell` đặt trong `platform/shell/` — 31/12/2026
- **Người quyết:** Lang (PO): "tôi muốn bạn code đúng cmdline trong reference", "tôi muốn bạn đặt shell trong thư mục platform để code như cmdline trong reference để cho ngắn gọn và kế thừa". Lang đưa thêm `reference/shell/` (lúc làm QĐ-102 chưa có).
- **Quyết định:** (1) thêm module `platform/shell/` (bộ khung menu theo `reference/shell`: bảng lệnh, prompt, vòng lặp theo con trỏ prompt), gom vào `libnemgmt.a` (G2 a: Lang chốt trực tiếp, không qua đề xuất KT riêng); (2) `cmdline/` viết lại theo cấu trúc và hiển thị của `reference/cmdline`: `main` lặp theo prompt, menu chính, mỗi menu con một file với bảng lệnh và handler, tiêu đề `****`, số `01.`, dấu nhắc `Input: `, mục cuối `Back`/`Quit`; (3) giữ phần đọc an toàn hiện có (Ctrl-C, hết đầu vào, dòng quá dài, thoát sạch), không chép `fgets` chặn; (4) tên theo tiền tố `nemgmt_`, không giữ `sdk_`.
- **Thay:** câu "chỉ lấy ý tưởng cấu trúc, không chép code hay tên" ở `docs/DE-XUAT-KT-api-cmdline.md` §1 (phần về `cmdline`) và phần menu tự viết của `cmdline/` đã duyệt ở QĐ-105. API `platform/api` và header `include/nemgmt_*.h` không đổi.
- **Đã cân nhắc:** shell trong `cmdline/` (khuyến nghị của Quân: giữ `cmdline` chỉ phụ thuộc API công khai); giống hẳn kể cả `fgets`; giữ tên `sdk_`.
- **Ảnh hưởng:** `platform/shell/` mới, `platform/Makefile`, `cmdline/` viết lại, `tests/cmdline_run.sh`, ca test mới cho shell, `docs/ARCHITECTURE.md` §4.12 và `docs/LLD-api-cmdline.md`. Mức: M4 (Lang đã chốt điểm kiến trúc), phần code làm như M3.
- **Reference còn thiếu (không chặn):** `sdk_platform.h` (sáu file của `reference/` include), `platform.inc` và `Makefile.inc` của SDK mẫu, các thư mục `command/ session/ codec/ json/ log/ utils/ jni/` mà `reference/api` include.
- **Đảo ngược được không:** có; `git revert` các commit của việc này.

### QĐ-105 — Duyệt cuối (G7) chức năng API thư viện và `cmdline` — 31/12/2026
- **Người quyết:** Lang (PO): "duyệt chức năng API và cmdline".
- **Quyết định:** chức năng API thư viện `platform/api`, header công khai `include/nemgmt_*.h`, app `cmdline/`, mục `[network]` và lọc IP nguồn, gói `nemgmt-cmdline` trong `nemgmt.bb` (QĐ-102) là xong. Commit `53bf953..ce817c9` trên `main`.
- **Lý do và căn cứ:** `CAN-PO-CHOT.md` mục B (30/12/2026); `docs/BAO-CAO-buoc-api-cmdline.md`; review Tú và Dũng đạt.
- **Ảnh hưởng:** không đổi code. Còn mở sau khi duyệt, không thuộc phần đã duyệt: chưa chạy bitbake với recipe mới, chưa chạy trên hai board thật (việc của Lang, `CAN-PO-CHOT.md` mục C); xác thực trước khi nối phần cứng thật hoặc kho firmware thật (điều kiện của QĐ-102); backlog X38, X39, X40.
- **Đảo ngược được không:** có; Lang yêu cầu sửa thì commit sửa tiếp trên `main` hoặc `git revert`.

### QĐ-104 — Không xếp được việc đọc ảnh firmware là `Internal`, không phải `ImageError` — 30/12/2026
- **Người quyết:** Dũng (trọng tài kỹ thuật), theo phát hiện A1 của Tú khi review bước 2b; thay phán quyết đầu của chính Dũng (giữ việc đổi mã ở tầng `api`).
- **Quyết định:** `FwUpdateCommand` báo `Internal` khi `runBlocking` trả 0 (pool đã dừng lúc `Shutdown()`, đầy, hoặc không có). Tầng `api` bỏ nhánh riêng "đang dừng + `ImageError`"; luật sẵn có "`Internal` khi đang dừng thành `NEMGMT_ERR_CANCELLED`" lo trường hợp hủy lúc `deinit`. Đọc lỗi và đọc quá hạn vẫn là `ImageError`.
- **Lý do và căn cứ:** lúc đó chưa ai mở file ảnh, trái định nghĩa `ImageError` ("the image file cannot be used"); không cần thêm API vào `Context`/`Worker`; ảnh hỏng thật đúng lúc `deinit` vẫn báo đúng; pool đầy không còn bị báo nhầm thành ảnh hỏng. Commit `5459eaf` (ca `fw2_client_load_not_queued` đỏ trên code cũ), `d394304`.
- **Đã cân nhắc:** (a) giữ đổi mã ở tầng `api`: ảnh hỏng thật lúc `deinit` bị báo "bị hủy"; (b) cho command tự biết hệ thống đang tắt: phải chạm lõi worker.
- **Ảnh hưởng:** `client --fw` thoát mã 2 thay vì 1 khi pool từ chối việc đọc ảnh; `docs/LLD-fw-update-v2-client.md` sửa ba chỗ (`4f168b7`). Không phải thay đổi kiến trúc: `ARCHITECTURE.md`, `DESIGN-*.md` không ghi nghĩa hai mã này.
- **Đảo ngược được không:** có; đổi lại một dòng trong `FwUpdateCommand.cpp` và khôi phục nhánh ở `ApiQuery.cpp`.

### QĐ-103 — Cách làm việc API và `cmdline`: mức M3 sau khi Lang duyệt, dev viết test của bước mình — 30/12/2026
- **Người quyết:** Quân.
- **Quyết định:** (1) Sau khi Lang duyệt đề xuất (QĐ-102), phần code làm ở mức M3: LLD đầy đủ Dũng duyệt, Tú và Dũng review code, asan và tsan 5 lượt trên các ca của chức năng, đủ bộ một lượt cuối. (2) Hưng và Long viết luôn ca test của bước mình; Vân soát test theo LLD và chạy đủ bộ ở bước cuối. (3) Hai dev làm song song trên cùng cây `main` với thư mục build và dải cổng riêng (`tb-hung` 25000, `tb-long` 26000, `tb-van` 27000). (4) Kịch bản app thật chạy trong network namespace riêng (`unshare -rn`) khi cổng 3388 của máy đang bận, không dừng tiến trình của người khác.
- **Lý do và căn cứ:** (2) khác `QUY-TRINH-PO.md` §4 điểm 4 (Vân viết test cùng lúc dev code): ba người cùng sửa một cây làm việc dễ giẫm nhau, và `tests/Makefile` tự gom `*_test.cpp`. Bù lại bằng lượt soát độc lập của Vân (`docs/BAO-CAO-buoc-api-cmdline.md`, phát hiện V1–V7) và review test của Tú ở từng bước.
- **Đã cân nhắc:** Vân viết test song song trong cùng cây (đúng quy trình, rủi ro giẫm file); dùng checkout thứ hai (tốn thời gian build lại từ đầu trên `/mnt/c`).
- **Ảnh hưởng:** chỉ việc này. Lang nói khác thì các việc sau làm lại theo §4.
- **Đảo ngược được không:** có.

### QĐ-102 — Duyệt đề xuất API thư viện, header công khai, app `cmdline`; mở cổng ra mạng (Q-101) — 30/12/2026
- **Người quyết:** Lang (PO): "duyệt, chọn khuyến nghị cả sáu câu, mạng riêng, IP cố định". Trước đó cùng ngày: "cmdline chạy trên board khác server nên cần có cấu hình ip, port của server như trong client nhé".
- **Quyết định:** Duyệt `docs/DE-XUAT-KT-api-cmdline.md`, phương án A. Sáu câu ở §8 đều chọn (a): (1) API C + callback; (2) tên hàm `NEMGMT_API_*`; (3) đợt đầu đủ lệnh ở §1.2, gồm 13 lệnh thiết bị chưa có command phía client; (4) `client/` giữ cách viết, thêm đọc `[network]`; (5) bản PetaLinux có `nemgmt-cmdline` là gói riêng, header ở gói `-dev`; (6, G5) mở cổng ra ngoài `127.0.0.1`, chấp nhận bốn rủi ro còn lại ở §6.3 kèm năm biện pháp bắt buộc (danh sách IP bắt buộc khi nghe ngoài loopback; lọc có hiệu lực trước khi mở cổng; phía client chặn hết khi chưa có peer; nâng cấp firmware qua mạng phải bật riêng; khóa lạ trong `[network]` là lỗi).
- **Sự thật Lang xác nhận:** hai board nằm trên mạng riêng, IP cố định.
- **Điều kiện kèm theo (từ khuyến nghị Lang đã chọn):** phải có xác thực trước khi nối phần cứng thật hoặc dùng kho firmware thật; ghi thành điều kiện dừng ở `ARCHITECTURE.md` §4.9. Xác thực gói kèm chống phát lại, mã hóa, chữ ký ảnh firmware là đề xuất riêng, chưa làm.
- **Lý do và căn cứ:** đề xuất của Dũng; Tú review ba lượt, F1–F27, không còn phát hiện Cao hay TB chưa xử lý (§9 của đề xuất).
- **Đã cân nhắc:** (B) API C++ mỏng; (C) không làm; câu 6 (b) danh sách IP chỉ cảnh báo, (c) làm xác thực xong mới mở.
- **Ảnh hưởng:** module mới `platform/api`, app mới `cmdline/`, header mới trong `include/`, 2 command mới trong `platform/command`, `MessageRouter` lọc IP nguồn, `server` và `client` đọc `[network]`, `platform/Makefile`, Makefile gốc, `tests/Makefile`, `nemgmt.bb`. Mức phần code: làm như M3. Ước khoảng 3050 dòng kể cả test, khoảng 44 ca test.
- **Còn mở:** [CẦN XÁC NHẬN] hạn chờ 1 s, 5 s, 15 s của lệnh thiết bị phía FPGA (Lang chưa trả lời; giữ giá trị hiện có trong code).
- **Đảo ngược được không:** có trước khi phát hành header công khai; sau đó đổi API là G2.

### QĐ-101 — Tách thành dự án mới: bỏ git cũ, bỏ MQTT/oneM2M/REST — 30/12/2026
- **Người quyết:** Lang (PO): "tôi muốn folder hiện tại là để tạo một git mới cho source code project mới nên bạn hãy xóa những gì liên quan đến git cũ và những thành phần ko dùng nữa nhé, ví dụ những gì liên quan đến mqtt, restapi"; chọn thêm: xóa file build và chỉ mục, xóa `yocto/`; giữ quy trình và xóa lịch sử; `git init` và commit đầu.
- **Quyết định:** Xóa `.git` cũ và tạo repo mới (không remote). Xóa `platform/mqtt`, `mqtt_bk`, `mqttclient`, `mqttm2mmessage`, `mqttsession`, `restapi`, `restclient`; `thirdparty/mqtt-c`, `thirdparty/mongoose`, `thirdparty/include/httplib.h`; app `cmdline/`, `mqttclient/`; `yocto/`; file build và chỉ mục. Bỏ cờ `CCPLATFORM_NO_MQTT` và khối include tương ứng trong `ccplatform.h`. Giữ `platform/json`. App `m2m/` lúc đầu giữ, sau đó Lang yêu cầu xóa cùng ngày ("xóa luôn app m2m"). Xóa lịch sử quản lý của dự án cũ (quyết định, phiếu, log, báo cáo bước, báo cáo review); giữ quy trình, prompt đội ngũ, script, `ARCHITECTURE`, `DESIGN`, LLD và các đề xuất kiến trúc (tài liệu thiết kế còn dẫn tới chúng).
- **Lý do và căn cứ:** lời Lang. Repo `ccplatform` gốc còn nguyên toàn bộ lịch sử (cùng commit `71a1d5f`, đã push).
- **Ảnh hưởng:** kiến trúc mức hệ thống (bỏ thành phần, đổi `SUBDIRS`, bỏ thư viện ngoài): Lang yêu cầu trực tiếp.
- **Đảo ngược được không:** có, chép lại từ repo `ccplatform`.
