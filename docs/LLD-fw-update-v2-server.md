# LLD — Nâng cấp firmware version 2, phía server: module `firmwaremgmt` và các command trả lời

Kiến trúc đã được Lang duyệt (Q-013, QĐ-071, 28/12/2026). Điểm ghi **(Lang chốt 28/12)** đã được Lang quyết (lặp lần mở phiên, `VersionInvalid`, một phiên 5 phút, thứ tự sau apply); điểm ghi **[GIẢ ĐỊNH, chờ Lang]** là phương án đội khuyến nghị.

| Mục | Giá trị |
|---|---|
| Phiên bản | 1.4, Quân, 28/12/2026. HLD `8961f4e` và chốt của Lang 28/12 |
| Lịch sử sửa | 1.4 (28/12): khóa thư mục kho. 1.3 (28/12): chuỗi log khởi động lại, chữ ký `restartDevice`, `FwApplyCommand` (4.9), `loadFirmware` (4.10), handler sót sau unload (4.3), mục 5; theo code và phán quyết của Dũng. 1.2 (28/12): sửa cho khớp code sau review của Tú và Dũng, 28/12/2026. 1.0 (28/12): bản đầu. 1.1 (28/12): S1–S7, Y1–Y10, hạn phiên 300 giây, mã `WriteFail` khi mở, bỏ `FwAnswer::version`, ini client sang `FwClientIni.*`, gộp và thêm ca test |
| HLD | `docs/DE-XUAT-KT-fw-update-v2.md` (mục 3.3, 3.4, 4, 5, 9, 10, 11); `docs/DE-XUAT-KT-peermgmt.md` (mục 5.3–5.7, 5.12) |
| Code nền | `main` tại `c2456bf` (HLD PeerMgmt ở `027dd34`); thực hiện **sau khi PeerMgmt xong tới K7** |
| Nhánh thực hiện | `main` (QĐ-030) |
| Mức | M4 |
| LLD liên quan | `docs/LLD-fw-update-v2-client.md` (định dạng từng byte, lớp bản tin, client, app, kịch bản hai app; mục 7 là giáp ranh J1–J11); `docs/LLD-peermgmt-module.md`, `docs/LLD-peermgmt-worker.md` |
| Mẫu | `platform/performancemgmt/`, `platform/messaging/PerformanceFeature.*`, `PerformanceIni.*`; kho file của version 1 (`git show a3c0382^:platform/firmwaremgmt/...`) |
| Tương thích | Không nói chuyện được với version 1 (đã xóa ở `a3c0382`). Chỉ thêm file, không đổi hành vi code có sẵn |

## 1. Bối cảnh cần biết

- `server` hiện không có chức năng firmware. Lượt PeerMgmt (làm trước) cho: `ctx.reply`, `ctx.requestPeer()`, `ctx.sendNotify`, `CCPeer::PeerPtr`, `IPeer::sameAddress` (không lấy khóa), `RemotePeerMgmt::listOnline()`, `LocalPeerMgmt::setFwVersion(uint32_t)`, `message/FwVersion.h`; `onStart`/`onMessage` không còn tham số `from`; `registerCommand<T>` cần `T` dựng được không tham số. Theo chốt P1 của Quân, LLD này chỉ dùng, không thêm lại.
- `Context::runBlocking(fn, timeoutMs)`: trả 0 khi không xếp được việc, lúc đó `fn` bị hủy ngay. Việc quá hạn **không bị hủy**, vẫn chạy tới hết. `onShutdown` không gọi được `runBlocking`, `startTimer`.
- Sự kiện `JobResult` **có thể bị bỏ** khi hàng đợi worker đầy (`worker.cpp:73-88`, `804-819`). Timer nằm trong heap riêng, không bị bỏ.
- `WorkerManagement::Shutdown()`: dừng pool trước (**bỏ việc còn trong hàng đợi**, `BlockingPool.cpp:62-75`; chờ việc đang chạy), rồi dừng worker; mỗi command còn sống được gọi `onShutdown`, vẫn gửi được.
- Luật khóa (`DESIGN-worker-event.md` §6, §7): khóa lá, trong khóa chỉ so sánh và chép; không gọi kho, `LogPrint`, module khác; log mà bên ngoài kích được phải giới hạn tần suất.

```mermaid
flowchart TB
  subgraph MSG["messaging"]
    R["MessageRouter"]
    FF["FirmwareFeature, FirmwareIni<br/>load, stop, unload, ini"]
  end
  subgraph CMD["command"]
    SC["FwResponderCommands<br/>năm command"]
  end
  subgraph MOD["firmwaremgmt"]
    F["FirmwareMgmt<br/>cửa vào, gọi kho, thread dọn"]
    S["FirmwareUpdateSession<br/>trạng thái, luật, khóa"]
    K["IFirmwareStore / FileFirmwareStore"]
  end
  subgraph PEER["peermgmt"]
    IP["IPeer"]
    LP["LocalPeerMgmt"]
    RP["RemotePeerMgmt"]
  end
  FF --> R
  FF --> F
  FF --> LP
  R --> SC
  SC --> F
  SC --> RP
  F --> S
  F --> K
  F --> LP
  S --> IP
```

Từng layer: `messaging` lắp ráp và đọc cấu hình, không giữ trạng thái; `command` làm theo câu trả lời của module, gửi reply và notify, không đọc trạng thái rồi tự quyết, không chạm kho; `firmwaremgmt` giữ mọi trạng thái và luật, không biết socket hay worker; kho chỉ ghi, đọc, áp dụng, xóa.

## 2. Phạm vi

### 2.1 Trong phạm vi

| File | Người | Ước lượng dòng |
|---|---|---|
| `platform/firmwaremgmt/FirmwareTypes.h`, `FwMgmtConfig.h` (mới) | Hưng | 70 + 25 |
| `platform/firmwaremgmt/FirmwareUpdateSession.h`, `.cpp` (mới) | Hưng | 120 + 310 |
| `platform/firmwaremgmt/FirmwareMgmt.h`, `.cpp` (mới) | Hưng | 60 + 240 |
| `platform/firmwaremgmt/IFirmwareStore.h`, `FileFirmwareStore.h`, `.cpp` (mới) | Hưng | 35 + 50 + 290 |
| `platform/firmwaremgmt/Makefile` (mới) | Hưng | 58 |
| `platform/Makefile` (giữ CRLF), `tests/Makefile` (sửa) | Hưng, Vân | 2 |
| `platform/command/FwResponderCommands.h`, `.cpp` (mới) | Long | 90 + 270 |
| `platform/messaging/FirmwareFeature.h`, `.cpp` (mới, phần server) | Long | 40 + 90 |
| `platform/messaging/FirmwareIni.h`, `.cpp` (mới, chỉ khóa phía server) | Long | 15 + 55 |
| **Cộng** (không kể test) | | **khoảng 1820** |

Ước lượng, chưa đo.

### 2.2 Ngoài phạm vi

`FwMsgIds.h`, `FwMessages.*` và định dạng byte; `messaging/FwUpdateMessages.*` (`registerFwMessages`, `registerFwUpdateClient`); `FwUpdateCommand`; `FwClientIni.*` (`readFwClientIni`); `server.cpp`, `client.cpp`, `tests/app_run.sh`; mọi thay đổi trong `peermgmt`, `worker`, `FwVersion.h`; `ARCHITECTURE.md`; xác thực, chữ ký ảnh, khởi động lại thật.

### 2.3 Chỗ khác HLD / đề nghị sửa HLD

HLD `8961f4e` đã nhận các điểm khác HLD 1–10 của bản 1.0 (lặp lần mở, mã từ chối, hạn 5 phút, thứ tự sau apply, dừng lúc apply, gửi theo lô). Còn lại:

| # | HLD | LLD | Lý do |
|---|---|---|---|
| H11 | 4.2: `FwAnswer::version` | Bỏ; command lấy `job->version()` | Trùng dữ liệu: `version` trong job chỉ ghi một lần khi cấp |
| H12 | 4.2 | Thêm `restartRequests()` | Test cần đếm |
| H13 | 4.3: `FirmwareIni.*` đọc cho cả hai phía | Server `FirmwareIni.*`, client `FwClientIni.*` | C5: file server kéo header `firmwaremgmt` |

## 3. Ràng buộc

- **C1.** `firmwaremgmt` chỉ include: thư viện chuẩn và POSIX, `lock`, `thread`, `log`, `utils/crc32`, `peermgmt/IPeer.h`, `peermgmt/LocalPeerMgmt.h`, `message/FwMsgIds.h` (lấy `FwResult`), `message/FwVersion.h`. Không include `messaging`, `command`, `worker`, `transport`.
- **C2.** `FwResponderCommands.*` không include `IFirmwareStore.h`, `FileFirmwareStore.h`, `FwMgmtConfig.h`, `FirmwareUpdateSession.h`, `messaging`.
- **C3.** Một khóa duy nhất (`ILock`), là khóa lá, trong `FirmwareUpdateSession`. Mỗi hàm làm trọn "kiểm rồi đổi" trong một lần giữ khóa.
- **C4.** Không giữ khóa khi gọi kho, `random32`, `LocalPeerMgmt`, `LogPrint`; không cấp phát và không hủy `PeerPtr`, `FwStoreJob`, cờ ngắt trong khóa (biến giữ chúng khai báo **trước** `LockGuard`).
- **C5.** Mỗi lúc một bên giữ quyền dùng kho. Quyền được trả **trước khi** hàm chặn trả về (không thì khối kế tiếp bị bỏ); `FwStoreJob` bị hủy thì tự trả nếu chưa trả.
- **C6.** Không callback nào của worker chạm đĩa.
- **C7.** Mọi lời gọi kho bọc `try/catch`, exception coi là `kIoError`.
- **C8.** Không ghi `session` ra log mức INFO trở lên.
- **C9.** Version đang chạy (`FirmwareMgmt` và `LocalPeerMgmt`) chỉ đổi ở `loadFirmware` và ở `apply()` thành công, **trước khi** phiên rời Applying (J11).

## 4. Thiết kế chi tiết

### 4.1 Lớp

```mermaid
classDiagram
  class FirmwareMgmt {
    <<static>>
    +Init(cfg) bool
    +Stop()
    +Reset()
    +acceptOpen(info, from) FwAnswer
    +acceptBlock(...) FwAnswer
    +acceptApply(session, from) FwAnswer
    +status(session, from) FwResult
    +abort(session, from) FwResult
    +open(job) FwAnswer
    +storeBlock(job, data) FwAnswer
    +apply(job) FwResult
    +applyResult(job, out) bool
    +finishApply(job)
    -restartDevice(version)
  }
  class FirmwareUpdateSession {
    <<singleton>>
    -mLock, mCond
    -mState, mSession, mEpoch
    -mVersion, mLength, mCrc
    -mNextBlock, mReceived, mImageComplete
    -mOpenedAt, mOwner
    -mHolder, mOpening
    -mDiscardSession, mCancel
  }
  class FwStoreJob {
    +op() version() block()
    -mStage, mResult, mCancel
    ~FwStoreJob() trả quyền, chốt apply
  }
  class IFirmwareStore {
    <<interface>>
    +begin() +write() +verify()
    +apply() +discard() +runningVersion()
  }
  class FileFirmwareStore
  class FwUpdateOpenCommand
  class FwDataCommand
  class FwApplyCommand
  class FwStatusCommand
  class FwAbortCommand
  FirmwareMgmt --> FirmwareUpdateSession
  FirmwareMgmt --> IFirmwareStore
  FirmwareUpdateSession ..> FwStoreJob : cấp
  IFirmwareStore <|.. FileFirmwareStore
  FwUpdateOpenCommand ..> FirmwareMgmt
  FwDataCommand ..> FirmwareMgmt
  FwApplyCommand ..> FirmwareMgmt
  FwStatusCommand ..> FirmwareMgmt
  FwAbortCommand ..> FirmwareMgmt
```

### 4.2 `FirmwareTypes.h`, `FwMgmtConfig.h`

```cpp
namespace CCFirmware {
	enum class FwState : uint8_t { Idle, Receiving, Applying };
	enum class FwStoreResult : uint8_t { kOk = 0, kNoSpace, kIoError, kCrcMismatch, kCancelled };

	enum class FwAction : uint8_t {
		Reply,    // answer now with status (and block, session)
		Run,      // job is set: run the blocking part, then answer with its result
		Drop      // answer nothing, the peer sends again
	};

	struct FwImageInfo { uint32_t version = 0, length = 0, crc = 0; };

	class FirmwareMgmt;
	class FirmwareUpdateSession;

	// One use of the store (4.4). Declared here: the command layer needs the full type and must not
	// include the session header.
	class FwStoreJob {
		public:
			enum class Op    : uint8_t { Open, Write, Verify, Apply, Discard };
			enum class Stage : uint8_t { NotStarted, Running, Done };    // Apply only (F4)
			FwStoreJob();                            // allocates cancel
			~FwStoreJob();                           // FirmwareMgmt::jobDestroyed if it was issued
			FwStoreJob(const FwStoreJob&) = delete;
			FwStoreJob& operator=(const FwStoreJob&) = delete;
			// read only; written once by the session, when the job is issued
			Op       op() const;
			uint32_t length() const;
			uint32_t crc() const;
			uint32_t version() const;
			uint32_t offset() const;
			uint32_t len() const;
			uint32_t block() const;
		private:
			friend class FirmwareUpdateSession;
			friend class FirmwareMgmt;               // reads mCancel only
			Op       mOp = Op::Discard;
			uint32_t mLength = 0, mCrc = 0, mVersion = 0;
			uint32_t mOffset = 0, mLen = 0, mBlock = 0;
			std::shared_ptr<std::atomic<bool>> mCancel;   // F5: one flag per job, read by verify
			// guarded by the session lock
			Stage    mStage = Stage::NotStarted;
			CCMessage::FwResult mResult = CCMessage::FwResult::ApplyFail;
			uint64_t mRightId = 0;                  // 0: holds nothing (any more)
			uint64_t mEpoch = 0;                    // session it belongs to
			bool     mIssued = false;               // set once, under the lock
			bool     mRestartTaken = false;
	};

	struct FwAnswer {
		FwAction action = FwAction::Drop;
		CCMessage::FwResult status = CCMessage::FwResult::Busy;
		uint32_t block   = 0;
		uint64_t session = 0;
		std::shared_ptr<FwStoreJob> job;    // with Run only
	};
}

// FwMgmtConfig.h -- apart from FirmwareTypes.h so that the command layer does not see the store.
namespace CCFirmware {
	struct FwMgmtConfig {                    // a zero limit takes its default
		std::shared_ptr<IFirmwareStore> store;       // required
		std::function<uint32_t()>       random32;    // required; may throw; any thread
		uint32_t maxImageSize     = 128u * 1024u * 1024u;
		uint64_t sessionTimeoutMs = 300000;          // from the end of the store open up to FwUpdateApply (Lang)
	};
}
```

### 4.3 `FirmwareMgmt`

`FirmwareMgmt.h` chỉ khai báo trước `struct FwMgmtConfig;`, không kéo theo kho.

```cpp
class FirmwareMgmt {
	public:
		// ---- life cycle: main thread only ----
		static bool Init(FwMgmtConfig cfg);
		static void Stop();                  // refuses new work, cancels verify, joins the cleaner
		static void Reset();                 // after WorkerManagement::Shutdown(); implies Stop()
		static bool initialised();
		static uint32_t runningVersion();    // any thread
		static uint32_t restartRequests();   // any thread: how often restartDevice() ran

		// ---- short calls: any thread, never touch the store ----
		static FwAnswer acceptOpen (const FwImageInfo& info, const CCPeer::PeerPtr& from);
		static FwAnswer acceptBlock(uint64_t session, const CCPeer::PeerPtr& from, uint32_t block,
		                            uint16_t declaredLen, size_t len);
		static FwAnswer acceptApply(uint64_t session, const CCPeer::PeerPtr& from);
		static CCMessage::FwResult status(uint64_t session, const CCPeer::PeerPtr& from);
		static CCMessage::FwResult abort (uint64_t session, const CCPeer::PeerPtr& from);
		static bool applyResult(const std::shared_ptr<FwStoreJob>& job, CCMessage::FwResult& out);
		static void finishApply(const std::shared_ptr<FwStoreJob>& job);

		// ---- blocking calls: blocking-pool threads only ----
		static FwAnswer open(FwStoreJob& job);
		static FwAnswer storeBlock(FwStoreJob& job, const std::vector<uint8_t>& data);   // block 0: verify
		static CCMessage::FwResult apply(FwStoreJob& job);
	private:
		friend class FwStoreJob;
		static void jobDestroyed(FwStoreJob& job);     // any thread, never throws
		static void restartDevice(uint32_t version);   // placeholder: logs only; version of the job
};
```

| Hàm | Trả về | Gọi từ |
|---|---|---|
| `Init` | `false` (đã ghi lý do): đã init, thiếu `store`/`random32`, không tạo được thread | `main` |
| `acceptOpen` | `Run` (job Open); `Reply Ok` cùng session (lặp, mục 4.5); `Reply VersionInvalid`, `DataInvalid` hoặc `Busy`, session 0; `Drop` | worker |
| `acceptBlock` | `Run` (job Write hoặc Verify); `Reply` `Ok`, `WrongBlock`, `DataInvalid`, `UnknownSession` kèm block (4.5); `Drop` | worker |
| `acceptApply` | `Run` (job Apply; version ở `job->version()`); `Reply` `UnknownSession`, `UnfinishImage`, `Ongoing`; `Drop` | worker |
| `status` | `Idle`, `Receiving`, `Ongoing` | worker |
| `abort` | `Ok`, `UnknownSession`, `Ongoing` | worker |
| `applyResult` | `true` và `out` = `Ok`/`ApplyFail` khi việc apply đã xong | worker |
| `finishApply` | không; gọi `restartDevice()` một lần nếu apply xong với `Ok`; chưa xong hoặc đã gọi thì không làm gì | worker |
| `open` | `Reply Ok` + session; `Reply WriteFail`; `Drop` (module đã dừng) | pool |
| `storeBlock` | `Reply` `Ok`, `WriteFail`, `CrcMismatch`, `UnknownSession`; `Drop` | pool |
| `apply` | `Ok` hoặc `ApplyFail` | pool |

Bên trong `FirmwareMgmt.cpp`, theo khuôn `PerformanceMgmt`:

```cpp
namespace {
	struct FwCore {
		std::shared_ptr<IFirmwareStore>     store;
		std::function<uint32_t()>           random32;
		std::chrono::milliseconds           period;      // min(10 s, session limit)
		std::unique_ptr<CCThread::IThread>  cleaner;     // main thread only
		// ~FwCore() stops and joins the cleaner: an app that exits without Stop() is safe
	};
	std::shared_ptr<FwCore> gCore;                       // std::atomic_load / store / exchange
	std::atomic<uint32_t>   gRestartRequests{0};
}
```

Mọi hàm chặn lấy `auto core = std::atomic_load(&gCore)` trước, nên kho còn sống tới hết lời gọi. `gCore` rỗng (module chưa nạp, hoặc đã unload): `accept...` trả `Drop`, `status` trả `Idle`, `abort` trả `UnknownSession`. Router không gỡ được handler, nên sau unload (hoặc load hỏng ở bước 6 mục 4.10) gói vẫn tới được các hàm này: `FwUpdateRequest`, `FwDataRequest`, `FwUpdateApply` bị bỏ, `FwUpdateStatus` được trả `Idle`, `FwUpdateAbort` được trả `UnknownSession`.

```text
Init(cfg):
  refuse if gCore != null, or !cfg.store, or !cfg.random32; zero limits -> defaults
  store->discard()                 // image left over from the previous run; WARN on failure
  running = store->runningVersion()
  session.start(running, limits)
  create + start cleaner thread    // does not start: session.reset(), return false
  atomic_store(gCore)
Stop():   if core: session.stop(); core->cleaner->join()     // join outside the lock; idempotent
Reset():  Stop(); session.reset(); atomic_exchange(gCore, null); gRestartRequests = 0

acceptOpen(info, from):
  s = random32() twice -> u64, 0 becomes 1       // outside the lock; throws -> Drop, log
  return session.acceptOpen(info, from, s)       // the refusal reason is logged outside the lock

open(job):
  if job.op() != Open: return Drop
  r = store->begin(job.length())                              // an exception is kIoError (C7)
  if r != kOk: store->discard()                               // may follow a failed begin()
  return session.openDone(job, r)

storeBlock(job, data):
  if job.op() == Write:  r = data.size() != job.len() ? kIoError          // -> WriteFail
                             : store->write(job.offset(), data.data(), data.size())
                       if r != kOk: store->discard()            // the job still holds the right
                       return session.writeDone(job, r)
  if job.op() != Verify: return Drop
  else:                r = store->verify(job.length(), job.crc(), *job.mCancel)
                       if r != kOk && r != kCancelled: store->discard()
                       return session.verifyDone(job, r)

apply(job):
  if job.op() != Apply:           return ApplyFail
  if !session.applyStarted(job):  return ApplyFail     // after stop() or an old job: the store is not touched
  guard: its destructor calls session.applyDone(job, ok), ok = false until set       // S2: always
         // applyDone: ONE lock hold: result recorded, right released,
         //            mRunning = job.version() if ok, state -> Idle
  r = store->apply(job.version())       // try/catch (C7): an exception is kIoError
  if r == kOk:
      ok = true                         // from here on the result is Ok, whatever throws
      try CCPeer::LocalPeerMgmt::setFwVersion(job.version())   // FIRST, outside the lock, still Applying
      catch: log ERROR
  else:
      store->discard()                  // try/catch
  return ok ? Ok : ApplyFail            // the guard runs before the caller sees the value

finishApply(job):                      // after the notify was sent
  if session.takeRestart(*job): restartDevice(job->version())   // true once: Done, Ok, module not stopped

restartDevice(version):                // the one place to replace
  // Called from a worker callback: a real restart may only set a flag or wake the app; it must not
  // throw or shut the system down here.
  ++gRestartRequests
  LogPrint(WARN_LOG, "firmware update: restart needed after applying version %s (not implemented)", version)   // the job's version
```

Thứ tự sau apply (Lang chốt 28/12, HLD 5.5): `setFwVersion`, rồi một lần giữ khóa nhận version và về Idle, rồi notify, rồi `restartDevice()`. Nhờ vậy client thấy `Idle` thì `getdeviceinfo` chắc chắn đã trả version mới (J11). Exception sau khi kho đã áp dụng xong (ví dụ ở `setFwVersion`) thì kết quả vẫn là `OK` và phiên về Idle, vì ảnh đã được áp dụng [GIẢ ĐỊNH của Dũng, HLD 5.5]; riêng lần đó `getdeviceinfo` có thể còn trả version cũ; trong khoảng giữa, `getdeviceinfo` trả version mới lúc `status` còn `Ongoing`, vô hại. Khi thay bằng khởi động lại thật, sửa thân `restartDevice()` (chạy trên worker: chỉ đặt cờ hoặc đánh thức app) và xem lại việc phiên mới mở được trước khi khởi động lại.

### 4.4 `FirmwareUpdateSession` và `FwStoreJob`

```cpp
namespace CCFirmware {
	// FwStoreJob: FirmwareTypes.h (4.2). Only the session writes its fields.

	struct FwCleanup {
		std::shared_ptr<FwStoreJob> discard;        // set: call store->discard(), then drop it
		bool expired = false;                       // a session was just closed (for the log)
		bool stop = false;
	};

	class FirmwareUpdateSession {
		public:
			static FirmwareUpdateSession& instance();   // new'ed once, never destroyed
			// main thread
			void start(uint32_t running, uint32_t maxImageSize, uint64_t sessionMs);
			void stop();                             // mAccepting = false, *mCancel = true, notifyAll
			void reset();                            // initial state, for tests and reload; epoch keeps growing
			// workers
			FwAnswer acceptOpen (const FwImageInfo& info, const CCPeer::PeerPtr& from, uint64_t newSession);
			FwAnswer acceptBlock(uint64_t session, const CCPeer::PeerPtr& from, uint32_t block,
			                     uint16_t declaredLen, size_t len);
			FwAnswer acceptApply(uint64_t session, const CCPeer::PeerPtr& from);
			CCMessage::FwResult status(uint64_t session, const CCPeer::PeerPtr& from);
			CCMessage::FwResult abort (uint64_t session, const CCPeer::PeerPtr& from);
			bool applyResult(const FwStoreJob& job, CCMessage::FwResult& out);
			bool takeRestart(FwStoreJob& job);       // once per job
			// pool
			FwAnswer openDone  (FwStoreJob& job, FwStoreResult r);
			FwAnswer writeDone (FwStoreJob& job, FwStoreResult r);
			FwAnswer verifyDone(FwStoreJob& job, FwStoreResult r);
			bool     applyStarted(FwStoreJob& job);  // false: stopped; the job is Done with ApplyFail
			void     applyDone(FwStoreJob& job, bool ok);
			// cleaner thread: sleeps until there is something to do
			FwCleanup waitForCleanup(std::chrono::milliseconds period);
			void backOff(std::chrono::milliseconds time);   // after an exception; stop() ends it
			// any thread
			uint32_t runningVersion();
			void jobDestroyed(FwStoreJob& job);
		private:
			FirmwareUpdateSession();
			bool inSessionLocked(uint64_t session, const CCPeer::PeerPtr& from) const;
			void issueLocked(FwStoreJob& job, FwStoreJob::Op op);   // mHolder = job.mRightId = ++mRightSeq; epoch
			void releaseLocked(FwStoreJob& job);     // only if job.mRightId == mHolder
			struct Dropped { CCPeer::PeerPtr owner; std::shared_ptr<std::atomic<bool>> cancel; };
			bool expiredLocked(std::chrono::steady_clock::time_point now) const;
			void closeLocked(Dropped& out);          // Idle, ++mEpoch, *mCancel = true

			std::unique_ptr<CCLock::ILock>      mLock;
			std::unique_ptr<CCLock::ICondition> mCond;       // wakes the cleaner

			bool     mAccepting = false;
			uint32_t mRunning = 0, mMaxImageSize = 0;
			std::chrono::milliseconds mSessionTimeout{300000};

			FwState  mState = FwState::Idle;
			uint64_t mSession = 0;                   // also set while the store is opening
			CCPeer::PeerPtr mOwner;
			uint32_t mVersion = 0, mLength = 0, mCrc = 0;
			uint32_t mNextBlock = 1;                 // 0 once all bytes are stored
			uint32_t mReceived = 0;
			bool     mImageComplete = false;         // CRC checked and equal
			std::chrono::steady_clock::time_point mOpenedAt;   // set by openDone

			uint64_t mHolder = 0;                    // 0: the store is free
			uint64_t mRightSeq = 0, mEpoch = 0;
			bool     mOpening = false;               // the holder is an Open job (state still Idle)
			uint64_t mDiscardSession = 0;            // F5: session whose image must be removed
			std::shared_ptr<std::atomic<bool>> mCancel;      // flag of the running verify
			std::chrono::steady_clock::time_point mLastRefusalLog;
			std::chrono::steady_clock::time_point mLastOpenFailureLog;   // store cannot open: its own limit
	};
}
```

**Đúng phiên** = `mState != Idle && session == mSession && from && mOwner->sameAddress(*from)`. **Lần mở lặp** = `(mOpening || mState != Idle)` và `from` cùng địa chỉ `mOwner` và `version`, `length`, `crc` đúng bằng của phiên (S6: ở Idle thường, `mOwner` rỗng và không xét lặp). **Quá hạn** = `mState == Receiving && now - mOpenedAt >= mSessionTimeout`.

Singleton được `new` một lần và không bao giờ bị hủy, nên lời gọi muộn lúc tiến trình thoát không chạm vùng nhớ đã giải phóng; `reset()` đưa về trạng thái đầu.

`FwStoreJob` có thể bị hủy trên **bất kỳ thread nào**: worker, pool, và **`main`** (khi `BlockingPool::stop()` bỏ hàng đợi). Destructor chỉ lấy khóa của module và không ném.

### 4.5 Trạng thái và bảng chuyển

Với bên ngoài vẫn chỉ có ba trạng thái; "Đang mở" là trạng thái nội bộ (`mState == Idle && mOpening`).

```mermaid
stateDiagram-v2
    state "Đang mở (ngoài nhìn là Idle)" as DangMo
    [*] --> Idle
    Idle --> DangMo: acceptOpen hợp lệ
    DangMo --> Idle: begin lỗi, hoặc job Open bị hủy khi chưa chạy
    DangMo --> Receiving: openDone kOk
    Receiving --> Receiving: khối ghi được, hoặc khối 0 đúng (ảnh đã đủ)
    Receiving --> Idle: ghi lỗi, CRC sai, hủy, hết 5 phút từ lúc mở xong
    Receiving --> Applying: acceptApply khi ảnh đã đủ
    Applying --> Receiving: job Apply bị hủy khi chưa chạy
    Applying --> Idle: apply xong (thành công thì đã nhận version mới)
```

Cột: **I** = Idle (kho rảnh hoặc chỉ chờ dọn); **Mở** = đang mở; **I-cũ** = Idle, kho còn bận vì việc của phiên đã hủy; **R** = Receiving, chưa đủ byte, kho rảnh; **R-bận** = đang ghi hoặc kiểm CRC; **Đủ-chưa kiểm** = đủ byte, chưa kiểm CRC; **Đã kiểm** = `mImageComplete`; **A** = Applying. `Wb` = `WrongBlock`, `US` = `UnknownSession`, `DI` = `DataInvalid`; số sau dấu phẩy là block trong reply.

**`acceptOpen`** (xét theo thứ tự; `!mAccepting`, `from` rỗng hoặc không `sendable()`: Drop ở mọi cột). **Trước bảng:** phiên quá hạn mà kho rảnh thì đóng phiên cũ (`closeLocked`, `mDiscardSession`), rồi xử lý request, kể cả gói lặp, như cột I; không bao giờ trả `Ok` cho phiên đã hết hạn (HLD 5.4). Quá hạn mà kho đang bận thì không đóng được ngay: lần mở lặp trả `Busy` (không bao giờ `Ok` cho phiên đã hết hạn).

| Điều kiện | I | Mở | I-cũ | R, R-bận, Đủ, Đã kiểm | A |
|---|---|---|---|---|---|
| lần mở lặp | | **Drop** (F1) | | `mReceived == 0`: `Ok` + `mSession` (F1); ngược lại `Busy` | `Busy` |
| đang có phiên hoặc kho bận (bên khác hoặc ảnh khác) | | `Busy` | `Busy` | `Busy` | `Busy` |
| `length == 0` hoặc `> mMaxImageSize` | `DI`, ghi lý do | | | | |
| `version <= mRunning` | `VersionInvalid`, ghi lý do (Lang chốt) | | | | |
| còn lại | Run(Open): lưu owner, version, length, crc, `mSession`; `mOpening` | | | | |

Session trong reply `Busy`, `DI`, `VersionInvalid`, `WriteFail` bằng 0. Hai ô lặp là Lang chốt 28/12. Không gói nào làm mới hạn. Kho không mở được hoặc hết chỗ chỉ biết sau khi chạy job: `openDone` trả `WriteFail` [GIẢ ĐỊNH].

**`acceptBlock`** — thứ tự: phiên, hạn phiên, kho bận, độ dài, số khối, tổng byte. "Độ dài sai": `declaredLen != len`; `block != 0 && declaredLen == 0`; `block == 0 && declaredLen != 0`. "Vượt": khối đúng thứ tự mà `len > mLength - mReceived`.

| Gói | I, Mở, I-cũ | R | R-bận | Đủ-chưa kiểm | Đã kiểm | A |
|---|---|---|---|---|---|---|
| sai số phiên hoặc khác địa chỉ | US, 0 | US, 0 | US, 0 | US, 0 | US, 0 | US, 0 |
| đúng phiên, phiên quá hạn | — | đóng phiên, US, 0 | Drop | đóng phiên, US, 0 | đóng phiên, US, 0 | xem cột (không có hạn) |
| đúng phiên, độ dài sai | — | DI, `mNextBlock` | **Drop** | DI, 0 | DI, 0 | DI, 0 |
| `block != mNextBlock` (gửi lại, nhảy cóc, khối 0 khi chưa đủ byte; khi đủ byte là mọi khối khác 0) | — | Wb, `mNextBlock` | Drop | Wb, 0 | Wb, 0 | Wb, 0 |
| khối đang chờ, vượt `length` | — | DI, `mNextBlock` | Drop | không có | không có | không có |
| khối đang chờ, hợp lệ | — | Run(Write): `offset = mReceived` | Drop | không có | không có | không có |
| khối 0 khi `mNextBlock == 0` | — | không có | Drop | Run(Verify), `mCancel = job.mCancel` | `Ok`, 0 | `Ok`, 0 |

Gói bị `DI` hoặc `Wb` không đổi trạng thái, không ghi byte nào. Khi đủ byte, "khối đang chờ" là **0** (F7): client mất reply của khối cuối, gửi lại, nhận `Wb, 0` và gửi khối 0.

**`acceptApply`, `status`, `abort`**

| Hàm | I, Mở, I-cũ | sai phiên | R | R-bận | Đủ-chưa kiểm | Đã kiểm | A |
|---|---|---|---|---|---|---|---|
| `acceptApply` | US | US | `UnfinishImage` | Drop | `UnfinishImage` | Run(Apply), sang A | `Ongoing` |
| `status` | `Idle` | `Idle` | `Receiving` | `Receiving` | `Receiving` | `Receiving` | `Ongoing` |
| `abort` | US | US | `Ok`, đóng | `Ok`, đóng | `Ok`, đóng | `Ok`, đóng | `Ongoing`, không đổi |

`acceptApply` cũng kiểm hạn phiên trước (quá hạn và kho rảnh: đóng phiên, US). Đang ghi hoặc kiểm CRC lúc hết hạn: việc đó chạy xong và được trả lời theo bảng dưới, phiên đóng ngay sau đó (thread dọn được đánh thức khi trả quyền). "Đóng" do `abort` hoặc hết hạn: `closeLocked` (bật cờ ngắt), `mDiscardSession = session vừa đóng`, đánh thức thread dọn.

**Kết quả việc chặn** — mọi dòng gọi `releaseLocked(job)` **trong cùng lần giữ khóa** với việc đổi trạng thái (C5).

| Hàm | `!mAccepting` | job cũ (`job.mEpoch != mEpoch`) | `kOk` | lỗi |
|---|---|---|---|---|
| `openDone` | Drop | Drop | sang R, `mNextBlock = 1`, `mReceived = 0`, `mImageComplete = false`, `mOpenedAt = now`, **xóa `mDiscardSession`** (F5); `Ok` + session | ở lại I, ghi lý do (mốc giới hạn log riêng); `WriteFail`, 0 |
| `writeDone` | Drop | US, 0 | `mReceived = offset() + len()`; `mNextBlock = đủ byte ? 0 : mNextBlock + 1`; `Ok`, `job.block()` | đóng phiên; `WriteFail`, `job.block()` |
| `verifyDone` | Drop | US, 0 | `mImageComplete = true`; `Ok`, 0 | `kCrcMismatch`: đóng, `CrcMismatch`, 0. `kCancelled` mà phiên còn: Drop. Lỗi khác: đóng, `WriteFail`, 0 (HLD 3.4) |

`openDone` đặt `mOpening = false`. Đóng phiên ở hai dòng lỗi không đặt `mDiscardSession` (ảnh đã xóa trong `storeBlock`).

**Job Open, Write, Verify bị hủy khi chưa chạy** (pool đầy, hoặc hàng đợi bị bỏ) — `jobDestroyed`, chỉ khi job còn giữ quyền:

| Job | Kết quả |
|---|---|
| Open, chưa sang Receiving (S1) | trả quyền, **xóa `mOpening`, `mSession`, `mOwner`** (`PeerPtr` hủy ngoài khóa): lần mở sau được nhận |
| Write | trả quyền; `mNextBlock`, `mReceived` giữ nguyên, khối gửi lại được ghi |
| Verify | trả quyền, bỏ `mCancel`; `mImageComplete` vẫn `false`, khối 0 gửi lại được kiểm |

**Job Apply (F4)** — `mStage` chỉ đổi dưới khóa:

| Lúc job bị hủy | Kết quả |
|---|---|
| `NotStarted` (pool đầy, hoặc hàng đợi bị bỏ) | về Receiving, giữ `mImageComplete`; hạn phiên không đổi nên có thể đóng ngay nếu đã quá |
| `Running` | giữ Applying (thực tế không xảy ra: lambda đang chạy giữ một tham chiếu) |
| `Done` | không làm gì: phiên đã Idle từ `applyDone` |

`applyStarted`: `!mAccepting` hoặc job cũ (khác epoch) thì `mStage = Done`, `mResult = ApplyFail`, trả quyền, trả `false`, và đóng phiên nếu job đúng epoch (F9); ngược lại `Running`. `applyDone`, **trong một lần giữ khóa**: `mStage = Done`, ghi `mResult` (F3), trả quyền, `ok` thì `mRunning = job.version()`, đúng epoch thì `closeLocked` (về Idle). Không xét `mAccepting`. `takeRestart`: `true` đúng một lần khi `Done`, `mResult == Ok`, `mAccepting`, `!mRestartTaken`.

Hệ quả: từ đây phiên mới mở được ngay cả khi notify còn đang gửi; `FwApplyCommand` cũ chỉ dùng job và version của nó nên không đụng phiên mới.

### 4.6 Khóa, thread, thread dọn

| Việc | Thread |
|---|---|
| `accept...`, `status`, `abort`, `applyResult`, `finishApply` | worker (nhiều worker cùng lúc được) |
| `open`, `storeBlock`, `apply` | blocking pool |
| Đóng phiên quá hạn, xóa ảnh dở | thread dọn |
| `Init`, `Stop`, `Reset` | `main` |

`FwStoreJob` được `make_shared` trước `LockGuard`; job không dùng tới có `mIssued = false` nên destructor không lấy khóa.

Thread dọn tạo qua `ThreadFactory` trong `Init`, `join` trong `Stop`, không chạm command, worker, transport. Thân vòng lặp bọc `try/catch`.

```text
loop:
  c = session.waitForCleanup(min(10 s, sessionTimeout))      // the period
  if c.stop: return
  if c.expired: INFO "firmware update: session closed, timed out"      // no session number (C8)
  if c.discard: store->discard() (WARN on failure); c.discard.reset()  // gives the right back
  on exception: log ERROR, session.backOff(1 s)        // a lasting failure must not spin

waitForCleanup(period):
  { lock: if !mAccepting: return stop }        // before any allocation: stopping must not depend on it
  job = make_shared<FwStoreJob>()
then under the lock, in a predicate loop:
  if !mAccepting: return stop
  if mState == Receiving && mHolder == 0 && expiredLocked(now):
        mDiscardSession = mSession; closeLocked(); report expired
  if mDiscardSession != 0 && mHolder == 0:        // F5: checked and taken in one lock hold
        issueLocked(*job, Discard); mDiscardSession = 0; return job
  if expired: return
  until = now + period
  if mState == Receiving && !expiredLocked(now): until = min(until, mOpenedAt + mSessionTimeout)
  mCond->waitUntil(*mLock, until)              // wakes at the session limit, not a period later

expiredLocked(now) = now - mOpenedAt >= mSessionTimeout        // only used in Receiving
```

Thread dọn được đánh thức khi `closeLocked` từ `abort` hoặc từ một gói phát hiện quá hạn, và khi `releaseLocked` có `mDiscardSession` hoặc phiên đã quá hạn. Đang ghi, đang kiểm CRC và Applying không bị đóng. **Hạn phiên (Lang chốt 28/12: "một phiên chỉ 5 phút"):** tính từ lúc mở kho xong, không gói nào làm mới; mặc định 300 giây, cấu hình bằng `session_timeout_s`; chỉ áp cho giai đoạn Receiving [GIẢ ĐỊNH của Quân].

**Hai hạn chờ (S7):** ghi một khối, server cho job 10 giây, client chờ 4 lần × 2 giây = 8 giây; kiểm CRC, server cho 300 giây, client chờ 4 lần × 60 giây = 240 giây. Đĩa đứng thì client báo `NoReply` trước khi server bỏ cuộc. Không đổi giá trị. Cả truyền, kiểm CRC và lệnh apply còn phải nằm trong hạn phiên.

Log từ chối mở phiên: WARN, tối đa một dòng mỗi 5 giây, ghi lý do thật.

### 4.7 Kho lưu

```cpp
// Storage behind a firmware update, called by FirmwareMgmt only. No method throws.
// begin/write/verify/apply run on blocking-pool threads, discard on a pool thread, the cleaner
// thread, or the main thread (Init). Never two at the same time. Every blocking call inside
// needs its own timeout.
class IFirmwareStore {
	public:
		virtual ~IFirmwareStore() = default;
		virtual FwStoreResult begin(uint32_t length) = 0;    // room for length bytes, drops any staged image
		virtual FwStoreResult write(uint32_t offset, const uint8_t* data, size_t len) = 0;
		virtual FwStoreResult verify(uint32_t length, uint32_t crc, const std::atomic<bool>& cancel) = 0;
		virtual FwStoreResult apply(uint32_t version) = 0;   // all or nothing
		virtual FwStoreResult discard() = 0;                 // valid with nothing staged; may follow a failed begin()
		virtual uint32_t      runningVersion() = 0;          // called once by Init
};
```

`FileFirmwareStore` lấy lại từ `git show a3c0382^:platform/firmwaremgmt/FileFirmwareStore.h` và `.cpp`:

- **Giữ nguyên `open()`** (main, một lần): `dir` tuyệt đối, không `.`/`..`, không là `/`; chỉ kiểm thư mục tồn tại và mở được (Lang 29/12/2026, QĐ-077: không còn kiểm chủ sở hữu, quyền ghi của nhóm/người khác, thư mục cha hay liên kết); tạo cấp cuối quyền `0700` nếu chưa có; giữ fd thư mục.
- **Khóa thư mục (mới so với version 1, review A-1 của Tú):** cuối bước kiểm thư mục, trước khi đọc hay xóa file nào, `open()` lấy `flock(LOCK_EX | LOCK_NB)` trên fd thư mục. Tiến trình thứ hai trên cùng thư mục nhận `false` kèm dòng log "another process uses this directory", không chạm file nào. Khóa tự nhả khi kho bị hủy hoặc tiến trình chết. Ca `fw2_file_store_lock`.
- **Tên file cố định:** `staged.img`, `current.img`, `running.version`, `running.version.tmp`; truy cập qua `openat`/`renameat`/`unlinkat`; tạo mới `O_EXCL|O_NOFOLLOW`, quyền `0600`.
- **`begin`:** `length > maxImageSize` hoặc đĩa trống dưới `length + 16 MiB` thì `kNoSpace`; `posix_fallocate` giữ chỗ.
- **`write`:** kiểm `offset`/`len`; `pwrite` đủ; `ENOSPC`, `EDQUOT`, `EFBIG` thành `kNoSpace`.
- **`verify`:** `fdatasync`, đọc lại từng đoạn 64 KiB, `CCUtils::crc32Update`, dừng sớm khi `cancel`.
- **`apply`:** chỉ khi đã `verify` đúng; ghi `.tmp`, `fsync`, đổi tên ảnh rồi đổi tên version, `fsync` thư mục; **chỉ ghi file, không cài đặt**.
- **`discard`:** đóng và xóa `staged.img`; không chạm `current.img`.
- **Đổi so với version 1:** bỏ `applyBudgetMs` và đoạn đo thời gian; dùng `FwVersion.h` mới; chữ ký theo giao diện trên.

Cấu hình: `dir`, `defaultVersion` (khi chưa có `running.version`), `maxImageSize`, `reserveBytes`. `running.version` hỏng thì `open()` thất bại.

**Giới hạn của kho mẫu (F14):** `apply` đổi tên hai file; lần đổi thứ hai lỗi thì `current.img` đã là ảnh mới mà version cũ, và server báo `ApplyFail`. Không "all or nothing" hoàn toàn; kho thật phải làm một bước chốt duy nhất.

`kNoSpace`, `kIoError` khi `begin` hoặc `write` đều thành `WriteFail`. App phải bỏ qua `SIGXFSZ` (LLD client, phần `server.cpp`).

### 4.8 Command phía server (`FwResponderCommands.*`)

Năm lớp `final`, constructor mặc định, mỗi request một command. Không command nào đọc trạng thái hay gọi kho. `onMessage` trả `CMD_STOP`, riêng `FwApplyCommand` trả `CMD_CONTINUE` (4.9).

```cpp
struct FwAnswerResult : CCWorker::JobResult { CCFirmware::FwAnswer answer; };

constexpr uint64_t kFwOpenJobMs     = 10000;
constexpr uint64_t kFwWriteJobMs    = 10000;     // client: 4 x 2 s, see 4.6 (S7)
constexpr uint64_t kFwVerifyJobMs   = 300000;    // client: 4 x 60 s, see 4.6 (S7)
constexpr uint64_t kFwApplyJobMs    = 86400000;   // this command has to send the notify
constexpr uint64_t kFwApplyPollMs   = 2000;       // F3: ask again, the JobResult may be dropped
constexpr uint64_t kFwNotifyGapMs   = 10;         // F13: between two batches
constexpr size_t   kFwNotifyBatch   = 32;
```

| Command | `onStart` | `onJobResult` / `onJobTimeout` |
|---|---|---|
| `FwUpdateOpenCommand` | `acceptOpen({version, length, crc}, ctx.requestPeer())`. `Reply`: `FwUpdateReply::set(status, session)`, STOP. `Drop`: STOP. `Run`: `runBlocking(open, kFwOpenJobMs)`; trả 0 thì STOP | `Reply` thì `ctx.reply`; `JobError` thì log; STOP. Timeout: log, STOP, không trả lời |
| `FwDataCommand` | `acceptBlock(session, from, block, declaredLength(), data().size())`, như trên với `FwDataReply::set(status, block)`. `Run`: chép `data` vào lambda, hạn `block == 0 ? kFwVerifyJobMs : kFwWriteJobMs` | như trên |
| `FwApplyCommand` | 4.9 | 4.9 |
| `FwStatusCommand` | `FwUpdateStatusReply::setStatus(status(...))`, `ctx.reply`, STOP | — |
| `FwAbortCommand` | `FwUpdateAbortReply::setStatus(abort(...))`, `ctx.reply`, STOP | — |

Lambda chỉ bắt giá trị chép ra và `shared_ptr<FwStoreJob>`, không bắt `this`, `ctx`, con trỏ tới bản tin:

```cpp
auto job  = a.job;
auto data = req->data();                               // copy
const uint64_t id = ctx.runBlocking([job, data = std::move(data)] {
	auto r = std::make_unique<FwAnswerResult>();
	r->answer = FirmwareMgmt::storeBlock(*job, data);
	return std::unique_ptr<CCWorker::JobResult>(std::move(r));
}, timeoutMs);
return id != 0 ? CMD_CONTINUE : CMD_STOP;              // 0: job destroyed, the right is given back
```

Với open và ghi khối, `JobResult` rơi hoặc hết hạn chỉ làm mất reply: trạng thái đã đúng, client gửi lại.

```mermaid
sequenceDiagram
  participant N as Thread nhận
  participant W as Worker (FwDataCommand)
  participant S as FirmwareUpdateSession
  participant B as Blocking pool (FirmwareMgmt)
  participant K as Kho lưu
  N->>W: tạo command cho khối N
  W->>S: acceptBlock (qua FirmwareMgmt)
  Note over S: giữ khóa: đúng phiên, kho rảnh, đúng khối, cấp quyền
  S-->>W: Run, job Write
  W->>B: runBlocking(storeBlock)
  N->>W: khối N gửi lại (command khác)
  W->>S: acceptBlock
  S-->>W: Drop
  B->>K: write (không giữ khóa)
  B->>S: writeDone
  Note over S: giữ khóa: chờ khối N+1, trả quyền
  B-->>W: onJobResult
  W-->>N: ctx.reply (Ok, N)
```

### 4.9 Apply, notify, khởi động lại

`FwApplyCommand` giữ: `std::shared_ptr<FwStoreJob> mJob; uint64_t mPollTimer, mBatchTimer; std::vector<RemotePeer> mPeers; size_t mNext; bool mNotifying;`. Version của notify là `mJob->version()` (chỉ ghi một lần khi cấp).

```text
onStart:
  a = acceptApply(session, from)
  Reply -> ctx.reply(FwUpdateApplyReply(a.status)); STOP
  Drop  -> STOP
  Run   -> mJob = a.job
           mPollTimer = ctx.startTimer(kFwApplyPollMs)          // timer BEFORE the job (HLD 5.5):
                                       // if this throws nothing is queued, the client can ask again
           id = ctx.runBlocking(apply(*job), kFwApplyJobMs)     // then queue the job
           if id == 0: STOP            // no reply; the job dies NotStarted -> Receiving again
           try ctx.reply(FwUpdateApplyReply(Ok))                // THEN answer
           false or throws: log ERROR  // S2: go on and apply; the command still owes notify and restart
           CONTINUE

onMessage: CONTINUE                    // no request is sent from here
onJobResult:
  if mNotifying: CONTINUE              // S3: late JobResult, the batches are already running
  notifyIfDone(jobEnded = true)
onTimeout(timerId):
  if mNotifying: if timerId == mBatchTimer: sendBatch(); else CONTINUE     // S3
  else if timerId == mPollTimer: notifyIfDone(jobEnded = false); else CONTINUE

notifyIfDone(jobEnded):
  cancel the poll timer
  if !applyResult(mJob, result):                               // F3; set together with Idle
      if !jobEnded:                    // only onTimeout arms the timer again
          try mPollTimer = ctx.startTimer(kFwApplyPollMs)
          catch: log ERROR             // wait for the JobResult
          CONTINUE
      log ERROR; result = ApplyFail    // the job ended without a result: notify and end
  mNotifying = true; mPeers = listOnline(); mNext = 0; sendBatch()

sendBatch:
  for the next kFwNotifyBatch peers: try ctx.sendNotify(FwUpdateApplyNotify(result, mJob->version()), peer)
                                     catch: count it            // one WARN at the end with the count
                                     // message version: mJob->version()
  if peers remain: mBatchTimer = startTimer(kFwNotifyGapMs); CONTINUE
  FirmwareMgmt::finishApply(mJob); STOP                          // restartDevice() if the result is Ok

onJobTimeout: log ERROR; STOP
onShutdown:   see 4.10
~FwApplyCommand: if mJob: try FirmwareMgmt::finishApply(mJob)    // F4: exception in a callback
                          catch: log                                // a destructor must not throw
```

`finishApply` được gọi dù gửi notify lỗi (đếm và đi tiếp) hay callback ném exception (destructor). Khi job chưa xong, `finishApply` không làm gì (chưa có kết quả để khởi động lại); phiên vẫn về Idle trong `apply`. Mỗi peer một lần, không gửi lại.

**Giới hạn đã biết:**

- `runBlocking` đặt hạn của job sau khi pool đã nhận job (`armJob`). Ném ở đó thì command kết thúc trong khi job vẫn chạy: ảnh được áp dụng, không có notify và không khởi động lại.
- Job đang `Running` mà `applyDone` ném thì phiên giữ Applying tới khi khởi động lại tiến trình.

```mermaid
sequenceDiagram
  participant C as Client
  participant A as FwApplyCommand (worker)
  participant F as FirmwareMgmt, phiên
  participant B as Blocking pool
  participant R as RemotePeerMgmt
  participant L as LocalPeerMgmt
  C->>A: FwUpdateApply (session)
  A->>F: acceptApply: sang Applying, cấp job
  A->>A: startTimer 2 giây (trước khi giao job)
  A->>B: runBlocking(apply)
  A-->>C: FwUpdateApplyReply (Ok)
  B->>B: kho áp dụng ảnh (lỗi thì xóa ảnh)
  opt thành công
    B->>L: setFwVersion(version), phiên còn Applying
  end
  B->>F: applyDone: một lần giữ khóa, nhận version mới, về Idle
  alt JobResult tới
    B-->>A: onJobResult
  else JobResult rơi
    A->>F: timer 2 giây: applyResult
  end
  A->>R: listOnline()
  loop mỗi lô 32 peer
    A-)C: FwUpdateApplyNotify (Ok hoặc ApplyFail, version)
  end
  A->>F: finishApply
  opt kết quả Ok
    F->>F: restartDevice: chỉ ghi log
  end
```

### 4.10 Hàm load, ini, khởi động và dừng

```cpp
namespace CCMessaging {
	struct FirmwareConfig {
		bool enabled = true;
		CCFirmware::FileFirmwareStoreConfig file;            // dir empty and no store: feature stays off
		uint32_t maxImageSize     = 128u * 1024u * 1024u;
		uint64_t sessionTimeoutMs = 300000;
		std::shared_ptr<CCFirmware::IFirmwareStore> store;   // optional: an app or test store
	};
	// After WorkerManagement::Init, MessageRouter::Init, loadPeerMgmt; before opening an endpoint.
	// Never throws. All three: main thread only, same rules as loadPerformance().
	LoadResult loadFirmware(FirmwareConfig cfg);
	void stopFirmware();       // between MessageRouter::Stop() and WorkerManagement::Shutdown()
	void unloadFirmware();     // after MessageRouter::Close()

	bool readFirmwareIni(const std::string& path, FirmwareConfig& cfg);   // cfg changes only if true
	// Client side, in FwClientIni.h: bool readFwClientIni(const std::string& path, FwUpdateOptions&).
}
```

`loadFirmware`, **nạp module trước, đăng ký handler sau cùng** (P4: `MessageRouter` không gỡ được handler):

1. `FirmwareMgmt::initialised()` → `kFailed`, xét **trước** cấu hình: load lần hai khi đang chạy luôn `kFailed` và lần đầu vẫn chạy. Sau đó `!enabled` → `kOff`; không có `store` và `file.dir` rỗng → INFO, `kOff` [GIẢ ĐỊNH].
2. Không có blocking pool, hoặc `CCPeer::LocalPeerMgmt::peerId() == 0` (PeerMgmt chưa nạp được, S5: client sẽ luôn `Unverified` và không ai nhận notify) → `kFailed`.
3. `maxImageSize == 0` thành mặc định, **trước khi tạo kho**. Không có `store`: tạo `FileFirmwareStore` (`maxImageSize` đè `file.maxImageSize`), `open()` thất bại → `kFailed`; WARN "writes files and installs nothing". Có `store` thì toàn bộ `file` bị bỏ qua.
4. `FirmwareMgmt::Init` với `random32 = CCWorker::secureRandom32`.
5. Nhớ version cũ của `LocalPeerMgmt`, rồi `setFwVersion(FirmwareMgmt::runningVersion())`, **chỉ khi firmware bật** (các đường `kOff`, `kFailed` ở trên không gọi). Khóa `[peer] fw_version` được giữ làm giá trị ban đầu (Y1), lời gọi này ghi đè nó; firmware tắt thì `getdeviceinfo` vẫn trả giá trị của `[peer]`.
6. `registerFwMessages()` (LLD client, J1), rồi `registerCommand` năm command; hỏng → đường `kFailed` trả lại version cũ, `Reset()`, `kFailed`. Thành công mà version đang chạy là 0 thì WARN (mọi version khác đều được nhận). Handler đã đăng ký không gỡ được, nên còn sót sau load hỏng và sau `unloadFirmware`: ba request đi qua `accept...` (`FwUpdateRequest`, `FwDataRequest`, `FwUpdateApply`) bị bỏ, `FwUpdateStatus` trả `Idle`, `FwUpdateAbort` trả `UnknownSession` (mục 4.3).

Mục `[fwupdate]`, khóa phía server (`CCIni::readSection`):

| Khóa | Giá trị hợp lệ | Ghi vào |
|---|---|---|
| `enabled` | `true`/`false` | `enabled` |
| `dir` | đường dẫn tuyệt đối | `file.dir` |
| `version` | `parseFwVersion` | `file.defaultVersion` |
| `max_image_mb` | 1..1024 | `maxImageSize` |
| `session_timeout_s` | 1..86400, mặc định 300 (Lang chốt giá trị) | `sessionTimeoutMs` |

Khóa phía client (`reply_timeout_ms`, `open_timeout_ms`, `busy_retries`, `busy_retry_ms`, `max_resends`, `block_size`; đọc bởi `readFwClientIni`): server bỏ qua không cảnh báo. Ngược lại `readFwClientIni` bỏ qua không cảnh báo năm khóa ở bảng trên. Khóa khác: WARN, bỏ qua.

Cho ca app (J4): `session_timeout_s = 3` hợp lệ; `dir` dưới `/tmp` được nhận (`/tmp` ghi được bởi mọi người nhưng có sticky bit, thư mục kho do tiến trình tạo quyền `0700`); dòng log của code giả khởi động lại là `firmware update: restart needed after applying version <ver> (not implemented)`.

**Thứ tự khởi động và dừng:** theo bảng chung ở HLD firmware mục 5.6 và HLD PeerMgmt mục 5.13, LLD không chép lại. Điểm phải giữ: `loadPeerMgmt` trước `loadFirmware`; dừng `stopPerformance` → `stopFirmware` → `stopPeerMgmt` rồi mới `Shutdown`.

**Dừng khi đang ghi hoặc kiểm CRC:** `stopFirmware` bật cờ ngắt, `verify` trả `kCancelled` sớm; `Shutdown` chờ việc ghi xong; kết quả bị bỏ; ảnh dở bị xóa ở lần khởi động sau. `stopFirmware` không xóa ảnh, không chờ pool.

**Dừng khi đang apply (F9)**, hai trường hợp:

| Trường hợp | Ảnh | `FwApplyCommand::onShutdown` |
|---|---|---|
| `apply` **đang chạy** trong kho lúc dừng | `Shutdown` chờ, ảnh được áp dụng (`running.version` mới, có hiệu lực ở lần chạy sau) | `applyResult` đúng: gửi notify kết quả thật cho phần peer còn lại, một lượt, rồi `finishApply` (không gọi `restartDevice` vì module đã dừng; version đã cập nhật trong `apply`) |
| `apply` **còn trong hàng đợi** pool, hoặc bắt đầu sau `stopFirmware()` | **Không áp dụng**, dù client đã nhận `Ok` | Gửi `ApplyFail` một lượt [GIẢ ĐỊNH]; job `NotStarted` thì tự trả phiên khi bị hủy |

`onShutdown` không dùng được timer nên gửi hết một lượt. Notify không bảo đảm tới nơi; client vẫn kết luận bằng `getdeviceinfo`.

**Giới hạn đã biết:** kho treo trong một lời gọi thì `Shutdown()` chờ mãi; kho phải tự có hạn. `apply` còn chạy hơn 15 giây sau `stopPeerMgmt` thì `listOnline()` trong `onShutdown` đã lọc hết dòng quá hạn và không gửi được notify (S4, HLD 5.7); client vẫn kết luận bằng `getdeviceinfo`. Không thêm cơ chế.

### 4.11 Giao diện dùng chung (theo LLD client mục 4 và 7)

| Cần | Từ | Dạng dùng ở đây |
|---|---|---|
| `FwResult`, MsgID | client, `message/FwMsgIds.h` | `CCMessage::FwResult::Ok` …, `VersionInvalid = 12`; `MSG_FW_UPDATE_ID`, `MSG_FW_DATA_ID`, `MSG_FW_APPLY_ID`, `MSG_FW_STATUS_ID`, `MSG_FW_ABORT_ID` |
| Bản tin | client, `message/FwMessages.h` | request: `version()`, `length()`, `crc()`; `session()`, `block()`, `declaredLength()`, `data()`. reply: `FwUpdateReply::set(status, session)`, `FwDataReply::set(status, block)`, `setStatus()` cho ba reply chỉ có `status`; `FwUpdateApplyNotify::set(status, version)` |
| Đăng ký | client, `messaging/FwUpdateMessages.h` | `registerFwMessages()` |
| Ini | tách hai file | `FirmwareIni.*` (server, commit 3); `FwClientIni.*` (client, commit 4) (J5) |
| App | client | `server.cpp` theo thứ tự HLD 5.6, bỏ qua `SIGXFSZ`, ini mẫu |
| PeerMgmt | peermgmt | Như mục 1; `LocalPeerMgmt`, `RemotePeerMgmt`, `RemotePeer::peer` thuộc `CCPeer`; test dựng được `UdpPeer`; `setFwVersion` gọi được nhiều lần từ mọi thread |

Đáp ứng giáp ranh của LLD client: J2 (block 0 khi đủ byte, 4.5); J3 (chỉ dùng `declaredLength()` và `data().size()`); J9 (lặp lần mở; hạn mở kho 10 giây, dưới 15 giây của client); J10 (mã từ chối, 4.5); J11 (version đặt trước `Idle`, 4.3).

## 5. Kế hoạch test

File mới: `tests/fw2_session_test.cpp` (gọi thẳng `FirmwareMgmt` với kho giả có "cổng chặn" và chế độ lỗi; peer là `UdpPeer`), `tests/fw2_server_test.cpp` (worker, router, `loadFirmware` với kho giả; request đưa vào bằng `MessageRouter::onReceive`, một kênh giả ghi lại gói server gửi; đường UDP thật do `tests/app_run.sh` phủ), `tests/fw2_store_test.cpp` (thư mục trong `testScratchDir()`). Vân viết từ tài liệu này song song với code.

| Ca | Commit | Kiểm |
|---|---|---|
| `fw2_reply_table` | 2 | Từng ô bảng 4.5, gồm khác địa chỉ, session 0, cột đang mở và cột đủ byte chưa kiểm CRC (block 0). **Dữ liệu không tin cậy** (gộp `fw2_block_bad_length`): khai 0, khai lệch, khối 0 có dữ liệu, vượt `length`, `block = 0xFFFFFFFF`: không ghi byte nào, sau đó truyền tiếp được |
| `fw2_open_refused` | 2 | **Dữ liệu không tin cậy:** `length` 0, `0xFFFFFFFF`, vượt giới hạn: `DataInvalid`; version bằng và thấp hơn: `VersionInvalid`; kho không bị gọi. `begin` trả `kNoSpace`, `kIoError`, ném exception: `WriteFail`, vẫn Idle |
| `fw2_open_repeat` | 2 | **Mở kho chậm hơn 2 giây** (cổng chặn): lặp bị Drop, kho chỉ mở một lần, bên khác hoặc khác một trong ba trường `Busy`; thả cổng: lặp nhận `Ok` cùng session; sau khối 1 thì `Busy` |
| `fw2_open_job_rejected` | 2 | **S1:** pool từ chối job Open (`runBlocking` trả 0, job bị hủy khi chưa chạy): sau đó cùng bên và bên khác mở lại được, không còn `Drop` hay `Busy` |
| `fw2_block_repeat_written_once` | 2 | Gửi lại, nhảy cóc: `WrongBlock` kèm khối đang chờ; số lần `write` đúng; **mất reply khối cuối**: gửi lại nhận block 0, khối 0 xong. Khối 0 gửi lại sau `Ok` (gộp): `Ok`, `verify` đúng một lần, cả khi Applying |
| `fw2_bad_image_closes_session` | 2 | (gộp CRC sai và lỗi ghi) `CrcMismatch`; `write` lỗi và ném exception: `WriteFail`; đều `discard`, Idle, mở phiên mới được |
| `fw2_drop_while_store_busy` | 2 | **Tranh chấp:** chặn `write`, `verify`: gói lặp bị Drop, kho không bị gọi chồng. Hủy job Open, Write, Verify chưa chạy (pool đầy): quyền được trả, Open thì mở lại được; job Apply thì về Receiving |
| `fw2_abort_during_write` | 2 | **Tranh chấp:** hủy lúc `write` chặn: `Ok`, mở lúc đó `Busy`; thả cổng: `UnknownSession`, ảnh bị xóa. Lặp với `verify`: thấy cờ ngắt của đúng job. **Hủy rồi mở ngay phiên mới** (kho rảnh): `discard` không xóa ảnh của phiên mới |
| `fw2_session_timeout` | 2 | Hạn rút ngắn: phiên đóng đúng hạn **kể cả khi khối đúng vẫn đang tới đều**; gói sau nhận `UnknownSession`, `discard`, mở phiên mới được; `FwUpdateRequest` lặp sau hạn mở phiên mới, `session` khác; đang kiểm CRC lúc hết hạn thì chờ xong mới đóng; Applying không bị đóng; `Stop` trả về ngay |
| `fw2_file_store` | 2 | `dir` tương đối, có `..`, là `/`, thư mục cha không tồn tại: `open` thất bại; qua liên kết hoặc nhóm ghi được: `open` được (QĐ-077); begin/write/verify/apply/discard; quyền `0600`; `running.version`; `cancel` |
| `fw2_apply_order_and_notify` | 3 | 40 peer online (hai lô): reply `Ok` tới trước; lúc kho chặn thì `status`, `abort`, apply lại đều `Ongoing`. **Thứ tự mới:** khi `status` trả `Idle` thì `LocalPeerMgmt` và `FirmwareMgmt` đã có version mới; lúc notify đầu tiên đi ra thì `status` đã `Idle` và `restartRequests() == 0`; sau lô cuối thì `== 1`; mỗi peer một notify, đúng version. Mở ảnh version thấp hơn hoặc bằng bản vừa apply: `VersionInvalid` |
| `fw2_apply_fail_notifies` | 3 | `ApplyFail` trong notify, version không đổi, `discard`, không restart. **Gửi notify ném exception** (`ISender` giả): các peer khác vẫn nhận, vẫn về Idle. `store->apply` ném exception: phiên về Idle, `ApplyFail` (S2) |
| `fw2_apply_result_lost` | 3 | **Rơi `JobResult`:** một worker, hàng đợi nhỏ, chặn worker và làm đầy lúc apply xong (`droppedJobResult == 1`): vẫn có notify sau tối đa khoảng 2 giây, về Idle |
| `fw2_shutdown_apply` | 3 | (gộp) **Đang chạy:** dừng đúng thứ tự, thả cổng từ thread phụ: ảnh áp dụng, notify từ `onShutdown` (gửi một lượt), không restart, `Reset` rồi load lại được. **Còn trong hàng đợi:** `store->apply` không được gọi, `ApplyFail` gửi đi, không treo |

Các kiểm đã thêm trong `tests/fw2_session_test.cpp` (commit 2): hạn phiên trên đường gói (không chờ thread dọn); thread dọn đóng phiên sát hạn; kho thiếu chỗ (`kNoSpace`) không để lại `staged.img`; `staged.img` là symlink thì bị thay, không ghi xuyên qua; job cũ sau `Reset` + `Init` không trả được quyền không phải của nó. Ca "apply bắt đầu sau `Stop`" đã có: `fw2_shutdown_apply`.

Phía server **14 ca**; LLD client có 14 ca (gồm ca đầu cuối `fw2_end_to_end_slow_open` chạy năm command này thật). Cả chức năng **28 ca**, vượt khung 10–20 của M4 vì có hai phía độc lập.

- **Ca đỏ:** không có code cũ. Vân làm hỏng tạm ít nhất bốn luật (Drop khi kho bận; so địa chỉ; kiểm `mEpoch` trong `writeDone`; timer hỏi lại kết quả apply) và xác nhận ca tương ứng đỏ; ghi vào báo cáo.
- **asan, tsan:** cả 14 ca; tsan 5 lần, trọng tâm `fw2_reply_table`, `fw2_open_repeat`, `fw2_drop_while_store_busy`, `fw2_abort_during_write`, `fw2_session_timeout` và ba ca apply tranh chấp. Một lượt đủ bộ khi cả chức năng xong.
- **Grep layering** (đều phải rỗng):

```bash
grep -nE '#include.*(messaging|command|worker|transport)/' platform/firmwaremgmt/*
grep -nE '#include.*(FirmwareStore|FwMgmtConfig|FirmwareUpdateSession|messaging/)' platform/command/FwResponderCommands.*
grep -rn 'IFirmwareStore' platform/command
```

## 6. Thứ tự commit (theo HLD mục 9)

| # | Commit | Nội dung | Người | Điều kiện, kiểm |
|---|---|---|---|---|
| 0 | PeerMgmt K1–K7 | Gồm `sendNotify`, `setFwVersion`, `FwVersion.h` | — | Lang duyệt hai đề xuất |
| 1 | `Message: firmware v2 messages` | Chỉ bản tin (LLD client) | Long | — |
| 2 | `Firmware: firmwaremgmt module and file store` | `platform/firmwaremgmt/`, `platform/Makefile`, `tests/Makefile`, 10 ca | Hưng, Vân | build `plain`, `asan-bin`, `tsan-bin`; 10 ca; `apps-check` |
| 3 | `Command, Messaging: firmware v2 server side` | `FwResponderCommands.*`, `FirmwareFeature.*`, `FirmwareIni.*`, 4 ca; giữ nguyên khóa `[peer] fw_version` (Y1); cần `messaging/FwUpdateMessages.*` của LLD client trong hoặc trước commit này | Long, Vân | 14 ca, asan, tsan; `apps-check` |
| 4, 5 | Client, app | LLD client | Long, Vân | — |
| 6 | `Docs: ARCHITECTURE` | | Dũng | — |

Trước commit 5 không app nào dùng chức năng này.

## 7. Giả định, điểm cần xác nhận, rủi ro

- **Lang đã chốt 28/12:** lặp lần mở phiên; `VersionInvalid` cho version cũ; một phiên 5 phút tính từ lúc mở, không gói nào làm mới; thứ tự sau apply: `setFwVersion`, một lần giữ khóa nhận version và về Idle, notify, `restartDevice()` giả.
- **[GIẢ ĐỊNH của Quân]:** hạn 5 phút chỉ áp cho giai đoạn Receiving, apply đang chạy không bị cắt; giá trị cấu hình được.
- **[GIẢ ĐỊNH]** giá trị `VersionInvalid = 12`; `DataInvalid` cho `length` 0 hoặc quá lớn (Quân); `WriteFail` khi kho không mở được hoặc hết chỗ (Dũng); mốc hạn là lúc mở kho xong (HLD 5.4); exception sau khi kho đã áp dụng vẫn là `OK` (Dũng).
- **[GIẢ ĐỊNH] khác:** thiếu `dir` thì `kOff`; `random32` ném thì bỏ gói mở phiên; một dòng log từ chối mỗi 5 giây; chu kỳ thread dọn; lỗi I/O lúc kiểm CRC là `WriteFail`; notify từ `onShutdown`; lô cách nhau 10 ms.
- **[CẦN XÁC NHẬN: cỡ ảnh firmware thật và tốc độ đĩa của máy server]** để biết hạn 10 giây (mở, ghi), 5 phút (kiểm CRC) và 5 phút cả phiên có đủ (HLD 5.4 tính: ảnh 128 MiB khối 1024 cần khoảng 437 khối mỗi giây).
- Mở kho lâu hơn 10 giây: command hết hạn, không trả lời; client còn gửi lại thì nhận `Ok` nhờ luật lặp lần mở (4.5), không thì phiên treo tới hết hạn 5 phút.
- **G5:** không xác thực, ảnh không chữ ký (HLD mục 12.1). Chỉ dùng trên `127.0.0.1` với kho ghi file.
