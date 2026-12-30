# LLD — Nâng cấp firmware, bước 4: kho lưu ghi file, nguồn ảnh đọc file, nối vào app `server` và `client`

| | |
|---|---|
| Phiên bản | 1.4 (24/12/2026), Lan soạn; Dũng duyệt **Đạt có sửa** ở bản 1.1; 1.3 cập nhật cho khớp code sau review của Tú; 1.4 cập nhật lệnh build/test và số đo M1 (mục 8) |
| Lịch sử | 1.0: bản đầu. 1.1 (24/12/2026), Dũng sửa khi duyệt: `apply` có ngân sách thời gian, không khởi tạo được firmware thì server vẫn chạy, ca test 2, 3, 8, 10, ca chạy tay M6 (danh sách ở mục 8). 1.2 (24/12/2026), Dũng: chức năng firmware mặc định bật theo QĐ-049, `dir` mặc định, một chính sách cho mọi lỗi khởi tạo, ca test 7, ca chạy tay M7. 1.3 (24/12/2026), Lan, khớp code sau review của Tú: `FD_CLOEXEC` và trả tín hiệu về mặc định trước `execv`, bỏ qua `SIGXFSZ`, `blocking_threads = 0` thì tắt firmware, client chốt kết luận trước khi hủy, `open()` chặt hơn, khóa lạ và tên mục viết sai, lệnh grep layering. 1.4 (24/12/2026), Lan: lệnh ở mục 5 theo `tests/Makefile` từ `c20c99f`, số đo M1 thay ước lượng, ghi nhận hiển thị `running 0.0.0` |
| Đề xuất / HLD | `docs/DE-XUAT-KT-fw-update.md` bản 5: mục 1, 4.4, 4.5, 4.6, 4.7, 5.1, 5.4, 6 (bước 4). Duyệt: Lang, QĐ-045. Chốt liên quan: QĐ-041 đến QĐ-049 |
| Code nền | `main` tại `bed7abf` (bước 1–3) |
| Nhánh thực hiện | `main` (QĐ-030) |
| Mẫu | `docs/LLD-fw-update-step2.md`, `step3.md`; `include/app_log_config.h`; `server/server.cpp`, `client/client.cpp` |
| Chạm kiến trúc hệ thống | Có (tiến trình server tự khởi động lại, stub sau `IFirmwareStore`), **đã duyệt ở QĐ-045**. LLD không thêm MsgID, không đổi API `platform/`, không chạm `SUBDIRS`, không thêm thread hay thư viện |
| Tương thích | API và bản tin cũ không đổi. `client` không có `--fw` thì như cũ. `server` không có mục `[fwupdate]` vẫn khởi động và phục vụ lệnh như cũ, nhưng **có thêm** chức năng firmware (QĐ-049): tạo thư mục `/var/tmp/ccfw` và nhận `FW_*`. Muốn như cũ hoàn toàn thì ghi `enabled = false` |

## 1. Bối cảnh cần biết

- `registerFwSession(cfg)` (`platform/messaging/FwUpdateMessages.h`) tự gọi `registerFwMessages()`, hạ `chunkMax` cho vừa `maxMsgSize()`, trả `CommandRef` không hợp lệ khi không bật được. Gọi sau `WorkerManagement::Init` và `MessageRouter::Init`, **trước** khi mở endpoint. Client chỉ cần `registerFwMessages()`.
- `IFirmwareStore`: `begin/write/verify/apply/discard` chạy ở pool, không bao giờ hai cái cùng lúc, có thể ở các thread khác nhau (`FwControl::jobRunning` atomic tạo quan hệ happens-before giữa hai job). `runningVersion()` gọi trên `main` trước khi có worker.
- Job quá hạn **không bị hủy**, vẫn chạy tới cùng; phiên chờ nó trả về mới chạm store tiếp. `Shutdown()` **chờ** job đang chạy.
- `requestRestart` chạy trên worker, **chỉ được đặt cờ**. Command gọi nó 500 ms sau khi đã gửi reply `FW_APPLY`; sau 150 s không khởi động lại thì phiên sang `FAILED`.
- `bootId = 0` thì command tự sinh số ngẫu nhiên khi khởi động, nên mỗi tiến trình mới có `boot_id` mới.
- `FwUpdateCommand` **đã tự tính CRC-32 cả file** qua `IFwImageSource::read` trong một job (pha `Hashing`). Nguồn ảnh không tính lại CRC.
- `FwUpdateCommand` đã ghi log INFO khi đổi pha, mỗi 10 % và khi kết luận. Không có callback tiến độ.
- Log bất đồng bộ (QĐ-039): không gọi `CCLog::LogClose()` trước `execv` hay thoát thì mất đuôi log.
- `tests/Makefile` chỉ gom `platform/*`; `demo_server`, `demo_client`, `apps-check` liệt kê từng file app. (Đây là hiện trạng ở code nền; bước này thêm `APP_SRCS` cho `FileFirmwareStore.cpp`, còn từ `c20c99f` cách build đã đổi, xem mục 5.2.)

```mermaid
flowchart LR
  subgraph APPC["App client (Long)"]
    CM["client.cpp<br/>tham số --fw"]
    FS["FileImageSource"]
  end
  subgraph APPS["App server (Long)"]
    SM["server.cpp<br/>cờ khởi động lại, execv"]
    CFG["FwAppConfig<br/>mục [fwupdate]"]
    ST["FileFirmwareStore"]
  end
  subgraph PF["platform (đã có, không sửa)"]
    UC["FwUpdateCommand"]
    MR["registerFwMessages /<br/>registerFwSession"]
    SS["FwSessionCommand"]
    IS["IFwImageSource"]
    IF["IFirmwareStore"]
  end
  DIR[("thư mục [fwupdate] dir<br/>staged.img, current.img,<br/>running.version")]
  CM --> UC
  CM --> FS
  FS -. "hiện thực" .-> IS
  UC --> IS
  SM --> CFG
  SM --> ST
  SM --> MR
  MR --> SS
  ST -. "hiện thực" .-> IF
  SS --> IF
  ST --> DIR
  SS -- "requestRestart()" --> SM
  UC <-- "UDP 127.0.0.1" --> SS
```

## 2. Phạm vi

### 2.1 Trong phạm vi

| File | Mới/sửa | Người làm | Nội dung |
|---|---|---|---|
| `include/fw_app_version.h` | mới | Long | đổi `major.minor.patch` qua lại với u32 |
| `server/FileFirmwareStore.h`, `.cpp` | mới | Long | stub ghi file thật |
| `server/FwAppConfig.h` | mới | Long | đọc mục `[fwupdate]` |
| `server/server.cpp` | sửa | Long | bật phiên firmware, khởi động lại giả lập |
| `server/fw.example.ini` | mới | Long | cấu hình mẫu |
| `client/FileImageSource.h` | mới | Long | nguồn ảnh đọc file |
| `client/client.cpp` | sửa | Long | `--fw <file> <version>`, in kết luận, mã thoát |
| `tests/fw_file_test.cpp`, `tests/fw_app_test.cpp` | mới | Vân | 10 ca |
| `tests/Makefile` | sửa | Vân | thêm `FileFirmwareStore.cpp` vào bộ test, `demo_server`, `apps-check` |

### 2.2 Ngoài phạm vi

Ghi eMMC, slot A/B, U-Boot, CONFIRM; chữ ký và xác thực (G5, hoãn theo QĐ-041); chạy hai máy; SPI; nối tiếp phiên sau khi server khởi động lại; cờ `force` cài lại cùng version; mọi thay đổi trong `platform/`; `ARCHITECTURE.md` (Dũng cập nhật trạng thái sau).

### 2.3 Chỗ khác đề xuất và chỗ LLD chốt thêm

| Đề xuất | LLD | Lý do |
|---|---|---|
| 5.1: `client/` chỉ sửa `client.cpp` | Thêm `client/FileImageSource.h` (header-only) | Test được riêng; không đổi cách build `demo_client` |
| 5.1: không nêu file cấu hình, version | Thêm `server/FwAppConfig.h`, `include/fw_app_version.h` | Theo khuôn `app_log_config.h`; client và server dùng chung cách viết version |
| 4.7: thiếu `running.version` thì lấy số cấu hình | Có file mà đọc hỏng thì **không bật** tính năng, không lấy số cấu hình; server vẫn chạy và phục vụ lệnh | Lấy số mặc định có thể mở đường hạ cấp; lỗi của riêng phần firmware không được làm mất dịch vụ |
| 6, bước 4: 10 ca | Ca 6, 7, 9, 10 của đề xuất chạy tay (M1, M4, M6); ca 2 "thư mục không ghi được" thay bằng thư mục không an toàn | Cần hai tiến trình; app và test có thể chạy bằng root, khi đó quyền ghi không chặn được |
| 4.7: không nêu bật/tắt | Công tắc `[fwupdate] enabled`, **mặc định bật** | Lang chốt, QĐ-048 và QĐ-049 |
| 4.7: "thư mục cấu hình", không nêu mặc định | `dir` mặc định `/var/tmp/ccfw` | Mặc định bật thì phải chạy được khi ini không ghi gì (mục 4.3) |
| 4.7: `apply` đổi tên file và ghi `running.version` | Thứ tự cố định, việc đổi tên `running.version` là điểm chốt duy nhất (mục 4.2) | Đúng hợp đồng "tất cả hoặc không" của `IFirmwareStore` |
| 6: nguồn ảnh "tính CRC-32 cả file" (phiếu) | CRC do `FwUpdateCommand` tính, nguồn ảnh chỉ đọc | Đã có từ bước 3 |

## 3. Ràng buộc

- **C1** `platform/` không include gì của `server/`, `client/`; không sửa file nào trong `platform/`.
- **C2** Store và nguồn ảnh không ném exception ra ngoài, không ghi log theo từng khối.
- **C3** Mọi file trong thư mục firmware mở tương đối theo một fd của thư mục (`openat`, `renameat`, `unlinkat`), có `O_NOFOLLOW | O_CLOEXEC`; file tạo mới có quyền 0600 và `O_EXCL`.
- **C4** Không chạm file ngoài `dir`. Tên file là hằng số, không lấy gì từ mạng để ghép đường dẫn.
- **C5** `requestRestart` chỉ đặt cờ atomic và ghi một dòng log. `execv` chỉ gọi từ `main`, sau `Router::Stop` → đặt cờ hủy → `Shutdown` → `Router::Close` → `LogClose`.
- **C6** Mọi đường thoát của hai app sau `LogInit` đều qua `LogClose`.
- **C7** Server vẫn chỉ mở `127.0.0.1:3388` (G5).
- **C8** `done` của client chỉ chép báo cáo và đặt cờ atomic.

## 4. Thiết kế chi tiết

### 4.1 `include/fw_app_version.h`

Guard `FW_APP_VERSION_H_CCPLATFORM`.

```cpp
namespace CCApp {
	// "major.minor.patch", decimal digits only, major/minor <= 255, patch <= 65535, nothing else
	// around it. false leaves out unchanged.
	bool parseFwVersion(const std::string& text, uint32_t& out);
	std::string formatFwVersion(uint32_t ver);
}
```

Hàm `inline`, dùng `CCMessage::fwVersion` để đóng gói. Kiểm tràn trong lúc cộng từng chữ số (như `parseCount` của `app_log_config.h`). Định dạng `major(8).minor(8).patch(16)` là `[GIẢ ĐỊNH]` từ đề xuất 4.3 `[CẦN XÁC NHẬN: định dạng version firmware thật]`.

### 4.2 `server/FileFirmwareStore`

```cpp
namespace CCServerApp {
	enum class FwStubApply : uint8_t { kOk, kKeepOld, kNoRestart, kExit };

	struct FileFirmwareStoreConfig {
		std::string dir;                                 // absolute
		uint32_t defaultVersion = 0;                     // used when running.version does not exist
		uint32_t maxImageSize   = 128u * 1024u * 1024u;
		uint64_t reserveBytes   = 16u * 1024u * 1024u;   // free space that must remain
		uint64_t applyBudgetMs  = 8000;                  // below the command's 10 s apply timeout
		FwStubApply stubApply   = FwStubApply::kOk;
	};

	// Stub store writing real files on the PC. Calls are serialised by the session command.
	class FileFirmwareStore final : public CCCommand::IFirmwareStore {
		public:
			explicit FileFirmwareStore(FileFirmwareStoreConfig cfg);
			~FileFirmwareStore() override;               // closes descriptors, deletes nothing
			// Main thread, once, before any other call. Checks (creates) dir, reads running.version.
			bool open();
			CCCommand::FwStoreResult begin(uint32_t size) override;
			CCCommand::FwStoreResult write(uint32_t offset, const uint8_t* data, size_t len) override;
			CCCommand::FwStoreResult verify(uint32_t size, uint32_t crc32,
			                                const std::atomic<bool>& cancel) override;
			CCCommand::FwStoreResult apply(uint32_t ver) override;
			CCCommand::FwStoreResult discard() override;
			uint32_t runningVersion() override;          // the value read by open()
		private:
			FileFirmwareStoreConfig mCfg;
			int mDirFd = -1, mFd = -1;                   // mFd: staged.img
			uint32_t mSize = 0, mRunning = 0;
			bool mVerified = false;
	};
}
```

**Đường dẫn** (`open()`), cùng luật với `checkLogPath` (`platform/log/SpdLog.cpp`; hàm đó nằm trong anonymous namespace nên chép luật, không gọi được):

1. `dir` phải tuyệt đối, không có thành phần `.` hay `..`, và không được là `/`.
2. Thành phần cuối chưa có thì `mkdir` quyền 0700; không tạo thư mục cha.
3. `lstat` từng thành phần: phải là thư mục thật (không symlink), chủ là root hoặc `geteuid()`. Thư mục `dir` không cho group/other ghi. Thư mục cha không cho other ghi, trừ khi có sticky bit (`/tmp`, `/var/tmp`).
4. `mDirFd = open(dir, O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC)`, rồi `fstat` và kiểm lại luật của `dir` ở bước 3 trên fd đó.
5. Thư mục phải ghi được: `faccessat(mDirFd, ".", W_OK | X_OK, AT_EACCESS)`; không được thì `open()` trả `false` ngay lúc khởi động, thay vì để mọi `begin` lỗi về sau.

Hệ quả: trên WSL, thư mục dưới `/mnt/c` (DrvFs báo quyền 0777) **bị từ chối**. Dùng đường dẫn trong hệ file Linux, ví dụ `/var/tmp/ccfw`. `[CẦN XÁC NHẬN: thư mục trên board thật]`

**File trong `dir`:** `staged.img` (đang nhận), `current.img` (bản đã áp dụng), `running.version` (một dòng `major.minor.patch`), `running.version.tmp`.

`running.version`: không tồn tại (`ENOENT`) thì `mRunning = defaultVersion`. Mở với `O_NOFOLLOW | O_NONBLOCK` (FIFO không làm treo). Tồn tại mà không phải file thường, dài hơn 32 byte hoặc không parse được thì `open()` trả `false`. `open()` không ghi file này và không xóa `staged.img` cũ.

| Hàm | Các bước | Kết quả lỗi |
|---|---|---|
| `begin(size)` | đóng `mFd`, `mVerified = false`; `unlinkat(staged.img)` (bỏ qua `ENOENT`); `fstatvfs` (`f_bavail * f_frsize`): `avail >= size && avail - size >= reserveBytes` (không cộng, tránh tràn); `openat(O_RDWR \| O_CREAT \| O_EXCL, 0600)`; `posix_fallocate(size)` (trả mã lỗi, không đặt `errno`) | `size == 0` → `kIoError`; `size > maxImageSize`, thiếu chỗ, `ENOSPC`/`EDQUOT`/`EFBIG` → `kNoSpace`; còn lại `kIoError`. Lỗi sau khi tạo thì xóa file |
| `write` | kiểm `mFd`, `len > 0`, `offset <= mSize && len <= mSize - offset`; vòng `pwrite` (thử lại khi `EINTR`, ghi tiếp khi ghi thiếu); `mVerified = false` | `ENOSPC`/`EDQUOT`/`EFBIG` → `kNoSpace`; còn lại `kIoError` |
| `verify` | kiểm `mFd`, `size == mSize`; `fdatasync`; `pread` từng đoạn 64 KiB, `crc32Update`, xem `cancel` trước mỗi đoạn; khớp thì `mVerified = true` | `kCancelled`, `kCrcMismatch`, đọc thiếu hoặc lỗi → `kIoError` |
| `apply(ver)` | xem dưới | chưa verify → `kIoError` |
| `discard` | đóng `mFd`, `mVerified = false`, `unlinkat(staged.img)` | `ENOENT` là `kOk`; lỗi khác `kIoError`. Không đụng `current.img` |

**`apply(ver)`** với `stubApply`:

- `kKeepOld`: trả `kOk`, không đổi file nào (giả lập bootloader quay về bản cũ).
- `kOk`, `kNoRestart`, `kExit`:
  1. ghi mốc `steady_clock`; tạo `running.version.tmp` (xóa file cũ trước), ghi version, `fsync`;
     rồi nếu đã qua `applyBudgetMs` thì xóa file tmp, trả `kIoError`, chưa đổi gì;
  2. đóng `mFd`, `mVerified = false`, `renameat(staged.img → current.img)`;
  3. `renameat(running.version.tmp → running.version)`, **điểm chốt**;
  4. `fsync(mDirFd)`. Lỗi ở bước này chỉ ghi log WARN, vẫn trả `kOk` vì điểm chốt đã qua.

Lỗi ở bước 1–3 → xóa `running.version.tmp`, `kIoError`; `running.version` chưa đổi nên "bản sẽ boot" vẫn là bản cũ. Nếu lỗi ở bước 3 thì `current.img` đã là file mới: chấp nhận ở stub vì không gì boot từ `current.img`; store eMMC thật phải giữ bản cũ nguyên vẹn (A/B). `mRunning` không đổi: nó là version của tiến trình đang chạy.

**Đĩa đầy.** `posix_fallocate` giữ chỗ ngay ở `begin`, nên đĩa đầy được báo trước khi truyền (`NO_SPACE`). `write` vẫn xử lý `ENOSPC` cho hệ file không giữ chỗ thật.

**Thời gian chặn** (job quá hạn vẫn chạy tiếp; store không có timeout riêng cho lời gọi hệ file):

| Hàm | Hạn của command | Việc tốn thời gian | Nhận xét |
|---|---|---|---|
| `begin` | 10 s | `posix_fallocate` | nhanh trên ext4/tmpfs; hệ file không hỗ trợ thì glibc ghi giả lập, chậm hơn |
| `write` | 5 s | `pwrite` ≤ 2022 byte vào page cache | |
| `verify` | 60 s | `fdatasync` + đọc lại cả file | `fdatasync` không hủy giữa chừng được |
| `apply` | 10 s | `fsync` file nhỏ và thư mục | ảnh đã sync ở `verify`; quá 8 s trước điểm chốt thì tự bỏ |
| `discard` | 5 s | `unlink` | |

`[GIẢ ĐỊNH]` `dir` nằm trên đĩa cục bộ, không phải hệ file mạng. Hợp đồng `IFirmwareStore::apply` buộc store tự giữ thời gian chạy dưới 10 s, vì command không thấy `kOk` đến trễ. `applyBudgetMs` thực hiện điều đó: phần chậm nhất (`fsync` file tmp) nằm trước chỗ kiểm. Còn hở: chờ trong hàng đợi pool (hạn của command tính từ lúc xếp hàng), hoặc hai `renameat` và `fsync(mDirFd)` kéo dài quá phần còn lại. Khi đó phiên báo `STORE_TIMEOUT` (client: `ApplyFailed`) dù `running.version` đã đổi, và version mới chỉ hiện ra ở lần khởi động sau. Chấp nhận ở stub; store eMMC thật phải thiết kế lại chỗ này. `[CẦN XÁC NHẬN: tốc độ và thời gian xóa eMMC của board, để chốt lại các hạn khi viết store thật]`

### 4.3 `server/FwAppConfig.h`

```cpp
namespace CCServerApp {
	struct FwAppConfig {
		bool enabled = true;                         // QD-049
		FileFirmwareStoreConfig store;               // dir, defaultVersion, maxImageSize, stubApply
		uint16_t chunkMax = CCMessage::kFwDefaultChunkSize;
		FwAppConfig() { store.dir = "/var/tmp/ccfw"; store.defaultVersion = CCMessage::fwVersion(1, 0, 0); }
	};
	// Same contract as CCApp::loadLogConfig: keys not present keep their value, unknown keys are
	// ignored (with a warning, so that a misspelled "enabled" does not go unnoticed), false (cfg
	// unchanged) when the file cannot be read or a value is invalid.
	// The caller must then turn the feature off: cfg.enabled may still be the default true.
	bool loadFwAppConfig(const std::string& path, FwAppConfig& cfg);
}
```

| Khóa `[fwupdate]` | Giá trị | Mặc định |
|---|---|---|
| `enabled` | `true` / `false` | `true` (QĐ-049) |
| `dir` | đường dẫn tuyệt đối | `/var/tmp/ccfw` |
| `version` | `major.minor.patch`, chỉ dùng khi chưa có `running.version` | `1.0.0` |
| `max_image_mb` | 1..1024 | 128 `[CẦN XÁC NHẬN: kích thước firmware lớn nhất]` |
| `chunk_max` | 64..2022 | 1024 |
| `stub_apply` | `ok` / `keep_old` / `no_restart` / `exit` | `ok` |

`maxImageSize` được đặt cho **cả** `FwSessionConfig` (command trả `TOO_LARGE`) và store (phòng thủ lớp hai). Không có file ini, hoặc ini không có mục `[fwupdate]`, thì dùng cả cột mặc định: **tính năng bật**.

Khóa lạ trong `[fwupdate]` được bỏ qua kèm một dòng WARN. Tên mục và tên khóa phân biệt hoa thường: mục viết sai (ví dụ `[FwUpdate]`) được coi là không có mục, nên tính năng bật theo mặc định và không có cảnh báo nào.

Chọn `/var/tmp/ccfw` vì thư mục cha có sẵn (store không tạo thư mục cha), chạy được cả khi không phải root, qua được phép kiểm path nhờ sticky bit, và còn sau khi máy khởi động lại (khác `/tmp`). Hai điểm yếu, chấp nhận ở stub: người dùng khác tạo trước thư mục này thì `open()` từ chối và tính năng tắt; hệ thống dọn `/var/tmp` theo tuổi file thì mất `running.version`, version quay về số cấu hình. Triển khai thật phải ghi `dir` rõ ràng.

`server/fw.example.ini`:

```ini
; Every key is optional. The feature is on by default; enabled = false turns it off.
[fwupdate]
enabled = true
dir = /var/tmp/ccfw
version = 1.0.0
max_image_mb = 128
chunk_max = 2022
stub_apply = ok
```

### 4.4 `server/server.cpp`

Cách gọi giữ nguyên: `server [config.ini]`. Phần thêm, theo đúng thứ tự:

```cpp
std::atomic<bool> gRestart{false}, gExit{false};

// Every failure only leaves the feature off.
bool startFwUpdate(const CCServerApp::FwAppConfig& fw, std::shared_ptr<CCCommand::FwControl> control) {
	auto store = std::make_shared<CCServerApp::FileFirmwareStore>(fw.store);
	if (!store->open()) return false;
	CCCommand::FwSessionConfig s;
	s.store = store;
	s.control = std::move(control);
	s.runningVersion = store->runningVersion();
	s.maxImageSize = fw.store.maxImageSize;
	s.chunkMax = fw.chunkMax;
	s.requestRestart = /* by fw.store.stubApply: kNoRestart logs only; kExit sets gExit;
	                      otherwise sets gRestart */;
	if (!CCMessaging::registerFwSession(std::move(s)).valid()) return false;
	// printf: feature ON, running version, dir
	return true;
}

// in main, after loadWorkerConfig, before any platform thread:
CCServerApp::FwAppConfig fw;
const bool fwConfigOk = argc <= 1 || CCServerApp::loadFwAppConfig(argv[1], fw);
if (!fwConfigOk) fw.enabled = false;        // logged; never run on defaults the operator did not ask for

// SIGINT, SIGTERM set gStop (unchanged)
signal(SIGXFSZ, SIG_IGN);                   // RLIMIT_FSIZE: get EFBIG from the store instead of being killed
// WorkerManagement::Init, MessageRouter::Init, PeerMonitor::Init, device messages (unchanged)

auto fwControl = std::make_shared<CCCommand::FwControl>();
// Store jobs run on the blocking pool; without one every FW_START would fail.
const bool fwNoPool = fw.enabled && cfg.blockingThreads == 0;
if (fwNoPool)
	LogPrint(ERROR_LOG, "firmware update needs a blocking pool, but [worker] blocking_threads = 0");
if (!fwConfigOk || fwNoPool || (fw.enabled && !startFwUpdate(fw, fwControl))) {
	LogPrint(ERROR_LOG, "firmware update disabled");            // the server still runs
	// printf: DISABLED
} else if (!fw.enabled) {
	// printf: off (enabled = false)
}

// openUdp (unchanged; its failure path also sets fwControl->cancel before Shutdown()), then:
while (!gStop.load() && !gRestart.load() && !gExit.load()) sleep(1);

CCMessaging::MessageRouter::Stop();
fwControl->cancel.store(true);              // new: before Shutdown(), which waits for running jobs
CCWorker::WorkerManagement::Shutdown();
CCMessaging::MessageRouter::Close();
CCLog::LogClose();                          // before execv: the async log tail would be lost
if (gRestart.load() && !gStop.load()) {     // Ctrl+C wins over a restart request
	fflush(nullptr);
	setCloexecOnAll();                      // FD_CLOEXEC on every descriptor from 3 up, best effort
	// execv would drop a stop request that only set the flag. Back to the default action first,
	// then look again: an earlier signal is seen in the flag, a later one kills the process.
	signal(SIGINT, SIG_DFL);
	signal(SIGTERM, SIG_DFL);
	if (gStop.load()) return 0;
	execv("/proc/self/exe", argv);
	perror("execv"); return 1;
}
return 0;
```

**Khởi tạo lỗi** (ini sai, `dir` không an toàn hoặc không ghi được, `running.version` hỏng, `[worker] blocking_threads = 0` khi firmware đang bật, `registerFwSession` trả ref không hợp lệ) thì ghi log ERROR nêu lý do, in ra stdout `[server] firmware update: DISABLED`, và **chạy tiếp không có tính năng**, dù ini có ghi `enabled = true` hay không (Dũng chốt). Lý do:

- `server` đang phục vụ lệnh thiết bị; lỗi của riêng phần firmware không được làm mất dịch vụ đó. Khi mặc định bật, `server` cũ không có mục `[fwupdate]` càng phải khởi động được.
- Phương án thoát mã 1 khi ini ghi rõ `enabled = true`: bỏ. Sau `FW_APPLY` tiến trình tự `execv`; nếu lúc đó `dir` hoặc `running.version` hỏng mà thoát thì thiết bị mất liên lạc hẳn, không ai ở xa sửa được. Chạy tiếp thì lệnh vẫn được phục vụ.
- Một chính sách cho mọi trường hợp, giống cách `server` hiện xử lý ini worker và log hỏng; không cần nhớ khóa nào được ghi rõ.

Ini không đọc hoặc không hiểu được thì tắt chứ không dùng mặc định: có thể người vận hành đã ghi `enabled = false` hoặc một `dir` khác. `server <file không đọc được>` vì thế vẫn chạy như cũ. Client thấy `Unreachable`. `registerFwSession` chỉ đăng ký handler khi đã tạo được command, nên không có trạng thái nửa vời.

**Giả lập khởi động lại.** `execv` chạy lại chính binary với cùng `argv`, giữ PID và thư mục làm việc. Tiến trình mới có `boot_id` ngẫu nhiên mới và đọc `running.version`, nên client thấy giống một lần khởi động thật. Socket và pipe đã đóng, lại có `CLOEXEC`, nên cổng 3388 mở lại được; `setCloexecOnAll()` đặt thêm `FD_CLOEXEC` cho mọi fd từ 3 trở lên (đọc `/proc/self/fd`, lỗi thì vẫn khởi động lại) để fd mở thiếu cờ này không dồn lại qua các lần khởi động. Sau `execv` tên tiến trình (`comm`) thành `exe`: tìm theo PID, không theo tên. Gói tới trong lúc khởi động lại bị mất, client xử lý bằng quá hạn. Trễ tối đa khoảng 500 ms (command) + 1 s (vòng `main`).

**Tín hiệu quanh `execv`.** Handler chỉ đặt `gStop`, còn `execv` xóa mọi cờ, nên một Ctrl+C rơi vào khe trước `execv` sẽ mất. Vì vậy `main` trả `SIGINT`, `SIGTERM` về `SIG_DFL` rồi mới kiểm lại `gStop`: tín hiệu tới trước chỗ này thì tiến trình thoát 0, tới sau thì giết tiến trình theo mặc định (shell thấy 130 hoặc 143).

**`SIGXFSZ`.** Server bỏ qua tín hiệu này từ lúc khởi động. Chạy dưới `RLIMIT_FSIZE` nhỏ hơn ảnh thì store nhận `EFBIG` (→ `NO_SPACE`) thay vì tiến trình bị giết. `SIG_IGN` được giữ qua `execv`.

| `stub_apply` | Server làm gì | Tình huống đề xuất 4.6 | Client kết luận |
|---|---|---|---|
| `ok` | ghi version mới, `execv` | (a) | `Upgraded` |
| `keep_old` | giữ version, `execv` | (c) | `NotUpgraded` |
| `no_restart` | ghi version, không khởi động lại; 150 s sau phiên sang `FAILED` | (b) | `NotRebooted` sau khoảng 120 s |
| `exit` | ghi version, dừng hẳn | (d) | `Unreachable` sau khoảng 120 s |

### 4.5 `client/FileImageSource.h`

```cpp
namespace CCClientApp {
	class FileImageSource final : public CCCommand::IFwImageSource {
		public:
			// null and a message in error if path is not a readable regular file of 1..UINT32_MAX bytes.
			static std::shared_ptr<FileImageSource> open(const std::string& path, std::string& error);
			~FileImageSource() override;
			uint32_t size() override;                 // fixed at open()
			bool read(uint32_t offset, uint8_t* out, size_t n) override;
		private:
			FileImageSource(int fd, uint32_t size);
			int mFd;
			uint32_t mSize;
	};
}
```

Mở `O_RDONLY | O_CLOEXEC | O_NONBLOCK` rồi `fstat` (FIFO hay thiết bị bị từ chối mà không treo). `read` kiểm `offset <= mSize && n <= mSize - offset`, vòng `pread`, thử lại khi `EINTR`; gặp EOF sớm (file bị cắt) thì `false`, command kết luận `LocalError`. File bị sửa trong lúc truyền thì CRC lệch, kết luận `VerifyFailed`.

### 4.6 `client/client.cpp`

Cách gọi: `client [config.ini] [--fw <file> <version>]`. Tham số sai thì in cách dùng, thoát 1, trước khi khởi tạo gì. File ini là tham số đầu tiên nếu không phải `--fw`.

Không có `--fw` thì hành vi như cũ. Có `--fw`: giữ nguyên heartbeat, lệnh mẫu và `SET_GPIO` định kỳ (cho thấy server vẫn phục vụ lệnh trong lúc nâng cấp) `[GIẢ ĐỊNH]`, thêm:

```cpp
// before any thread: parseFwVersion(), FileImageSource::open()
CCMessaging::registerFwMessages();               // after MessageRouter::Init, before openUdp

struct FwRun { CCCommand::FwReport report; std::atomic<bool> done{false}; };
auto run = std::make_shared<FwRun>();
auto cancel = std::make_shared<std::atomic<bool>>(false);

CCCommand::FwUpdateConfig cfg;
cfg.ver = ver;
cfg.source = source;
cfg.chunkLimit = CCMessage::fwDataCapacity(CCMessaging::MessageRouter::maxMsgSize());
cfg.cancel = cancel;
// after openUdp:
create<CCCommand::FwUpdateCommand>(nullptr, to, cfg,
	Done([run](const CCCommand::FwReport& r) { run->report = r; run->done.store(true); }));

// main loop also ends when run->done; poll every 200 ms
// Latched right after the loop, before the cancel: a result produced by our own cancel is still
// "interrupted".
const bool fwDone = run->done.load();
// shutdown: Router::Stop -> cancel->store(true) -> Shutdown -> Router::Close
// print the outcome, then LogClose
```

`main` chỉ đọc `run->report` sau khi thấy `done == true`. Cờ này được chốt ngay sau vòng lặp chính, trước `Router::Stop` và trước khi đặt cờ hủy: kết quả sinh ra bởi chính lệnh hủy của `main` không được in, client vẫn báo "interrupted", mã 130.

**Hiển thị.** Đầu: tên file, kích thước, version đích. Tiến độ: các dòng log INFO có sẵn của command (mỗi 10 %); mục `[log]` đặt `level` cao hơn `info` thì không thấy. Cuối, luôn bằng `printf`:

```
[client] firmware result: Upgraded (target 1.0.1, running 1.0.1, crc <8 hex>, acked 33554432, err 0, state 0)
```

Tên kết luận lấy từ `fwOutcomeName`. Với `OtherImageHeld` in thêm `heldVer`, `heldCrc`.

Hiện trạng: khi client chưa nhận được version của server (ví dụ kết luận `Unreachable`), dòng kết quả in `running 0.0.0`. Đây là điểm hiển thị đã biết, nằm trong backlog (in "unknown"), chưa sửa.

| Mã thoát | Khi |
|---|---|
| 0 | `Upgraded`, `AlreadyAtVersion`; hoặc chế độ cũ dừng bằng tín hiệu |
| 1 | sai tham số, không mở được file, không mở được cổng, không tạo được command |
| 2 | mọi `FwOutcome` khác |
| 130 | bị `SIGINT`/`SIGTERM` trước khi có kết luận (in "interrupted") |

### 4.7 Luồng từ lệnh client tới kết luận

```mermaid
sequenceDiagram
  participant U as Người vận hành
  participant CM as client main
  participant C as FwUpdateCommand
  participant S as FwSessionCommand
  participant F as FileFirmwareStore
  participant SM as server main

  U->>CM: client ini --fw fw.bin 1.0.1
  CM->>C: tạo command (FileImageSource)
  Note over C: job tính CRC-32 cả file
  C->>S: FW_START ver, size, crc32
  S->>F: begin(size)
  S-->>C: OK, session, chunk_max
  loop từng khối
    C->>S: FW_DATA offset, data
    S->>F: write(offset, data)
    S-->>C: OK, next_offset
  end
  C->>S: FW_END
  S->>F: verify(size, crc32)
  C->>S: FW_STATUS (lặp)
  S-->>C: VERIFIED, ver 1.0.0, boot_id b0
  C->>S: FW_APPLY
  S->>F: apply(1.0.1)
  F-->>S: kOk (running.version = 1.0.1)
  S-->>C: OK, APPLYING
  Note over S: chờ 500 ms
  S->>SM: requestRestart(), đặt cờ
  SM->>SM: Stop, cancel, Shutdown, Close, LogClose
  SM->>SM: execv chính nó
  Note over SM: tiến trình mới: boot_id b1, đọc running.version
  loop mỗi 2 s
    C->>S: FW_STATUS
    S-->>C: ver 1.0.1, boot_id b1, IDLE
  end
  Note over C: giữ nguyên đủ 10 s
  C-->>CM: done(Upgraded)
  CM-->>U: in kết luận, thoát 0
```

### 4.8 Bảng lỗi

| Lỗi | Ở đâu | Kết quả nhìn thấy |
|---|---|---|
| ini sai, `dir` không an toàn hoặc không ghi được, `running.version` hỏng, không đăng ký được phiên | server lúc khởi động | log ERROR, server chạy tiếp, tính năng tắt |
| `[worker] blocking_threads = 0` (không có pool) mà firmware đang bật | server lúc khởi động | log ERROR nêu lý do, `DISABLED`, server chạy tiếp |
| Ảnh lớn hơn `RLIMIT_FSIZE` của server | `begin`/`write` | bỏ qua `SIGXFSZ`, `EFBIG` → `NO_SPACE`, tiến trình không bị giết |
| `SIGINT`/`SIGTERM` lúc đang khởi động lại | server `main` | tới trước khi trả về `SIG_DFL`: thoát 0; tới sau: chết theo tín hiệu (130/143). Không khởi động lại |
| Không đặt được `FD_CLOEXEC` trước `execv` | server `main` (`setCloexecOnAll`) | bỏ qua, vẫn khởi động lại |
| `enabled = false`, hoặc tính năng bị tắt do lỗi khởi tạo | server | `FW_*` bị bỏ; client kết luận `Unreachable` sau 5 lần START không có reply (khoảng 15 s) |
| Ảnh lớn hơn `max_image_mb` | phiên | `TOO_LARGE` → `Rejected` |
| Thiếu chỗ trống | `begin`/`write` | `NO_SPACE` → `Rejected` (ở START) / `TransferFailed` (ở DATA) |
| Lỗi ghi, đọc, đổi tên | store | `STORE_FAIL` |
| Store quá hạn | phiên | `STORE_TIMEOUT` |
| CRC file trên đĩa lệch | `verify` | `CRC_MISMATCH` → client `VerifyFailed` |
| Version thấp hơn / bằng | phiên | `OLD_VERSION` → `OldVersion` / `SAME_VERSION` → `AlreadyAtVersion` |
| File client không đọc được | client | thoát 1 trước khi gửi; hỏng giữa chừng → `LocalError` |
| `execv` lỗi | server | in `perror`, thoát 1; client `Unreachable` |

## 5. Kế hoạch test

### 5.1 Chung

- Thư mục tạm: `mkdtemp("/tmp/ccfw-XXXXXX")` (0700), mỗi ca một thư mục riêng, xóa trong destructor của fixture (`REQUIRE` thoát sớm vẫn dọn), như `tests/log_test.cpp`. Test không dùng `/var/tmp/ccfw` của phần chạy tay. Không dùng thư mục dưới `/mnt/c`.
- Ca `fw_file_*` không mở socket. Ca `fw_app_udp_*` chạy trong một tiến trình, UDP thật `127.0.0.1`, cổng **39090/39091** và **39092/39093** (chưa test nào dùng; `openUdp(..., 0)` không dùng được vì không lấy lại được số cổng).
- `fw_app_*` khai báo `#include "../server/FileFirmwareStore.h"`, `"../client/FileImageSource.h"`; dọn theo thứ tự `Stop` → cancel → `Shutdown` → `Close` như fixture hiện có.
- Không khởi động lại trong một tiến trình được, nên ca đầu–cuối dừng ở hook; nhánh `Upgraded` kiểm bằng tay với hai tiến trình (mục 5.3).

### 5.2 Mười ca

| # | Tên | Kịch bản | Kết quả mong đợi |
|---|---|---|---|
| 1 | `fw_file_store_apply_flow` | `open` thư mục mới; `begin`, `write` nhiều khối, `verify`, `apply(1.0.1)`; tạo store thứ hai cùng `dir` | mọi bước `kOk`; `current.img` giống nguồn, quyền 0600; `staged.img` mất; store thứ hai báo 1.0.1 |
| 2 | `fw_file_store_bad_crc_and_discard` | sửa một byte của `staged.img` từ ngoài rồi `verify` với CRC đúng; `apply`; `discard` hai lần. Lần hai: `verify` đạt, `applyBudgetMs = 0`, `apply` | `kCrcMismatch`; `apply` trả `kIoError`; `discard` `kOk`; lần hai `apply` cũng `kIoError`; cả hai lần không có `current.img`, `running.version`, `running.version.tmp` |
| 3 | `fw_file_store_limits` | `begin` quá `maxImageSize`; `reserveBytes = UINT64_MAX`; `write` vượt `size`; `verify` với `cancel = true` | `kNoSpace`, `kNoSpace`, `kIoError`, `kCancelled`; không để lại file khi `begin` lỗi |
| 4 | `fw_file_store_keep_old` | `stubApply = kKeepOld`, chạy tới `apply` | `kOk`; store mở lại vẫn báo version cũ |
| 5 | `fw_file_store_rejects_unsafe` | `dir` tương đối; `dir` là symlink; `dir` quyền 0777; `running.version` chứa rác; `staged.img` là symlink tới file ngoài | bốn `open()` đầu `false`; ca symlink: `begin` `kOk` sau khi thay symlink, file đích không đổi |
| 6 | `fw_file_image_source` | file 100 KB: `size`, `read` đầu/giữa/cuối; đọc vượt cuối; file rỗng, thư mục, không tồn tại; cắt ngắn sau khi mở | đúng byte; các ca lỗi trả `false`/null kèm thông báo |
| 7 | `fw_file_app_config` | không có mục; mục đủ khóa; từng giá trị sai; chỉ có `enabled = false`; file không tồn tại; `parseFwVersion` biên | không có mục: `true`, bật, `dir` là `/var/tmp/ccfw`, version 1.0.0 (chỉ đọc cấu hình, không mở store); mục đủ khóa đọc đúng; `enabled = false` thì tắt; giá trị sai hoặc không có file thì `false` và `cfg` không đổi |
| 8 | `fw_app_udp_no_restart` | phiên + `FileFirmwareStore` và `FwUpdateCommand` + `FileImageSource` truyền 256 KiB; hook chỉ đếm; timing client rút ngắn (`pollMs` 100, `statusTimeoutMs` 300, `confirmDeadlineMs` 3000, `stableMs` 1500), `restartDelayMs` 50 | `NotRebooted`; hook đúng 1 lần (`waitUntil`, không đọc ngay); `current.img` giống nguồn; `running.version` là bản mới |
| 9 | `fw_app_udp_same_version` | client gửi đúng version đang chạy | `AlreadyAtVersion`; hook 0 lần; không có `staged.img` |
| 10 | `fw_app_udp_no_space` | store có `reserveBytes = UINT64_MAX` | `Rejected`, `err = NO_SPACE`; hook 0 lần |

**Phụ thuộc thời gian:** chỉ ca 8. `stableMs` cũng là khoảng "reply gần nhất còn tính" khi hết hạn, nên để 1500 (15 nhịp hỏi): 300 thì một lần khựng dưới tsan đủ biến `NotRebooted` thành `Unreachable`. Mọi chỗ chờ dùng `waitUntil` với trần 30 s; không khẳng định cận trên về thời gian.

Ca 8–10 đều mới nên không chạy được trên code cũ; không có hành vi cũ để so.

Lệnh (chỉ chạy 10 ca; `make run` nhận một tên mỗi lần, chạy từ gốc repo):

```bash
make -j$(nproc) -C tests plain asan-bin tsan-bin
for c in plain asan tsan; do
	for t in fw_file_store_apply_flow fw_file_store_bad_crc_and_discard fw_file_store_limits \
	         fw_file_store_keep_old fw_file_store_rejects_unsafe fw_file_image_source \
	         fw_file_app_config fw_app_udp_no_restart fw_app_udp_same_version fw_app_udp_no_space; do
		make -C tests run CFG=$c T="$t" || break 2
	done
done
make -C tests apps-check
make -j$(nproc) -C tests demo
```

Không chạy song song hai binary test (cổng UDP cố định). Object và binary nằm ở `$(BUILD)`: khi repo ở dưới `/mnt/` thì mặc định là `$HOME/.cache/ccplatform/tests-build/<checkout>`, nơi khác là `tests/build`; đổi bằng `make -C tests BUILD=<dir>`. `tests/Makefile` theo dõi header (`-MMD`), kể cả cho `demo_server`/`demo_client`, nên không phải xóa binary cũ. Không `clean` khi có người đang chạy test. `server/Makefile` gom `*.cpp` bằng wildcard nên không phải sửa.

### 5.3 Chạy tay với hai tiến trình (bắt buộc)

```bash
rm -rf /var/tmp/ccfw
dd if=/dev/urandom of=/tmp/fw32m.bin bs=1M count=32
make -j$(nproc) -C tests demo
B=<BUILD directory that make prints in its "tests: BUILD=..." line>   # if it prints "build", use tests/build
$B/demo_server server/fw.example.ini > /tmp/fw-server.log 2>&1 &
time $B/demo_client --fw /tmp/fw32m.bin 1.0.1
cmp /tmp/fw32m.bin /var/tmp/ccfw/current.img && cat /var/tmp/ccfw/running.version
kill -INT %1
```

| Ca | Cách làm | Mong đợi |
|---|---|---|
| M1 thông luồng 32 MiB | như trên | `Upgraded`, mã 0; `cmp` khớp; log server có hai lần khởi động |
| M2 chạy lại | chạy lại cùng lệnh, không xóa thư mục | `AlreadyAtVersion`, mã 0 |
| M3 `keep_old` | xóa thư mục, đổi `stub_apply` | `NotUpgraded`, mã 2 |
| M4 `exit` | xóa thư mục, đổi `stub_apply` | server thoát; sau khoảng 120 s client báo `Unreachable`, mã 2 |
| M5 dừng giữa chừng | Ctrl+C server lúc đang truyền | server dừng ngay, không tự khởi động lại; client báo `Unreachable` sau khoảng 60 s, mã 2 |
| M6 server mất rồi trở lại | như M5 nhưng chạy lại server trong vòng 30 s | client START lại từ đầu, `Upgraded`, mã 0; `cmp` khớp; `SET_GPIO` có kết quả `ok` trong lúc đang truyền |
| M7 mặc định và lỗi khởi tạo | (a) xóa thư mục, chạy `demo_server` không tham số; (b) `echo rac > /var/tmp/ccfw/running.version` rồi chạy lại; (c) ini có `enabled = false` | cả ba: server chạy, `SET_GPIO` `ok`. (a) in tính năng bật, version 1.0.0; (b) log ERROR và `DISABLED`; (c) tắt, không có ERROR. Ở (b), (c) client `--fw` báo `Unreachable`, mã 2 |

M5 và M6 đặt `chunk_max = 256` để phần truyền đủ dài mà thao tác. File ini sửa cho M3–M6 là bản sao ở `/tmp`, không sửa `server/fw.example.ini`.

**Số đo M1** (`docs/BAO-CAO-buoc4-fw-update.md` mục 1.3). Stop-and-wait, 32 MiB; mỗi vòng gồm hai lượt UDP loopback và hai lượt qua pool (client đọc, server ghi). Thời gian truyền lấy từ log server (`fw: receiving` tới `fw: verifying`).

| `chunk_max` | Số khối | Thời gian truyền | Mỗi vòng | `time` của client (cả lần) |
|---|---|---|---|---|
| 2022 | 16 595 | 98,115 s | 5,91 ms | 112,7 s |
| 1024 | 32 768 | 165,055 s | 5,04 ms | 179,8 s |

Đo một lần mỗi cỡ khối, trên WSL, log `info`, có `SET_GPIO` định kỳ. Ước lượng cũ 0,1–1 ms mỗi vòng thấp hơn thực tế (khoảng 5–6 ms); nguyên nhân chưa tìm. Khối 1024 một vòng 5,04 ms, vẫn dưới ngưỡng 7,3 ms của đề xuất 4.4. `[CẦN XÁC NHẬN: thời gian mỗi vòng và tổng thời gian trên board thật]`

Phải ghi vào báo cáo: số khối, thời gian truyền (từ dòng log START tới END, chạy thêm với `[log]` để có giờ), thời gian mỗi vòng ở **cả hai** cỡ khối 1024 và 2022. Đề xuất 4.4 cần một vòng dưới 7,3 ms (khối 1024, 32 MiB trong 240 s); vượt thì báo lại, không tự thêm cửa sổ.

### 5.4 Kiểm layering

```bash
grep -rnE '#include[[:space:]]*["<]([^">]*/)?((server|client)/|(FileFirmwareStore|FileImageSource|FwAppConfig|fw_app_version)\.h)' platform/   # empty
grep -rnE '#include.*(transport/|messaging/)' platform/command/   # empty (unchanged)
git diff --stat bed7abf -- platform/                              # empty
```

## 6. Thứ tự commit

1. `Server: file-backed firmware store and config, client image source` — `include/fw_app_version.h`, store, config, `FileImageSource.h`, `tests/fw_file_test.cpp`, phần bộ test của `tests/Makefile` (ca 1–7). Long + Vân.
2. `Apps: firmware update in server and client` — `server.cpp`, `fw.example.ini`, `client.cpp`, `tests/fw_app_test.cpp`, phần `demo`/`apps-check` của `Makefile` (ca 8–10). Long + Vân.
3. Báo cáo bước (Vân), gồm số đo M1. Sau đó Dũng cập nhật trạng thái `ARCHITECTURE.md` §4.9, §6.

## 7. Rủi ro còn mở

- **G5** (xác thực hoãn theo QĐ-041; Lang chấp nhận mức rủi ro này khi chốt mặc định bật, QĐ-049): từ bước này gói từ mạng ghi được file thật và điều khiển được việc tiến trình root khởi động lại. Giảm bằng: chỉ `127.0.0.1`, thư mục có kiểm quyền, `current.img` không được thực thi. Mọi người dùng cục bộ trên máy vẫn gửi gói được, kể cả khi `server` chạy không có ini; tắt bằng `enabled = false`. Phải làm lại phần bảo mật trước khi mở ra ngoài `127.0.0.1` hoặc ghi flash thật (hai mốc ở đề xuất 5.4; bước này không chạm mốc nào).
- `execv` chạy lại binary cũ: stub không cài phần mềm mới, chỉ đổi version khai báo.
- `[CẦN XÁC NHẬN: thời gian board khởi động lại]` để chốt `confirmDeadlineMs` 120 s; `[CẦN XÁC NHẬN: eMMC]`; `[CẦN XÁC NHẬN: kích thước firmware lớn nhất]`; `[CẦN XÁC NHẬN: định dạng version thật]`.

## 8. Duyệt

Dũng, 24/12/2026: **Đạt có sửa** (bản 1.1). Đọc đối chiếu với code tại `bed7abf`; chưa build, chưa chạy gì.

Kiến trúc: không có thay đổi mức hệ thống ngoài QĐ-045. Khởi động lại tiến trình, stub và cờ hủy đã được duyệt; ba header mới thuộc tầng app; `tests/Makefile` thêm nguồn `server/` đã có ở đề xuất 5.1.

| # | Mức | Điểm | Sửa |
|---|---|---|---|
| D1 | TB | `apply` không tự giới hạn thời gian, trái hợp đồng `IFirmwareStore::apply` | `applyBudgetMs`, kiểm trước điểm chốt (4.2) |
| D2 | TB | ini không đọc được hoặc lỗi firmware làm server thoát 1: trái "tương thích ngược" và lệch với 2.3 | Tắt tính năng, server chạy tiếp (2.3, 4.4, 4.8). Bản 1.2 giữ nguyên khi mặc định bật |
| D3 | TB | Ca 8 với `stableMs` 300 dễ chập chờn | 1500 / 3000, `waitUntil` (5.2) |
| D4 | TB | Thiếu ca "server mất rồi trở lại" và "lệnh vẫn chạy khi đang truyền" của đề xuất mục 6 | M6 (5.3) |
| D5 | Thấp | `size + reserveBytes` tràn số; `mFd` còn trỏ `current.img` sau `apply` | 4.2 |
| D6 | Thấp | Ca 2 chưa kiểm file bị sửa trên đĩa; ca 10 và bảng lỗi chưa nêu đúng kết luận của client | 4.8, 5.2 |

Bản 1.4 (Lan, 24/12/2026): chỉ sửa tài liệu (lệnh ở mục 5 theo `tests/Makefile` mới, số đo M1, ghi nhận hiển thị ở 4.6), không đổi thiết kế.

Bản 1.2, theo QĐ-049: mặc định bật, `dir` mặc định `/var/tmp/ccfw` (4.3); lỗi khởi tạo thì luôn tắt tính năng và chạy tiếp, kể cả khi ini ghi rõ `enabled = true` (4.4).

Bản 1.3: sau review của Tú (R1–R4, Đạt; đọc lại Đạt). Cập nhật tài liệu cho khớp code, không đổi quyết định thiết kế: 4.2, 4.3, 4.4, 4.6, 4.8, 5.4.
