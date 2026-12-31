# Đề xuất kiến trúc hệ thống: client thu thập performance của server

| | |
|---|---|
| Mã | KT-20261231-01 |
| Người viết | Dũng |
| Ngày | 31/12/2026 |
| Liên quan | Yêu cầu của Lang 31/12/2026; QĐ-110 (kế thừa tối đa); `docs/ARCHITECTURE.md` §4.10, §4.12; code nền `main` `90e3048` |
| Trạng thái | **Lang chốt 31/12/2026 (QĐ-111): phương án (a), giữ nguyên.** Một bản tin yêu cầu, không có số mẫu; server trả lượt thu thập mới nhất. Các phương án (b)–(e) không làm |

**Lang 31/12/2026:** "tôi chưa thấy phía client thu thập performance, bạn hãy thảo luận và đưa phương án triển khai nhé. Mô hình sẽ là client query server để lấy counter."

**Tóm tắt.** Đường client hỏi server để lấy counter đã có và đang chạy, nhưng khó thấy: app `client` hỏi định kỳ rồi chỉ ghi log, còn `cmdline` và API công khai chỉ hỏi từng lần. Khuyến nghị phương án (b): cho mục "Performance" của `cmdline` lấy nhiều mẫu theo chu kỳ, dùng nguyên hàm API đang có. Thư viện, API và bản tin không đổi. Nếu app ngoài cần thư viện tự hỏi định kỳ thay cho app thì chọn (c); thiết kế của (c) ở §3.2.

## 1. Bối cảnh

### 1.1 Hiện trạng

```mermaid
flowchart TB
  subgraph APP["Layer app"]
    CL["client<br/>hỏi định kỳ, in log rồi bỏ"]
    CM["cmdline, mục 19<br/>mỗi lần chọn hỏi một lần"]
    EX["app ngoài<br/>tự lặp nếu cần định kỳ"]
  end
  subgraph API["Layer platform/api"]
    GP["NEMGMT_API_getPerformance<br/>một lời gọi, một callback"]
  end
  subgraph CMD["Layer command, phía client"]
    PP["PerfPollCommand<br/>timer trên worker"]
    PG["PerfGetCommand<br/>hỏi một lần"]
  end
  subgraph SV["Tiến trình server"]
    Q["PerfQueryCommand"]
    M["PerformanceMgmt<br/>đo mỗi 30 s, giữ 16 lượt"]
  end
  CL --> PP
  CM --> GP
  EX --> GP
  GP --> PG
  PP <-->|"PERF_GET 0x1301 / 0x2301"| Q
  PG <-->|"PERF_GET 0x1301 / 0x2301"| Q
  Q -->|"latest()"| M
```

| Đường | Làm gì | Code |
|---|---|---|
| app `client` | hỏi ngay khi chạy rồi theo chu kỳ (mặc định 60 s, file mẫu `client.ini` đặt 10 s), in một dòng log mỗi lần | `client/client.cpp:215`–`230`, `:68`–`92` |
| API C | hỏi một lần, trả `nemgmt_perf_t` qua callback | `platform/api/ApiQuery.cpp:62`–`99` |
| `cmdline` mục 19 | gọi API trên, in hai dòng: kết quả lời gọi (`cmdline/app.cpp:133`), rồi số liệu | `cmdline/cmd_device.cpp:68`–`82` |

### 1.2 Còn thiếu

1. **`cmdline` và API không có hỏi định kỳ.** Người dùng phải chọn mục 19 từng lần; app ngoài phải tự lặp.
2. **Không nơi nào ở client giữ lại mẫu cũ.** `client` in xong là bỏ.
3. **`cmdline` không in số thứ tự, tuổi mẫu và chu kỳ đo của server**, dù API đã trả (`seq`, `age_ms`, `interval_ms`). Hỏi nhanh hơn chu kỳ đo của server thì nhận lại cùng một mẫu mà không biết.
4. **API chỉ trả ba counter cố định** (`include/nemgmt_api.h:134`–`145`). Bản tin và command đã mang danh sách (id, giá trị) tổng quát, nhưng counter thứ tư thêm ở server sẽ bị API bỏ qua.

### 1.3 Hình đích (phương án b)

```mermaid
flowchart TB
  subgraph APP["Layer app: cmdline"]
    H["Handler mục 19<br/>hỏi số mẫu và chu kỳ,<br/>lặp, in từng mẫu"]
    W["sendAndWait, waitEvent<br/>có sẵn"]
  end
  subgraph API["Layer platform/api, không đổi"]
    GP["NEMGMT_API_getPerformance"]
  end
  subgraph CMD["Layer command, không đổi"]
    PG["PerfGetCommand"]
  end
  subgraph SV["Server, không đổi"]
    Q["PerfQueryCommand"]
    M["PerformanceMgmt"]
  end
  H --> W
  H -->|"mỗi chu kỳ một lần"| GP
  GP --> PG
  PG <-->|"PERF_GET, định dạng cũ"| Q
  Q --> M
```

| Layer | Làm | Không làm |
|---|---|---|
| `cmdline` | quyết định lấy bao nhiêu mẫu, cách nhau bao lâu; chờ; in | không biết bản tin hay command |
| `platform/api` | đổi tay nắm, tạo command, đổi kết quả sang struct C | không đặt chu kỳ, không giữ mẫu |
| `command` | gửi một request, bỏ giá trị vô lý, trả một kết quả | không biết app hỏi bao nhiêu lần |
| `performancemgmt` (server) | đo và giữ số liệu | không biết ai hỏi |

### 1.4 Luồng chính (phương án b)

```mermaid
sequenceDiagram
  actor U as Người dùng
  participant H as cmdline, mục 19
  participant A as platform/api
  participant S as Server
  U->>H: 19, số mẫu N (1..1000), chu kỳ T giây nếu N > 1
  loop N lần
    H->>A: getPerformance
    A->>S: PERF_GET
    S-->>A: seq, tuổi mẫu, counter
    A-->>H: callback, nemgmt_perf_t
    H->>U: in một dòng: cpu, ram, seq, tuổi, chu kỳ đo
    H->>H: còn mẫu thì chờ T giây, Ctrl-C thì thoát
  end
  H->>U: về menu
```

- **Giới hạn:** N từ 1 đến 1000, T từ 1 đến 86400 giây. Cả hai đọc bằng `askInteger` có sẵn.
- **Chu kỳ** là T giây tính từ lúc in xong một mẫu tới lần hỏi sau. Sau mẫu cuối không chờ.
- **Chờ theo hạn tuyệt đối**, theo mẫu `waitNotify` (`cmdline/cmd_firmware.cpp:24`–`35`). Callback kết quả và notify firmware đều đánh thức `waitEvent`; khi đó gọi `printNotifies()` rồi chờ tiếp phần còn lại. Có tín hiệu thì gọi `interrupted(app)`.
- **Lỗi:** in mã lỗi rồi hỏi tiếp ở chu kỳ sau, trừ khi `app.stop` đã bật.
- **Mỗi mẫu một dòng:** vòng lặp dùng `sendAndWait` và tự in lỗi. N = 1 cũng vậy, nên dòng "result getPerformance" hiện nay không còn.
- **Dòng in:** mẫu có `seq` trùng mẫu trước được ghi là "mẫu cũ"; `seq` bằng 0 thì in là server chưa đo (chữ trên màn hình bằng tiếng Anh như các lệnh khác).

Trong lúc lấy mẫu, menu không nhận lệnh khác; Ctrl-C thoát app như ở mọi lệnh khác.

## 2. Vì sao xét theo quy trình kiến trúc

**Phương án khuyến nghị (b) không chạm mục nào của §3.4**, nên không ô nào được đánh dấu cho (b). Ô đánh dấu dưới đây là của các phương án ghi bên cạnh:

- [x] Ranh giới module/lớp: (d) thêm nơi giữ số liệu của server ở phía client
- [ ] Mô hình luồng/đồng thời: không phương án nào thêm luồng
- [ ] Mô hình tiến trình
- [ ] Cơ chế transport/IPC/messaging
- [x] Định dạng bản tin trên dây và giao thức: (e)
- [x] Thêm/bỏ/tách thành phần hoặc thư viện: (d)
- [ ] Cấu trúc build
- [x] Quyết định đã ghi trong tài liệu: (c), (d) sửa câu "Đúng một callback cho mỗi lời gọi" (`ARCHITECTURE.md` §4.12); (d) sửa thêm câu "Client không có module" (§4.10)

## 3. Các phương án

### 3.1 So sánh

| Phương án | Mô tả | Ưu | Nhược / rủi ro |
|---|---|---|---|
| (a) Giữ nguyên | chỉ hướng dẫn: chạy app `client` với `client.ini` mẫu là thấy một dòng `perf #` mỗi 10 s trên màn hình | không tốn gì | bốn điểm ở §1.2 còn nguyên |
| **(b) `cmdline` lấy nhiều mẫu** | mục 19 hỏi số mẫu và chu kỳ, lặp `getPerformance` | thấy được việc thu thập ngay; không đổi thư viện; khoảng 35 dòng | app ngoài vẫn tự lặp; mẫu chỉ nằm trên màn hình; đổi đầu vào của mục 19 (§5) |
| (c) API hỏi định kỳ | thêm một hàm công khai, dùng `PerfPollCommand` có sẵn, mỗi mẫu một callback | app ngoài không cần timer riêng; app tự giữ mẫu theo ý mình | thêm hàm công khai phải giữ lâu dài; callback nhiều lần là ngoại lệ của luật hiện tại; phải xử lý đóng peer khi đang hỏi |
| (d) = (c) + thư viện giữ N mẫu mỗi peer | app đọc lịch sử bằng một hàm nữa | app không phải tự lưu | thêm nơi giữ trạng thái, khóa, giới hạn bộ nhớ, luật xóa khi đóng peer |
| (e) Hỏi 16 lượt server đang giữ | thêm bản tin đọc `PerformanceMgmt::history()` | lấy được cả số liệu lúc client chưa chạy | đổi giao thức, sửa cả hai phía |

**Không dùng lại `PerformanceMgmt` ở client cho (d) được.** Lớp này là một bản tĩnh cho mỗi tiến trình, `Init` luôn tạo thread thu thập và gọi `ICounterSource::collect()` kiểu đồng bộ (`PerformanceMgmt.h:13`–`30`). Client cần nhiều peer và nhận kết quả bất đồng bộ qua worker. Ép dùng thì phải thêm một thread chỉ để chờ mạng, và module phải biết tới transport, trái §4.10.

### 3.2 Thiết kế của (c), để sẵn nếu Lang chọn

```c
/* cb runs for every sample, or with an error and NULL, until the peer is closed or the
 * library stops. cb NULL: stop. period_ms 0: 60 s; else 1000..86400000.
 * Release user only after NEMGMT_API_deinit returned NEMGMT_OK, never in cb. */
int NEMGMT_API_pollPerformance(nemgmt_peer_t peer, uint32_t period_ms, nemgmt_perf_cb cb, void* user);
```

- Mỗi peer tối đa một lượt hỏi định kỳ. `PeerEntry` (`ApiState.h:18`) giữ thêm một `CommandRef`, cạnh `heartbeat`.
- **Dừng command:** `PerfPollCommand` chỉ sống tới lúc tắt hệ thống (`PerfPollCommand.h:31`), và coi bản tin lạ là `BadReply` (`PerfPollCommand.cpp:80`–`83`). Phải nhận bản tin dừng trước phép kiểm đó, thêm hàm dừng như `stopHeartbeat`, và cho `create` trả `CommandRef` thay vì `bool`. Đổi tên `StopHeartbeat` thành bản tin dừng dùng chung, không thêm kiểu mới.
- **Gọi `pollPerformance` cùng lúc với `closePeer`:** giữ chỗ trong `PeerEntry` dưới khóa trước khi tạo command. Tạo xong thì kiểm lại peer còn `kOpen` rồi mới lưu `CommandRef`; không còn thì dừng command vừa tạo. Nếu không, command bị sót và app nhận lỗi quá hạn mãi.
- **`closePeer` dừng nửa chừng:** dừng việc hỏi trước, heartbeat sau. Heartbeat không dừng được thì peer mở lại và trả `BUSY` như hiện nay (`ApiPeer.cpp:123`–`126`), nhưng việc hỏi đã dừng. Phải xóa `CommandRef` đó và ghi rõ trong header.
- **Giải phóng `user`:** luật chung cho phép giải phóng ngay trong callback (`nemgmt_api.h:36`–`37`). Với callback nhiều lần, làm vậy là dùng vùng nhớ đã giải phóng. Hàm này cần ngoại lệ ghi trong header, như trên.
- **Kết thúc im lặng:** command tự dừng khi không đặt được timer (`PerfPollCommand.cpp:55`–`58`) và không có `onShutdown`. Phải báo app một lần cuối bằng mã lỗi ở cả hai trường hợp.
- Chu kỳ là tham số. API không đọc `[performance]`: hiện `init` bỏ qua mục này, đọc thêm thì một file ini đang chạy được có thể thành lỗi.

## 4. Khuyến nghị

**Chọn (b).** Mô hình Lang mô tả, client hỏi server để lấy counter, đã có đủ ở bản tin, command và API. Phần thiếu là chỗ người dùng thấy việc thu thập, và chỗ đó nằm ở app. (b) bù đúng phần này mà không thêm luồng, kiểu dữ liệu, biến toàn cục hay hàm công khai (QĐ-110).

(c) chỉ đáng làm khi có app ngoài cần. Hiện chưa có app nào trong repo cần nó, còn hàm công khai đã phát hành thì khó bỏ. Làm (b) trước không cản (c).

Điểm 4 ở §1.2 (counter tổng quát): để tới khi có counter thứ tư. Lúc đó thêm trường vào cuối `nemgmt_perf_t`, header đã cho phép và vẫn tương thích ngược.

### 4.1 Kế thừa và thêm mới (QĐ-110)

| | (b) khuyến nghị | (c) | (d), phần thêm so với (c) |
|---|---|---|---|
| Dùng lại | `getPerformance`, `PerfGetCommand`, `nemgmt_perf_t`, `onPerf`, `ResultSlot`, `sendAndWait`, `askInteger`, `Console::waitEvent`, `printNotifies`, cách chờ của `waitNotify` | `PerfPollCommand`, timer của worker, `nemgmt_perf_t`, `nemgmt_perf_cb`, `toResult`, `runCallback`, cách `openPeer`/`closePeer` giữ heartbeat | `nemgmt_perf_t` làm phần tử lịch sử |
| Luồng mới | 0 | 0 | 0 |
| Kiểu dữ liệu mới | 0 | 0 (thêm trường trong `PeerEntry`, đổi tên `StopHeartbeat`) | 1: bộ giữ mẫu theo peer |
| Biến toàn cục mới | 0 | 0 | 1, hoặc đặt trong `ApiState` |
| Hàm nội bộ mới | 1: in một mẫu | 2: hàm dừng, `onShutdown` của `PerfPollCommand`; `create` đổi kiểu trả về | chưa tính |
| Hàm công khai mới | 0 | 1: `getPerformance` chỉ trả đúng một callback, đổi nó sẽ phá app cũ | 1: hàm đọc lịch sử |
| Bản tin mới | 0 | 0 | 0 |

Hàm nội bộ của (b) tách từ phần in đang nằm trong handler, để vòng lặp gọi lại.

## 5. Ảnh hưởng

| | (b) | (c) |
|---|---|---|
| Code | `cmdline/cmd_device.cpp`, khoảng 35 dòng | `include/nemgmt_api.h`, `platform/api`, `platform/command`, `client/client.cpp`, khoảng 150 dòng |
| API công khai | không đổi | thêm một hàm, tương thích ngược, không đổi `struct_size` nào |
| Định dạng trên dây | không đổi | không đổi |
| Test mới | 2 ca trong `tests/cmdline_run.sh`; sửa đầu vào ca mục 19 (`:146`) | 10–12 ca: định kỳ, dừng, đóng peer, `deinit` khi đang hỏi, đóng peer trả `BUSY`, server tắt rồi bật, gọi hai lần, tham số sai |
| `ARCHITECTURE.md` | §4.10: câu "Hỏi một lần" ghi thêm `cmdline` lặp theo chu kỳ người dùng nhập | §4.10 như bên trái; §4.12: thêm ngoại lệ cho "Đúng một callback" |
| Mức | **M1** | **M3** (header công khai, vòng đời command), sau khi Lang duyệt |

**Bảo mật:** không thêm rủi ro. Rủi ro đọc tải của máy khi chưa xác thực (§4.10) giữ nguyên. **Tải:** mỗi mẫu một cặp gói nhỏ; chu kỳ ngắn nhất 1 s.

**Người dùng cần biết:** server đo mỗi 30 s nếu không cấu hình. Muốn mẫu mới mỗi giây thì phải giảm cả `interval_s` ở `server.ini`. Vì vậy dòng in có thêm `seq`, tuổi mẫu và chu kỳ đo.

**Kịch bản gửi lệnh qua pipe sẽ phải sửa.** Mục 19 hỏi thêm số mẫu, nên kịch bản cũ `19` rồi `22` (Quit) sẽ hiểu 22 là số mẫu; phải thêm một dòng `1` sau `19`. Cách tránh là để nguyên mục 19 và thêm một mục menu riêng. Đổi lại là thêm một handler, và nếu đặt trước Quit thì số của Quit đổi từ 22 thành 23, kịch bản nào thoát bằng 22 cũng phải sửa.

## 6. Kế hoạch triển khai

Phương án (b), một commit trên `main`:

1. Long sửa handler mục 19 đúng theo §1.4.
2. Sửa ca cũ, thêm hai ca: lấy 3 mẫu chu kỳ 1 s; Ctrl-C giữa chừng thoát mã 130.
3. Tú review code một lượt; build, `apps-check`, `cmdline_run.sh`. Dũng sửa câu ở §4.10.

Quay lui: `git revert` một commit.

Nếu Lang chọn (c): Lan viết LLD, Dũng duyệt, rồi `command` (dừng được), `platform/api`, test, tài liệu. Có thể làm sau (b) mà không phải bỏ gì của (b).

## 7. Review của Tú

**Kết luận: đạt có điều kiện.** Không có phát hiện mức Cao; Tú đồng ý phương án (b). Dũng đã sửa cả chín điểm:

| Mã | Mức | Phát hiện | Xử lý |
|---|---|---|---|
| F1 | TB | số mẫu chưa có giới hạn trên | Sửa §1.4: 1..1000, `askInteger` |
| F2 | TB | đầu vào qua pipe của mục 19 đổi | Sửa §5, thêm câu hỏi 2 ở §8 |
| F3 | TB | chưa định nghĩa chu kỳ và cách chờ | Sửa §1.4 |
| F4 | TB | thiếu chu kỳ đo, mẫu trùng, server chưa đo | Sửa §1.2, §1.4, §5 |
| F5 | TB, chỉ (c) | dừng command: tranh chấp với `closePeer`, dừng nửa chừng, bản tin dừng | Sửa §3.2 |
| F6 | TB, chỉ (c) | giải phóng `user`, kết thúc im lặng, `create` và hàm dừng chưa kể | Sửa §3.2, §4.1 |
| F7 | Thấp | `cmdline` hiện in hai dòng | Sửa §1.1, §1.4 |
| F8 | Thấp | in notify trong lúc chờ | Sửa §1.4 |
| F9 | Thấp | (a) chưa nói cách xem ngay | Sửa §3.1 |

## 8. Quyết định của Lang (PO)

1. **Client thu thập tới mức nào?**
   - (b) `cmdline` lấy nhiều mẫu theo chu kỳ, thư viện không đổi. **Khuyến nghị.**
   - (c) Làm (b), thêm hàm API để thư viện tự hỏi định kỳ cho app ngoài. Chọn nếu anh sắp có app riêng cần theo dõi liên tục.
   - (d) Như (c), thư viện còn giữ N mẫu gần nhất cho app đọc lại.
   - (a) Giữ nguyên.
2. **Nếu chọn (b) hoặc cao hơn: đặt việc lấy nhiều mẫu ở đâu trong menu?**
   - Ngay mục 19, thêm câu hỏi số mẫu. Menu giữ nguyên số; kịch bản pipe dùng mục 19 phải thêm một dòng. **Khuyến nghị.**
   - Một mục menu riêng. Mục 19 giữ nguyên; thêm một handler và số của Quit đổi.
3. **API có trả danh sách counter tổng quát ngay bây giờ không?**
   - Chưa; thêm trường khi có counter thứ tư. **Khuyến nghị.**
   - Có; chọn nếu anh đã có danh sách counter sắp thêm.

_(Lang điền, hoặc Quân ghi lại từ `/po-chot`.)_
