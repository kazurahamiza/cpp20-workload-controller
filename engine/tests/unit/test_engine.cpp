// test_engine.cpp -- unit tests for the C++20 job engine
#include "../../job_engine.h"
#include <atomic>
#include <cassert>
#include <chrono>
#include <cstdio>
#include <stdexcept>
#include <string>

using namespace engine;
using namespace std::chrono_literals;

static int g_pass = 0, g_fail = 0;

#define TEST(name) \
    static void test_##name(); \
    struct _Reg_##name { _Reg_##name() { \
        try { test_##name(); std::printf("PASS %s\n", #name); ++g_pass; } \
        catch (std::exception& e) { std::printf("FAIL %s: %s\n", #name, e.what()); ++g_fail; } \
        catch (...) { std::printf("FAIL %s: unknown\n", #name); ++g_fail; } \
    }} _reg_##name; \
    void test_##name()

TEST(submit_and_result) {
    Engine e{2};
    std::atomic<int> out{0};
    e.submit([&]{ out = 42; });
    assert(e.wait_all(2000ms));
    assert(out == 42);
}

TEST(many_jobs) {
    Engine e{4};
    std::atomic<int> sum{0};
    for (int i = 0; i < 1000; ++i)
        e.submit([&, i]{ sum.fetch_add(i, std::memory_order_relaxed); });
    assert(e.wait_all(5000ms));
    assert(sum == 999*1000/2);
}

TEST(exception_in_job_does_not_crash) {
    Engine e{2};
    for (int i = 0; i < 50; ++i)
        e.submit([]{ throw std::runtime_error("boom"); });
    assert(e.wait_all(3000ms));
    auto s = e.stats();
    assert(s.failed == 50);
    (void)s;
}

TEST(stats_inflight_zero_after_drain) {
    Engine e{4};
    for (int i = 0; i < 200; ++i)
        e.submit([]{});
    assert(e.wait_all(5000ms));
    auto s = e.stats();
    assert(s.inflight == 0);
    assert(s.submitted == 200);
    assert(s.completed == 200);
    (void)s;
}

TEST(submit_after_shutdown_throws) {
    Engine e{1};
    e.shutdown();
    bool threw = false;
    try { e.submit([]{}); } catch (std::runtime_error&) { threw = true; }
    assert(threw);
    (void)threw;
}

TEST(wait_all_empty_engine) {
    Engine e{2};
    assert(e.wait_all(500ms));
}

int main() {
    std::printf("\n%d passed, %d failed\n", g_pass, g_fail);
    return g_fail ? 1 : 0;
}
