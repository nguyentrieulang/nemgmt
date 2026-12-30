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
