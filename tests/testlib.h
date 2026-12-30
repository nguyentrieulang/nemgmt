#pragma once
#include <cstdint>
#include <functional>
#include <string>
#include <vector>

struct TestCase {
    std::string name;
    void (*fn)(bool& failed);
};

std::vector<TestCase>& testRegistry();

struct TestRegistrar {
    TestRegistrar(const char* name, void (*fn)(bool&)) { testRegistry().push_back({name, fn}); }
};

void testReportFailure(const char* file, int line, const char* expr);

// Polls pred every 1 ms; true as soon as pred holds, false on timeout.
bool waitUntil(std::function<bool()> pred, int timeoutMs = 2000);

// Per process resources, so that test binaries can run at the same time (backlog X4).
// Every UDP port a test binds or sends to goes through testPort(): nominal is a number in
// 39000..39099 and the result is CCTEST_PORT_BASE + (nominal - 39000). Without the environment
// variable the result is nominal itself. Relations between ports are kept.
uint16_t testPort(int nominal);

// A directory of this process only (under /tmp, ends with '/'), for FIFOs and scratch files.
// Created on first use and removed, with the files in it, when the process exits.
// The removal is an atexit handler: a killed process (Ctrl+C, SIGKILL, abort, a sanitizer stop)
// leaves its /tmp/cctest-* directory behind, which is harmless.
const std::string& testScratchDir();

#define TEST(name) \
    static void test_##name(bool& _failed); \
    static TestRegistrar registrar_##name(#name, test_##name); \
    static void test_##name(bool& _failed)

#define CHECK(cond) \
    do { if (!(cond)) { testReportFailure(__FILE__, __LINE__, #cond); _failed = true; } } while (0)

#define REQUIRE(cond) \
    do { if (!(cond)) { testReportFailure(__FILE__, __LINE__, #cond); _failed = true; return; } } while (0)
