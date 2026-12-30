# Hồ sơ đội ngũ (nguồn duy nhất của prompt) — ccplatform

Mỗi file `<mã>.md` là prompt của một thành viên, viết trung lập với công cụ. `_chung.md` là quy tắc chung, được nối vào cuối prompt của mọi người.

| Mã | Tên | Nhóm | Vai | Chỉ đọc |
|---|---|---|---|---|
| quan | Quân | Quản trị dự án | Lead dự án / PM — chủ trì (mặc định) | không |
| thao | Thảo | Quản trị dự án | BA — phân tích yêu cầu | không |
| dung | Dũng | Dev | Tech lead / kiến trúc sư, trọng tài kỹ thuật | không |
| hung | Hưng | Dev | Dev lõi đồng thời | không |
| long | Long | Dev | Dev giao tiếp và tích hợp | không |
| van | Vân | QC | Kiểm thử, báo cáo bước, kiểm build | không |
| tu | Tú | QC | Reviewer độc lập: đồng thời + bảo mật | **có** |
| lan | Lan | Design | Thiết kế phần mềm: API, bản tin, LLD | không |

Model, runner và quyền chỉ đọc nằm ở `.cursor/team.json`. Sau khi sửa file ở đây hoặc `team.json`, chạy:
`powershell -ExecutionPolicy Bypass -File 00_quan-ly\scripts\sinh-agent.ps1`
Hướng dẫn: `00_quan-ly/HUONG-DAN.md`. Quy trình PO: `00_quan-ly/QUY-TRINH-PO.md`.
