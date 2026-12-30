#include "testlib.h"
#include "stdout_capture.h"

#include <arpa/inet.h>
#include <netinet/in.h>
#include <poll.h>
#include <signal.h>
#include <sys/resource.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

#include <atomic>
#include <cerrno>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <memory>
#include <sstream>
#include <string>
#include <thread>
#include <vector>

#include "../include/app_log_config.h"
#include "log/ILog.h"
#include "log/LogRateLimit.h"
#include "log/StdoutLog.h"
#include "transport/IEndpoint.h"

// Log wrapper of platform/log (LLD-log-spdlog-step1 5.1). spdlog itself is not tested.
// UDP port 39085; files live in a mkdtemp directory under /tmp (never on /mnt/c).

namespace {
// Back to "enabled, log everything, not open" at the end of a case, also on early return.
struct LogReset {
	static void run() {
		CCLog::LogClose();
		CCLog::LogInit(std::make_unique<CCLog::StdoutLog>());
		CCLog::LogClose();
	}
	~LogReset() { run(); }
};

struct TempDir {
	std::string path;
	TempDir() {
		char tmpl[] = "/tmp/cclog-XXXXXX";
		if (mkdtemp(tmpl)) path = tmpl;
	}
	~TempDir() {
		std::error_code ec;
		if (!path.empty()) std::filesystem::remove_all(path, ec);
	}
};

struct Record {
	int level;
	std::string msg;
	size_t len;
};

// Records what the facade hands to a backend. Never destroyed once published.
class FakeLog : public CCLog::ILog {
	public:
		explicit FakeLog(bool result = true) : mResult(result) {}
		bool write(int level, const char*, int, const char* msg, size_t len) noexcept override {
			records.push_back({level, std::string(msg, len), len});
			errno = ENOENT;   // the facade must restore the caller's errno
			return mResult;
		}
		void flush() noexcept override {}
		void close() noexcept override {}

		std::vector<Record> records;
	private:
		const bool mResult;
};

std::string readFile(const std::string& path) {
	std::ifstream in(path, std::ios::binary);
	std::ostringstream out;
	out << in.rdbuf();
	return out.str();
}

void writeFile(const std::string& path, const std::string& text) {
	std::ofstream out(path, std::ios::binary);
	out << text;
}

int countOf(const std::string& text, const std::string& what) {
	int n = 0;
	for (size_t p = text.find(what); p != std::string::npos; p = text.find(what, p + what.size())) ++n;
	return n;
}

bool exists(const std::string& path) {
	struct stat st;
	return lstat(path.c_str(), &st) == 0;
}

int modeOf(const std::string& path) {
	struct stat st;
	return lstat(path.c_str(), &st) == 0 ? static_cast<int>(st.st_mode & 07777) : -1;
}

CCLog::LogConfig fileConfig(const std::string& path) {
	CCLog::LogConfig cfg;
	cfg.toStdout = false;
	cfg.toFile = true;
	cfg.filePath = path;
	return cfg;
}

void logFiveLevels() {
	LogPrint(FATAL_LOG, "lv%d", FATAL_LOG);
	LogPrint(ERROR_LOG, "lv%d", ERROR_LOG);
	LogPrint(WARN_LOG, "lv%d", WARN_LOG);
	LogPrint(INFO_LOG, "lv%d", INFO_LOG);
	LogPrint(DEBUG_LOG, "lv%d", DEBUG_LOG);
}

// Printed on stdout by the log thread when the file sink fails.
constexpr const char* kUnusableNotice = "log file unusable, using stdout";

// Child of the file-error case: the file size limit breaks the file sink, then is lifted.
// goFd gets a byte once the parent has read the notice of the failure.
int brokenFileChild(const std::string& path, bool toStdout, int goFd) {
	signal(SIGXFSZ, SIG_IGN);
	struct rlimit lim;
	if (getrlimit(RLIMIT_FSIZE, &lim) != 0) return 2;
	const rlim_t original = lim.rlim_cur;
	lim.rlim_cur = 4096;
	if (setrlimit(RLIMIT_FSIZE, &lim) != 0) return 3;

	CCLog::LogClose();
	CCLog::LogConfig cfg = fileConfig(path);
	cfg.toStdout = toStdout;
	cfg.retryMs = 100;
	if (!CCLog::LogInit(cfg)) return 4;
	for (int i = 0; i < 100; ++i) LogPrint(INFO_LOG, "line<%d>end", i);

	// LogPrint only queues: lifting the limit before the log thread has hit it would leave the
	// file intact. On timeout go on; the parent's checks then report the missing failure.
	struct pollfd go = {goFd, POLLIN, 0};
	poll(&go, 1, 5000);

	lim.rlim_cur = original;
	if (setrlimit(RLIMIT_FSIZE, &lim) != 0) return 5;
	usleep(200 * 1000);
	LogPrint(INFO_LOG, "recovered<end>");
	CCLog::LogClose();
	fflush(stdout);
	return 0;
}

// Runs the child with stdout on a pipe; false if it does not exit cleanly within 10 s.
bool runBrokenFileChild(const std::string& path, bool toStdout, std::string& out) {
	int fds[2];
	int go[2];   // parent to child: the failure was seen
	if (pipe(fds) != 0) return false;
	if (pipe(go) != 0) {
		close(fds[0]);
		close(fds[1]);
		return false;
	}
	fflush(stdout);
	const pid_t pid = fork();
	if (pid < 0) {
		close(fds[0]);
		close(fds[1]);
		close(go[0]);
		close(go[1]);
		return false;
	}
	if (pid == 0) {
		close(fds[0]);
		close(go[1]);
		dup2(fds[1], 1);
		close(fds[1]);
		_exit(brokenFileChild(path, toStdout, go[0]));
	}
	close(fds[1]);
	// go[0] stays open here until the child is gone, so the write below cannot raise SIGPIPE.
	const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(10);
	bool eof = false;
	bool told = false;
	while (!eof && std::chrono::steady_clock::now() < deadline) {
		struct pollfd p = {fds[0], POLLIN, 0};
		if (poll(&p, 1, 100) <= 0) continue;
		char buf[4096];
		const ssize_t n = read(fds[0], buf, sizeof(buf));
		if (n > 0) out.append(buf, static_cast<size_t>(n));
		else eof = true;
		if (!told && out.find(kUnusableNotice) != std::string::npos) told = write(go[1], "g", 1) == 1;
	}
	close(fds[0]);
	if (!eof) kill(pid, SIGKILL);
	int status = 0;
	const bool reaped = waitpid(pid, &status, 0) == pid;
	close(go[0]);
	close(go[1]);
	return reaped && eof && WIFEXITED(status) && WEXITSTATUS(status) == 0;
}
}

TEST(log_default_goes_to_stdout) {
	LogReset reset;
	int lines[5];
	StdoutCapture cap;
	lines[0] = __LINE__; LogPrint(FATAL_LOG, "msg %d", 0);
	lines[1] = __LINE__; LogPrint(ERROR_LOG, "msg %d", 1);
	lines[2] = __LINE__; LogPrint(WARN_LOG, "msg %d", 2);
	lines[3] = __LINE__; LogPrint(INFO_LOG, "msg %d", 3);
	lines[4] = __LINE__; LogPrint(DEBUG_LOG, "msg %d", 4);
	const std::string out = cap.stop();

	std::string expected;
	for (int i = 0; i < 5; ++i)
		expected += std::string(__FILE__) + " [ " + std::to_string(lines[i]) + " ] msg " + std::to_string(i) + "\n";
	CHECK(out == expected);
}

TEST(log_init_writes_to_file) {
	LogReset reset;
	TempDir dir;
	REQUIRE(!dir.path.empty());
	const std::string path = dir.path + "/a.log";
	const std::string old = dir.path + "/a.1.log";   // spdlog puts the index before the extension
	CCLog::LogConfig cfg = fileConfig(path);
	cfg.maxFileSize = 2048;

	const mode_t previous = umask(0077);
	const bool opened = CCLog::LogInit(cfg);
	int line = 0;
	if (opened) {
		for (int i = 0; i < 100; ++i) {
			line = __LINE__; LogPrint(INFO_LOG, "record %d", i);
		}
		CCLog::LogClose();
	}
	umask(previous);
	REQUIRE(opened);

	const std::string text = readFile(path);
	CHECK(text.find("log_test.cpp:" + std::to_string(line)) != std::string::npos);
	CHECK(text.find("record 99") != std::string::npos);
	CHECK(exists(old));
	CHECK(modeOf(path) == 0640);
	CHECK(modeOf(old) == 0640);
}

TEST(log_level_filter_and_runtime_change) {
	LogReset reset;
	auto owned = std::make_unique<FakeLog>();
	FakeLog* fake = owned.get();
	REQUIRE(CCLog::LogInit(std::move(owned)));

	CCLog::setLogLevel(WARN_LOG);
	logFiveLevels();
	REQUIRE(fake->records.size() == 3);
	CHECK(fake->records[0].level == FATAL_LOG);
	CHECK(fake->records[1].level == ERROR_LOG);
	CHECK(fake->records[2].level == WARN_LOG);

	CCLog::setLogLevel(DEBUG_LOG);
	fake->records.clear();
	logFiveLevels();
	CHECK(fake->records.size() == 5);

	errno = EAGAIN;
	LogPrint(ERROR_LOG, "errno probe");
	const int after = errno;
	CHECK(after == EAGAIN);
}

TEST(log_level_mapping) {
	LogReset reset;
	TempDir dir;
	REQUIRE(!dir.path.empty());
	const std::string path = dir.path + "/a.log";
	CCLog::LogConfig cfg = fileConfig(path);
	cfg.level = DEBUG_LOG;
	REQUIRE(CCLog::LogInit(cfg));
	logFiveLevels();
	CCLog::LogClose();

	const struct { int level; const char* label; } expected[] = {
		{FATAL_LOG, "[critical]"}, {ERROR_LOG, "[error]"}, {WARN_LOG, "[warning]"},
		{INFO_LOG, "[info]"}, {DEBUG_LOG, "[debug]"}};
	std::vector<std::string> lines;
	std::istringstream in(readFile(path));
	for (std::string l; std::getline(in, l);) lines.push_back(l);
	REQUIRE(lines.size() == 5);
	for (int i = 0; i < 5; ++i) {
		CHECK(lines[i].find("lv" + std::to_string(expected[i].level)) != std::string::npos);
		CHECK(lines[i].find(expected[i].label) != std::string::npos);
	}
}

TEST(log_text_is_not_reinterpreted) {
	LogReset reset;
	auto owned = std::make_unique<FakeLog>();
	FakeLog* fake = owned.get();
	REQUIRE(CCLog::LogInit(std::move(owned)));

	LogPrint(ERROR_LOG, "%s", "{} %s %n\nX\x7f");
	REQUIRE(fake->records.size() == 1);
	CHECK(fake->records[0].msg == "{} %s %n?X?");
}

TEST(log_long_line_is_truncated) {
	LogReset reset;
	auto owned = std::make_unique<FakeLog>();
	FakeLog* fake = owned.get();
	REQUIRE(CCLog::LogInit(std::move(owned)));

	const std::string fits(1023, 'a');
	const std::string tooLong(5000, 'b');
	LogPrint(ERROR_LOG, "%s", fits.c_str());
	LogPrint(ERROR_LOG, "%s", tooLong.c_str());
	REQUIRE(fake->records.size() == 2);
	CHECK(fake->records[0].len == 1023);
	CHECK(fake->records[0].msg == fits);
	CHECK(fake->records[1].len == 1023);
	CHECK(fake->records[1].msg == std::string(1020, 'b') + "...");
}

TEST(log_init_rejects_unsafe_path) {
	LogReset reset;
	TempDir dir;
	REQUIRE(!dir.path.empty());
	const std::string root = dir.path;

	// chmod, not the mkdir mode: umask would cut the bits.
	auto makeDir = [](const std::string& p, mode_t mode) {
		return mkdir(p.c_str(), 0700) == 0 && chmod(p.c_str(), mode) == 0;
	};
	writeFile(root + "/target", "keep");
	REQUIRE(chmod((root + "/target").c_str(), 0600) == 0);
	REQUIRE(symlink((root + "/target").c_str(), (root + "/link.log").c_str()) == 0);
	REQUIRE(mkfifo((root + "/fifo.log").c_str(), 0600) == 0);
	REQUIRE(makeDir(root + "/d770", 0770));
	REQUIRE(makeDir(root + "/d777", 0777));
	REQUIRE(makeDir(root + "/open", 0777));
	REQUIRE(makeDir(root + "/open/in", 0700));

	auto rejected = [](const std::string& path) {
		const CCLog::LogConfig cfg = fileConfig(path);
		StdoutCapture cap;
		alarm(5);   // a blocking open (FIFO without reader) must not hang the run
		const bool ok = CCLog::LogInit(cfg);
		alarm(0);
		LogPrint(ERROR_LOG, "after-reject");
		const std::string out = cap.stop();
		if (ok) CCLog::LogClose();
		return !ok && out.find("after-reject") != std::string::npos;
	};

	// (a) missing directory
	CHECK(rejected(root + "/missing/a.log"));
	CHECK(!exists(root + "/missing"));
	// (b) symlink: the target keeps content and mode
	CHECK(rejected(root + "/link.log"));
	CHECK(readFile(root + "/target") == "keep");
	CHECK(modeOf(root + "/target") == 0600);
	// (c) FIFO without reader
	CHECK(rejected(root + "/fifo.log"));
	// (d) group-writable and (e) world-writable log directory
	CHECK(rejected(root + "/d770/a.log"));
	CHECK(!exists(root + "/d770/a.log"));
	CHECK(rejected(root + "/d777/a.log"));
	CHECK(!exists(root + "/d777/a.log"));
	// (f) toFile without a path
	CHECK(rejected(""));
	// (g) world-writable ancestor without sticky bit
	CHECK(rejected(root + "/open/in/a.log"));
	CHECK(!exists(root + "/open/in/a.log"));
}

TEST(log_file_write_error_falls_back) {
	LogReset reset;
	for (const bool toStdout : {false, true}) {
		TempDir dir;
		REQUIRE(!dir.path.empty());
		const std::string path = dir.path + "/a.log";
		std::string out;
		REQUIRE(runBrokenFileChild(path, toStdout, out));
		const std::string file = readFile(path);

		int wrong = 0, onStdout = 0;
		for (int i = 0; i < 100; ++i) {
			const std::string line = "line<" + std::to_string(i) + ">end\n";
			const int n = countOf(out, line);
			onStdout += n;
			if (toStdout) {
				if (n != 1) ++wrong;
			} else if (n > 1 || (n == 0 && file.find(line) == std::string::npos)) {
				++wrong;
			}
		}
		CHECK(wrong == 0);
		CHECK(onStdout > 0);   // proves the file really failed
		CHECK(countOf(file, "recovered<end>") == 1);
		CHECK(countOf(out, "log file unusable, using stdout") == 1);
		CHECK(countOf(file, "log file usable again") == 1);
		if (toStdout) CHECK(countOf(out, "log file usable again") == 1);
	}
}

TEST(log_lifecycle) {
	LogReset reset;
	auto first = std::make_unique<FakeLog>(false);   // a backend that cannot write
	FakeLog* fake = first.get();
	REQUIRE(CCLog::LogInit(std::move(first)));

	StdoutCapture cap;
	LogPrint(ERROR_LOG, "to-stdout-1");
	const bool second = CCLog::LogInit(std::make_unique<FakeLog>());
	LogPrint(ERROR_LOG, "to-stdout-2");
	CCLog::LogClose();
	CCLog::LogClose();
	LogPrint(ERROR_LOG, "to-stdout-3");
	const std::string out = cap.stop();

	CHECK(!second);
	CHECK(countOf(out, "to-stdout-1") == 1);
	CHECK(countOf(out, "to-stdout-2") == 1);
	CHECK(countOf(out, "to-stdout-3") == 1);
	CHECK(fake->records.size() == 2);   // the closed backend is kept alive (asan)

	auto third = std::make_unique<FakeLog>();
	FakeLog* reopened = third.get();
	REQUIRE(CCLog::LogInit(std::move(third)));
	LogPrint(ERROR_LOG, "again");
	CHECK(reopened->records.size() == 1);
}

TEST(log_threads_and_close) {
	constexpr int kThreads = 4;
	constexpr int kLines = 2000;
	LogReset reset;
	TempDir dir;
	REQUIRE(!dir.path.empty());
	const std::string path = dir.path + "/a.log";
	REQUIRE(CCLog::LogInit(fileConfig(path)));

	std::atomic<int> progress{0};
	std::atomic<bool> closed{false};
	StdoutCapture cap;
	std::vector<std::thread> threads;
	for (int t = 0; t < kThreads; ++t) {
		threads.emplace_back([&, t] {
			for (int i = 0; i < kLines; ++i) {
				// The last lines are written after LogClose for certain.
				if (i == kLines - 100) waitUntil([&] { return closed.load(); }, 10000);
				LogPrint(INFO_LOG, "t%d-%d;end", t, i);
				++progress;
			}
		});
	}
	const bool halfway = waitUntil([&] { return progress.load() >= kThreads * kLines / 2; }, 10000);
	CCLog::LogClose();
	closed = true;
	for (auto& t : threads) t.join();
	const std::string out = cap.stop();
	const std::string file = readFile(path);
	CHECK(halfway);
	CHECK(!file.empty());
	CHECK(!out.empty());

	std::vector<int> seen(kThreads * kLines, 0);
	int broken = 0;
	for (const std::string* text : {&file, &out}) {
		std::istringstream in(*text);
		for (std::string line; std::getline(in, line);) {
			const std::string token = line.substr(line.rfind(' ') + 1);
			int t = -1, i = -1, used = 0;
			if (std::sscanf(token.c_str(), "t%d-%d;end%n", &t, &i, &used) == 2 &&
			    used == static_cast<int>(token.size()) && t >= 0 && t < kThreads && i >= 0 && i < kLines)
				++seen[t * kLines + i];
			else
				++broken;
		}
	}
	int notOnce = 0;
	for (int n : seen)
		if (n != 1) ++notOnce;
	CHECK(broken == 0);
	CHECK(notOnce == 0);
}

TEST(log_disabled_writes_nothing) {
	LogReset reset;
	TempDir dir;
	REQUIRE(!dir.path.empty());
	const std::string path = dir.path + "/a.log";
	CCLog::LogConfig off = fileConfig(path);
	off.enabled = false;
	CCLog::LogConfig noTarget;
	noTarget.toStdout = false;
	noTarget.toFile = false;

	StdoutCapture cap;
	const bool openedOff = CCLog::LogInit(off);
	LogPrint(FATAL_LOG, "silent");
	CCLog::setLogLevel(DEBUG_LOG);
	LogPrint(FATAL_LOG, "silent");
	LogPrint(DEBUG_LOG, "silent");
	CCLog::LogClose();
	LogPrint(FATAL_LOG, "silent");
	const bool openedNoTarget = CCLog::LogInit(noTarget);
	LogPrint(FATAL_LOG, "silent");
	CCLog::LogClose();
	LogPrint(FATAL_LOG, "silent");
	const std::string out = cap.stop();

	CHECK(openedOff);
	CHECK(openedNoTarget);
	CHECK(out.empty());
	CHECK(!exists(path));

	const std::string ini = dir.path + "/app.ini";
	writeFile(ini,
		"[log]\n"
		"enabled = false\n"
		"level = warn\n"
		"to_stdout = false\n"
		"to_file = true\n"
		"file = /tmp/cclog-x/app.log   ; comment\n"
		"max_size_mb = 2\n"
		"max_files = 5\n");
	CCLog::LogConfig cfg;
	bool present = false;
	REQUIRE(CCApp::loadLogConfig(ini, cfg, present));
	CHECK(present);
	CHECK(!cfg.enabled);
	CHECK(cfg.level == WARN_LOG);
	CHECK(!cfg.toStdout);
	CHECK(cfg.toFile);
	CHECK(cfg.filePath == "/tmp/cclog-x/app.log");
	CHECK(cfg.maxFileSize == 2u * 1048576u);
	CHECK(cfg.maxFiles == 5);

	writeFile(ini, "[log]\nlevel = debug\nmax_files = 0\n");
	CCLog::LogConfig untouched;
	CHECK(!CCApp::loadLogConfig(ini, untouched, present));
	CHECK(untouched.level == INFO_LOG);
	CHECK(untouched.maxFiles == 3);
}

TEST(log_rate_limit) {
	using std::chrono::milliseconds;
	LogReset reset;

	CCLog::LogRateLimit limit;
	const std::chrono::steady_clock::time_point t0(std::chrono::seconds(100));
	uint64_t dropped = 99;
	CHECK(limit.allow(t0, dropped));
	CHECK(dropped == 0);
	CHECK(!limit.allow(t0 + milliseconds(1), dropped));
	CHECK(!limit.allow(t0 + milliseconds(1000), dropped));
	CHECK(!limit.allow(t0 + milliseconds(4999), dropped));
	CHECK(limit.allow(t0 + milliseconds(5000), dropped));
	CHECK(dropped == 3);

	std::atomic<int> received{0};
	std::vector<uint8_t> big(CCTransport::kMaxPayload + 1, 0);
	const uint8_t small = 0;
	int sent = 0;
	bool delivered = false;

	StdoutCapture cap;
	auto endpoint = CCTransport::createUdpEndpoint("127.0.0.1", testPort(39085));
	const bool opened = endpoint &&
		endpoint->open([&](const uint8_t*, int, uint64_t) { ++received; });
	if (opened) {
		const int fd = socket(AF_INET, SOCK_DGRAM, 0);
		sockaddr_in to{};
		to.sin_family = AF_INET;
		to.sin_port = htons(testPort(39085));
		to.sin_addr.s_addr = inet_addr("127.0.0.1");
		const sockaddr* addr = reinterpret_cast<const sockaddr*>(&to);
		for (int i = 0; i < 20; ++i)
			if (sendto(fd, big.data(), big.size(), 0, addr, sizeof(to)) > 0) ++sent;
		if (sendto(fd, &small, 1, 0, addr, sizeof(to)) == 1) ++sent;
		close(fd);
		// The small datagram is last: all oversized ones have been handled when it arrives.
		delivered = waitUntil([&] { return received.load() >= 1; }, 2000);
		endpoint->close();
	}
	const std::string out = cap.stop();

	REQUIRE(opened);
	CHECK(sent == 21);
	CHECK(delivered);
	CHECK(countOf(out, "over") == 1);
}
