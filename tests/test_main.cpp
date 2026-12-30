#include "testlib.h"
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <thread>
#include <dirent.h>
#include <unistd.h>

namespace {
constexpr int kPortFirst = 39000;
constexpr int kPortCount = 100;

int portBase() {
	const char* text = std::getenv("CCTEST_PORT_BASE");
	if (!text || !*text) return kPortFirst;
	char* end = nullptr;
	const long v = std::strtol(text, &end, 10);
	if (*end != '\0' || v < 1024 || v > 65536 - kPortCount) {
		std::fprintf(stderr, "error: CCTEST_PORT_BASE must be 1024..%d, got '%s'\n", 65536 - kPortCount, text);
		std::exit(2);
	}
	return static_cast<int>(v);
}

std::string gScratchDir;
pid_t gScratchOwner = 0;

// The tests only create plain entries in it, no subdirectories.
void removeScratchDir() {
	if (getpid() != gScratchOwner) return;   // a forked child that called exit()
	if (DIR* d = opendir(gScratchDir.c_str())) {
		while (const dirent* e = readdir(d)) unlink((gScratchDir + e->d_name).c_str());
		closedir(d);
	}
	rmdir(gScratchDir.c_str());
}
}  // namespace

uint16_t testPort(int nominal) {
	static const int base = portBase();
	if (nominal < kPortFirst || nominal >= kPortFirst + kPortCount) {
		std::fprintf(stderr, "error: testPort(%d) is outside %d..%d\n", nominal, kPortFirst,
		             kPortFirst + kPortCount - 1);
		std::abort();
	}
	return static_cast<uint16_t>(base + (nominal - kPortFirst));
}

const std::string& testScratchDir() {
	static const bool created = [] {
		char tmpl[] = "/tmp/cctest-XXXXXX";
		if (!mkdtemp(tmpl)) {
			std::perror("error: mkdtemp /tmp/cctest-XXXXXX");
			std::exit(2);
		}
		gScratchDir = std::string(tmpl) + "/";
		gScratchOwner = getpid();
		std::atexit(removeScratchDir);
		return true;
	}();
	(void)created;
	return gScratchDir;
}

std::vector<TestCase>& testRegistry() {
    static std::vector<TestCase> registry;
    return registry;
}

void testReportFailure(const char* file, int line, const char* expr) {
    std::printf("  %s:%d: check failed: %s\n", file, line, expr);
}

bool waitUntil(std::function<bool()> pred, int timeoutMs) {
    auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(timeoutMs);
    while (true) {
        if (pred()) return true;
        if (std::chrono::steady_clock::now() >= deadline) return false;
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
}

int main(int argc, char** argv) {
    const char* only = argc > 1 ? argv[1] : nullptr;
    int passed = 0, failed = 0;
    for (auto& t : testRegistry()) {
        if (only && t.name != only) continue;
        bool f = false;
        t.fn(f);
        std::printf("%s %s\n", f ? "FAIL" : "PASS", t.name.c_str());
        f ? ++failed : ++passed;
    }
    if (only && passed + failed == 0) {
        std::printf("error: no test named '%s'\n", only);
        return 1;
    }
    std::printf("%d passed, %d failed\n", passed, failed);
    return failed == 0 ? 0 : 1;
}
