# Cần PO chốt — hộp thư của Lang

> Chỉ Quân sửa file này (trừ ô "Quyết định của Lang" và cột "Duyệt?" do Lang điền). Quy trình: `00_quan-ly/QUY-TRINH-PO.md`. Gõ `/po-chot` để Quân tóm tắt và xử lý câu trả lời.

**Cập nhật:** 30/12/2026 — dự án tách từ `ccplatform` (QĐ-101); hộp thư bắt đầu lại, câu hỏi đánh số từ Q-101.
**Tóm tắt:** 1 câu hỏi mang sang (Q-006 của `ccplatform`, chờ thông tin FPGA) · 0 chức năng chờ duyệt · 1 việc Lang tự làm.

---

## A. Câu hỏi chờ Lang chốt
*(Chỉ các điểm thuộc cổng G1–G7. Việc không bị chặn vẫn chạy tiếp.)*

### Q-006 (mang sang từ `ccplatform`) — Kênh xuống FPGA chở gì (G2 a)
- Điểm (1) chặn LLD bước 3a của chức năng bản tin thiết bị. Lang 28/12/2026: chưa có thông tin phía FPGA.
- Nội dung đầy đủ của câu hỏi: `00_quan-ly/CAN-PO-CHOT.md` của repo `ccplatform`.
- **Quyết định của Lang:**

---

## B. Chức năng chờ duyệt cuối (G7)
| # | Chức năng | Commit trên `main` | Báo cáo | Kiểm thử, review | Điểm cần lưu ý | Duyệt? |
|---|---|---|---|---|---|---|
| 1 | API thư viện `platform/api`, header công khai `include/nemgmt_*.h`, app `cmdline/`, mục `[network]` và lọc IP nguồn, gói `nemgmt-cmdline` trong `nemgmt.bb` (QĐ-102) | `53bf953..ce817c9` (20 commit; code: `0b016c2` `c874354` `4b4bc82` `4274617` `02ba4f1` `c6d1b37` `153dcec` `581c752` `c666aae` `5459eaf` `d394304` `31d04a7` `6883e8b` `ce817c9`) | `docs/BAO-CAO-buoc-api-cmdline.md`; thiết kế `docs/LLD-api-cmdline.md` 1.2 (§8: bảng phát hiện review và commit đã đóng); `docs/ARCHITECTURE.md` §4.12 | Vân: `test` 385 passed, `asan` 385, `tsan` 385 × 5 lượt, `apps-check` và `make` gốc exit 0, `app_run.sh` 12/12 và `cmdline_run.sh` 11/11 ở ba cấu hình (tsan 5 lượt). Sau đó thêm 2 ca (`ce817c9`): Long chạy `test` 386 passed, hai kịch bản 12/12 ở ba cấu hình. Review code: Tú (đồng thời, bảo mật) và Dũng (thiết kế, layering) đều đạt, không còn phát hiện Cao hay TB mở | (1) **Chưa chạy bitbake** với recipe mới; chưa rõ `DEBUG_PREFIX_MAP` của PetaLinux có `-fmacro-prefix-map` không (thiếu thì còn cảnh báo `buildpaths`). (2) **Chưa chạy trên hai board thật**; server nên đặt `local_ip` là một địa chỉ cụ thể, không phải `0.0.0.0`. (3) Lọc IP không phải xác thực: điều kiện của QĐ-102 giữ nguyên. (4) Ba hành vi của `cmdline` chỉ kiểm bằng đọc code (backlog X38). (5) Dev viết test của bước mình, Vân soát sau (QĐ-103). (6) `client --fw` thoát mã 2 thay vì 1 khi không xếp được việc đọc ảnh (QĐ-104). (7) Asan/tsan của bộ test đơn vị chạy trên `3f7d8e2`; từ đó `platform/` không đổi | chờ Lang |

---

## C. Việc cần Lang tự làm
- Thêm remote và push repo mới (cổng G3): đội không làm.
- Build lại trên server: chép cây nguồn rồi `petalinux-build -c nemgmt -x cleansstate` và `petalinux-build -c nemgmt`; thêm `IMAGE_INSTALL:append = " nemgmt-cmdline"` nếu muốn app menu trong image. Báo lại nếu còn cảnh báo `buildpaths`.
- Chạy thử trên hai board: `server.ini` với `[network] local_ip`, `allowed_clients`; board kia `nemgmt-cmdline -c /etc/nemgmt/cmdline.ini` với `local_ip`, `server_ip`.
- Hạn chờ lệnh thiết bị phía FPGA (1 s thường, 5 s ghi flash và đọc GPIO, 15 s reset): xác nhận hoặc cho số đúng.

---

## D. Đã chốt (mới nhất ở trên)

### Q-101 — Đề xuất `platform/api`, `include/`, `cmdline/` (G2 a, G5): **Duyệt**, 30/12/2026 → QĐ-102
- Lang: "duyệt, chọn khuyến nghị cả sáu câu, mạng riêng, IP cố định". Đề xuất: `docs/DE-XUAT-KT-api-cmdline.md` (§10).
- Còn mở: hạn chờ lệnh thiết bị phía FPGA (chưa trả lời).
