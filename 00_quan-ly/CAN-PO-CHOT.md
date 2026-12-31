# Cần PO chốt — hộp thư của Lang

> Chỉ Quân sửa file này (trừ ô "Quyết định của Lang" và cột "Duyệt?" do Lang điền). Quy trình: `00_quan-ly/QUY-TRINH-PO.md`. Gõ `/po-chot` để Quân tóm tắt và xử lý câu trả lời.

**Cập nhật:** 30/12/2026 — dự án tách từ `ccplatform` (QĐ-101); hộp thư bắt đầu lại, câu hỏi đánh số từ Q-101.
**Tóm tắt (31/12/2026):** 1 câu hỏi: Q-104 (rủi ro trước khi bật phần cứng thật, không chặn) · 0 chức năng chờ duyệt · 5 việc Lang tự làm (mục C).

---

## A. Câu hỏi chờ Lang chốt
*(Chỉ các điểm thuộc cổng G1–G7. Việc không bị chặn vẫn chạy tiếp.)*

### Q-104 — Trước khi bật lệnh thiết bị với phần cứng thật: hai rủi ro (G5)
- Không chặn việc làm khung (QĐ-115): `[device]` mặc định tắt, không byte nào xuống phần cứng. Phải chốt trước khi đặt `enabled = true` trên board.
- **(a)** Server chưa xác thực client: một gói UDP giả là đủ để reset FPGA hoặc xóa flash. **Đề xuất: chấp nhận trên mạng riêng**, mở ra mạng phải bật `allow_network`.
- **(b)** FPGA trả lời trễ quá hạn chờ cộng 1 s thì một lệnh có thể nhận nhầm OK của lệnh trước, có thể lặp lại. **Đề xuất: chấp nhận sau khi đội FPGA xác nhận độ trễ xấu nhất.**
- Căn cứ: `docs/DE-XUAT-KT-kenh-fpga.md` §5.3, §3.3.
- **Quyết định của Lang:**

---

## B. Chức năng chờ duyệt cuối (G7)
| # | Chức năng | Commit trên `main` | Báo cáo | Kiểm thử, review | Điểm cần lưu ý | Duyệt? |
|---|---|---|---|---|---|---|
| | (không có) | | | | | |

---

## C. Việc cần Lang tự làm
- Thêm remote và push repo mới (cổng G3): đội không làm.
- Build lại trên server: chép cây nguồn rồi `petalinux-build -c nemgmt -x cleansstate` và `petalinux-build -c nemgmt`; thêm `IMAGE_INSTALL:append = " nemgmt-cmdline"` nếu muốn app menu trong image. Báo lại nếu còn cảnh báo `buildpaths`.
- Chạy thử trên hai board: `server.ini` với `[network] local_ip`, `allowed_clients`; board kia `nemgmt-cmdline -c /etc/nemgmt/cmdline.ini` với `local_ip`, `server_ip`.
- Hạn chờ lệnh thiết bị phía FPGA (1 s thường, 5 s ghi flash và đọc GPIO, 15 s reset): xác nhận hoặc cho số đúng.
- Bàn với đội FPGA từng lệnh (QĐ-115), danh sách câu hỏi ở §6 của `docs/DE-XUAT-KT-kenh-fpga.md`: (4) nối bằng gì, ai đóng SOF/checksum/CRC, khung tối đa, callback trên thread nào, gửi có chặn không; (5) `TAG + VALUE + 0D 0A` hay `TAG, LENGTH, VALUE`, dạng trả lời của từng lệnh; (6) mỗi lệnh mất tối đa bao lâu, sau reset link rớt bao lâu; (7) bao giờ có board hoặc mô phỏng.

---

## D. Đã chốt (mới nhất ở trên)

### Q-103 — Kênh server xuống FPGA (G2 a): **làm khung trước, từng lệnh bàn với đội FPGA sau**, 31/12/2026 → QĐ-115
- Lang: "ban đầu chúng ta làm khung đã nhé, sau này từng lệnh cụ thể chúng ta sẽ thảo luận với đội fpga sau. Theo tôi được biết các lệnh chỉ là đơn giản ghi vào memory là trả về OK luôn".
- Quân hiểu [GIẢ ĐỊNH, Lang nói khác thì sửa]: bận thì FAIL ngay; bỏ các phần thêm so với QĐ-032; trong khung, lệnh ghi coi là OK khi FPGA trả đúng TAG. Hai rủi ro bảo mật tách sang Q-104.

### Q-006 (mang sang) — Kênh xuống FPGA chở gì (G2 a): **(B) dạng phần cứng `TAG + VALUE + 0D 0A`**, 31/12/2026 → QĐ-114
- Lang: "Q-006 chỉ là binary thôi"; Quân hỏi lại ba dạng, Lang chọn "Dạng phần cứng TAG + VALUE + 0D 0A".
- Hệ quả: server đóng format phần cứng, đặt trong khung GFP; TID không tới FPGA. Bước 3a, 3b cần đề xuất sửa `docs/DE-XUAT-KT-ban-tin-thiet-bi.md` trước khi viết LLD.

### Q-102 — Client thu thập performance: **giữ nguyên (phương án a)**, 31/12/2026 → QĐ-111
- Lang: "ý kiến tôi thế này, chỉ có một bản tin yêu cầu performance thôi, không cần số mẫu. Server nhận được trả về dữ liệu chu kỳ thu thập mới nhất".
- Đây đúng là cách đang chạy (`PERF_GET` 0x1301/0x2301, server trả bản chụp mới nhất). Không code thêm; đề xuất `docs/DE-XUAT-KT-client-perf.md` giữ làm tài liệu.

### G7 — `platform/shell` và `cmdline` một menu: **Duyệt**, 31/12/2026 → QĐ-108
- Lang: "duyệt chức năng shell và cmdline". Commit `9930f6f..879f278` trên `main`; báo cáo `docs/BAO-CAO-buoc-shell-cmdline.md`, thiết kế `docs/LLD-shell-cmdline.md` 1.1.
- Còn mở sau khi duyệt: Ctrl-C trên terminal thật, bitbake và hai board (mục C); menu 26 dòng trên terminal 24 dòng (D1, giữ nguyên); header shell chưa cài qua `nemgmt.bb`.

### G7 — Chức năng API thư viện và `cmdline`: **Duyệt**, 31/12/2026 → QĐ-105
- Lang: "duyệt chức năng API và cmdline". Commit `53bf953..ce817c9` trên `main`; báo cáo `docs/BAO-CAO-buoc-api-cmdline.md`, thiết kế `docs/LLD-api-cmdline.md` 1.2.
- Còn mở sau khi duyệt: bitbake với recipe mới và chạy trên hai board thật (mục C); xác thực trước khi nối phần cứng thật hoặc kho firmware thật (QĐ-102); backlog X38, X39, X40.

### Q-101 — Đề xuất `platform/api`, `include/`, `cmdline/` (G2 a, G5): **Duyệt**, 30/12/2026 → QĐ-102
- Lang: "duyệt, chọn khuyến nghị cả sáu câu, mạng riêng, IP cố định". Đề xuất: `docs/DE-XUAT-KT-api-cmdline.md` (§10).
- Còn mở: hạn chờ lệnh thiết bị phía FPGA (chưa trả lời).
