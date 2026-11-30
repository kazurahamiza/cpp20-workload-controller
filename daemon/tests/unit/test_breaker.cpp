// test_breaker.cpp -- adversarial stress tests for MPSC ring + priority ctrl
#include "../../../engine/mpsc_ring.h"
#include "../../priority_ctrl.h"

#include <atomic>
#include <cassert>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <stdexcept>
#include <thread>
#include <vector>

using namespace daemon;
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

static void expect(bool cond, const char* msg) {
    if (!cond) throw std::runtime_error(msg);
}

// ── Contention: N producers, 1 consumer ─────────────────────────────────────

TEST(mpsc_8_producers_contention) {
    MpscRing<uint32_t, 1024> ring;
    const int N      = 8;
    const int per_p  = 500;
    std::atomic<uint64_t> prod_sum{0};
    std::atomic<int>      produced{0};

    std::vector<std::thread> threads;
    threads.reserve(N);
    for (int t = 0; t < N; ++t) {
        threads.emplace_back([&, t] {
            uint32_t start = static_cast<uint32_t>(t * per_p);
            for (uint32_t i = start; i < start + per_p; ++i) {
                while (!ring.enqueue(i)) {}
                prod_sum.fetch_add(i, std::memory_order_relaxed);
                produced.fetch_add(1, std::memory_order_relaxed);
            }
        });
    }

    uint64_t cons_sum = 0;
    int consumed = 0;
    const int total = N * per_p;
    while (consumed < total) {
        auto v = ring.dequeue();
        if (v) { cons_sum += *v; ++consumed; }
    }

    for (auto& t : threads) t.join();

    expect(cons_sum == prod_sum.load(), "consumer sum mismatch");
}

// ── Queue saturation / back-pressure ────────────────────────────────────────

TEST(queue_saturation_backpressure) {
    MpscRing<int, 16> ring;
    int accepted = 0, rejected = 0;
    // Flood 100 items into a ring of capacity 16.
    for (int i = 0; i < 100; ++i) {
        if (ring.enqueue(i)) ++accepted; else ++rejected;
    }
    // At least some must have been accepted and some rejected.
    expect(accepted > 0, "nothing accepted");
    expect(rejected > 0, "nothing rejected (backpressure not triggered)");
}

// ── Consumer drains while producers hammer ───────────────────────────────────

TEST(concurrent_drain_under_load) {
    MpscRing<int, 256> ring;
    std::atomic<bool> stop{false};
    std::atomic<uint64_t> total_in{0}, total_out{0};

    // 4 producers
    std::vector<std::thread> prod;
    for (int p = 0; p < 4; ++p) {
        prod.emplace_back([&] {
            int v = 1;
            while (!stop.load(std::memory_order_relaxed)) {
                if (ring.enqueue(v)) {
                    total_in.fetch_add(1, std::memory_order_relaxed);
                    ++v;
                }
            }
        });
    }

    // Consumer runs for 100 ms
    auto deadline = std::chrono::steady_clock::now() + 100ms;
    while (std::chrono::steady_clock::now() < deadline) {
        if (ring.dequeue()) total_out.fetch_add(1, std::memory_order_relaxed);
    }
    stop.store(true);
    for (auto& t : prod) t.join();
    // Drain remainder
    while (ring.dequeue()) total_out.fetch_add(1, std::memory_order_relaxed);

    expect(total_out >= total_in.load() ||
           total_in.load() - total_out.load() <= ring.capacity(),
           "consumer fell too far behind");
}

// ── Invalid PID ──────────────────────────────────────────────────────────────

TEST(invalid_pid_throws_system_error) {
    bool threw = false;
    try {
        ProcessPriorityCtrl ctrl{0xDEADBEEFu};
        (void)ctrl;
    } catch (const std::system_error& e) {
        threw = true;
        expect(e.code().value() != 0, "error code zero on invalid PID");
    }
    expect(threw, "no exception for invalid PID");
}

TEST(pid_zero_throws) {
    bool threw = false;
    try {
        ProcessPriorityCtrl ctrl{0};
        (void)ctrl;
    } catch (const std::system_error&) {
        threw = true;
    }
    expect(threw, "PID 0 must throw");
}

// ── Invalid handle ───────────────────────────────────────────────────────────

TEST(null_thread_handle_throws) {
    bool threw = false;
    try {
        ThreadPriorityCtrl ctrl{nullptr};
        (void)ctrl;
    } catch (const std::system_error&) {
        threw = true;
    }
    expect(threw, "null handle must throw");
}

// ── RAII rollback ────────────────────────────────────────────────────────────

TEST(priority_rollback_on_scope_exit) {
    DWORD pid     = GetCurrentProcessId();
    DWORD before  = GetPriorityClass(GetCurrentProcess());
    {
        ProcessPriorityCtrl ctrl{pid};
        ctrl.set_priority(BELOW_NORMAL_PRIORITY_CLASS);
        // Destructor rolls back to `before`.
    }
    DWORD after = GetPriorityClass(GetCurrentProcess());
    expect(after == before, "priority not rolled back");
}

TEST(thread_priority_rollback) {
    int before = GetThreadPriority(GetCurrentThread());
    {
        ThreadPriorityCtrl ctrl{GetCurrentThread()};
        ctrl.set_priority(THREAD_PRIORITY_LOWEST);
    }
    int after = GetThreadPriority(GetCurrentThread());
    expect(after == before, "thread priority not rolled back");
}

// ── set_affinity ─────────────────────────────────────────────────────────────

TEST(set_affinity_self) {
    DWORD pid = GetCurrentProcessId();
    ProcessPriorityCtrl ctrl{pid};
    DWORD_PTR proc_mask = 0, sys_mask = 0;
    GetProcessAffinityMask(GetCurrentProcess(), &proc_mask, &sys_mask);
    // Set to the same mask (always valid).
    ctrl.set_affinity(proc_mask);
    // Destructor restores.
}

int main() {
    std::printf("\n%d passed, %d failed\n", g_pass, g_fail);
    return g_fail ? 1 : 0;
}
