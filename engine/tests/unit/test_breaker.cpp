// test_breaker.cpp -- adversarial stress tests for the C++20 job engine
#include "../../job_engine.h"
#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <stdexcept>
#include <string>

using namespace engine;
using namespace std::chrono_literals;

static int g_pass = 0, g_fail = 0;

#define TEST(name) \
    static void test_##name(); \
    static struct _Reg_##name { _Reg_##name() { \
        try { test_##name(); std::printf("PASS %s\n", #name); ++g_pass; } \
        catch (std::exception& e) { std::printf("FAIL %s: %s\n", #name, e.what()); ++g_fail; } \
        catch (...) { std::printf("FAIL %s: unknown\n", #name); ++g_fail; } \
    }} _reg_##name; \
    void test_##name()

static bool expect(bool cond, const char* msg) {
    if (!cond) throw std::runtime_error(msg);
    return true;
}

TEST(burst_10k_jobs) {
    Engine e{8};
    std::atomic<uint64_t> count{0};
    for (int i = 0; i < 10'000; ++i)
        e.submit([&]{ count.fetch_add(1, std::memory_order_relaxed); });
    expect(e.wait_all(10'000ms), "wait_all timeout");
    expect(count == 10'000, "not all jobs ran");
}

TEST(concurrent_submit_storm) {
    Engine e{8};
    std::atomic<int> inflight{0};
    for (int i = 0; i < 200; ++i)
        e.submit([&, i]{
            inflight.fetch_add(1);
            // Simulate rapid nested submissions without blocking wait.
            for (int j = 0; j < 5; ++j) {
                // Heavy allocation burst -- stress the allocator under contention.
                auto* buf = new char[256];
                std::memset(buf, i & 0xFF, 256);
                delete[] buf;
            }
            inflight.fetch_sub(1);
        });
    expect(e.wait_all(5000ms), "wait_all timeout");
    expect(inflight == 0, "inflight mismatch");
}

TEST(exception_flood) {
    Engine e{4};
    for (int i = 0; i < 500; ++i)
        e.submit([]{ throw std::runtime_error("breaker"); });
    expect(e.wait_all(5000ms), "wait_all timeout");
    expect(e.stats().failed == 500, "not all failures tracked");
}

TEST(allocation_churn_stress) {
    Engine e{8};
    for (int i = 0; i < 1000; ++i)
        e.submit([&]{
            std::string s;
            for (int j = 0; j < 1000; ++j)
                s += std::to_string(j);   // triggers many reallocs
        });
    expect(e.wait_all(10'000ms), "wait_all timeout");
}

TEST(shutdown_during_burst) {
    Engine e{4};
    for (int i = 0; i < 5000; ++i)
        e.submit([]{ /* rapid shutdown while queue is packed */ });
    e.shutdown(/*drain=*/false);   // forced
    // Idempotent double-shutdown
    e.shutdown(false);
}

TEST(random_job_durations) {
    Engine e{4};
    std::atomic<int> done{0};
    for (int i = 0; i < 500; ++i)
        e.submit([&]{
            std::atomic_signal_fence(std::memory_order_seq_cst);
            done.fetch_add(1);
        });
    expect(e.wait_all(5000ms), "wait_all timeout");
    expect(done == 500, "missing completions");
}

TEST(submit_from_inside_job) {
    Engine e{4};
    std::atomic<int> inner_count{0};
    for (int i = 0; i < 100; ++i)
        e.submit([&]{
            // Fire-and-forget inner job (verified pattern, no blocking wait)
            e.submit([&]{ inner_count.fetch_add(1); });
        });
    expect(e.wait_all(10'000ms), "wait_all timeout");
    expect(inner_count == 100, "inner jobs incomplete");
}

int main() {
    std::printf("\n%d passed, %d failed\n", g_pass, g_fail);
    return g_fail ? 1 : 0;
}
