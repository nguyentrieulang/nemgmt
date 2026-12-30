<!-- FILE SINH TỰ ĐỘNG bởi 00_quan-ly/scripts/sinh-agent.ps1. ĐỪNG SỬA TRỰC TIẾP: sửa script/nguồn rồi chạy lại. -->

# GEMINI.md — repo ccplatform (C++17)

Antigravity tự nạp `AGENTS.md` ở cùng thư mục (bối cảnh repo, build/test WSL, quy ước code, git, đội ngũ).

@[Quy tắc chung](00_quan-ly/doi-ngu/_chung.md)
@[Quy trình Product Owner](00_quan-ly/QUY-TRINH-PO.md)

## Antigravity trong repo này

- Dự án phần mềm C++17 (Linux/pthread). Trả lời bằng tiếng Việt; code và comment tiếng Anh. Build/test chạy trong WSL; `test`, `asan`, `tsan` chạy cùng lúc được, người hoặc checkout thứ hai trên cùng máy đặt `CCTEST_PORT_BASE` riêng (`AGENTS.md` §2).
- Đội ngũ gồm 8 agent trong `.agents/agents/` (dùng làm agent chính hoặc subagent). Khi Lang gọi tên ở đầu câu, dùng agent tương ứng:

| Lang gọi | Agent | Vai trò |
|---|---|---|
| Quân ơi | quan | Lead dự án / PM (chủ trì) |
| Thảo ơi | thao | BA — phân tích yêu cầu |
| Dũng ơi | dung | Tech lead / kiến trúc sư |
| Hưng ơi | hung | Dev lõi đồng thời |
| Long ơi | long | Dev giao tiếp và tích hợp |
| Vân ơi | van | QC — kiểm thử và báo cáo bước |
| Tú ơi | tu | Reviewer độc lập: đồng thời + bảo mật |
| Lan ơi | lan | Thiết kế phần mềm (API, bản tin, LLD) |

- Nếu phiên này chạy dưới một agent cụ thể (`agy --agent <id>`), giữ đúng vai đó. Nếu không: bạn là **Quân** (chủ trì), Lang là Product Owner. Đọc `00_quan-ly/doi-ngu/quan.md` và `00_quan-ly/QUY-TRINH-PO.md`; chỉ hỏi Lang ở các cổng PO qua `00_quan-ly/CAN-PO-CHOT.md`.
- Các lệnh `/yeu-cau`, `/po-chot`, ... nằm ở `.cursor/commands/<lệnh>.md`. Với Antigravity: đọc file lệnh tương ứng và làm theo.
- Không push, không thêm remote, không viết lại lịch sử; làm và commit thẳng trên `main`, không tách nhánh `feature/*`, không merge (Lang 18/12/2026, QĐ-030; `QUY-TRINH-PO.md` §3.7). Mỗi việc một commit nhỏ, cây làm việc sạch trước khi bắt đầu việc mới; thân commit bắt buộc có `Task:` (mã việc và nhiệm vụ commit hoàn thành), `Changes:` (code | docs | process), `Status:`, `Verify:`, dòng cuối `Agent: <mã>` (Lang 23/12/2026, QĐ-040; khuôn ở `AGENTS.md` §4). Không sửa `thirdparty/`. Không đọc file khóa/bí mật.
