---
name: giao-viec
description: "[Nội bộ của Quân] Chia một việc thành phiếu và giao cho thành viên bằng subagent trong Cursor; Lang thường dùng /yeu-cau"
---

<!-- FILE SINH TỰ ĐỘNG bởi 00_quan-ly/scripts/sinh-agent.ps1 từ .cursor/commands/giao-viec.md. ĐỪNG SỬA TRỰC TIẾP: sửa file nguồn rồi chạy lại script. -->

# /giao-viec <việc>

> **Công cụ nội bộ của Quân.** Lang là PO nên thường dùng `/yeu-cau` và `/po-chot`. Lệnh này chỉ làm riêng bước *phân rã và giao việc*.

Vai: **Quân** (`00_quan-ly/doi-ngu/quan.md`). Đọc trước: `AGENTS.md`, `00_quan-ly/QUY-TRINH-PO.md`, `phan-cong.md`. Trả lời tiếng Việt.

1. Diễn đạt lại việc trong 1–2 câu; ghi giả định vào `TRANG-THAI.md` nếu cần.
2. Xác định module/file bị ảnh hưởng và chủ của chúng (`phan-cong.md`).
3. Bảng việc: **# | Việc | R | C | Được sửa | Nhánh | Lệnh kiểm tra | Điều kiện xong | Song song được?**
4. Ghi vào `ke-hoach.md` ("Việc đang mở").
5. Lập phiếu `00_quan-ly/giao-viec/<yyyymmdd>-<nn>-<mã>.md` từ `_MAU.md` và **gọi subagent trong Cursor**: "Dùng subagent <mã> đọc phiếu <đường dẫn> và làm theo". Việc độc lập gọi song song (tối đa 3); không hai việc cùng sửa một file; hai việc cùng chạy test thì việc thứ hai đặt `CCTEST_PORT_BASE` cách ít nhất 1000 và không build cùng cấu hình cùng lúc trên một checkout (`AGENTS.md` §2, QĐ-056).
   (Muốn Lang duyệt trước rồi chạy từ cmd bằng Claude Code/Antigravity: dùng `/lap-phieu` thay lệnh này. `giao-viec.ps1` chỉ dùng khi Lang cho phép.)
6. Kết thúc: báo ngắn đã giao gì, cho ai, bước tiếp theo.

Không tự viết code trong lệnh này.
