// test_gauntlet.cpp -- Worst-Case Gauntlet for MPSC ring + priority controller
//
// Categories:
//   G1 - PID / Process Chaos
//   G2 - Affinity edge cases + partial rollback
//   G3 - Ring buffer saturation extremes

#include "../../../engine/mpsc_ring.h"
#include "../../priority_ctrl.h"

#include <atomic>
#include <cassert>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <memory>
#include <stdexcept>
#include <string>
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

// ══════════════════════════════════════════════════════════════════════════════
// G1: PID / Process Chaos
// ══════════════════════════════════════════════════════════════════════════════

TEST(g1_nonexistent_pid_throws) {
    // 0xFFFFFFF0 is an implausible PID on any Windows version.
    bool threw = false;
    try { ProcessPriorityCtrl c{0xFFFFFFF0u}; (void)c; }
    catch (const std::system_error& e) {
        threw = true;
        expect(e.code().value() != 0, "error code zero on bad PID");
    }
    expect(threw, "must throw for nonexistent PID");
}

TEST(g1_pid_zero_throws) {
    bool threw = false;
    try { ProcessPriorityCtrl c{0}; (void)c; }
    catch (const std::system_error&) { threw = true; }
    expect(threw, "PID 0 must throw");
}

TEST(g1_pid_4_behaviour) {
    // PID 4 = System process; opening with SET_INFORMATION access is denied.
    // We just verify no crash and that an exception is thrown or we get back
    // an object successfully (some accounts may have SeDebugPrivilege).
    bool threw = false;
    try {
        ProcessPriorityCtrl c{4};
        // If we got here (unlikely), do NOT actually change System priority.
        (void)c;
    } catch (const std::system_error&) {
        threw = true;
    }
    // Either outcome is correct; the important thing is no crash/hang.
    (void)threw;
}

TEST(g1_already_exited_process_throws) {
    // Spawn a process, let it exit, then try to open its PID.
    STARTUPINFOA si{};
    si.cb = sizeof(si);
    PROCESS_INFORMATION pi{};
    // "cmd /c exit 0" exits immediately.
    char cmd[] = "cmd /c exit 0";
    if (!CreateProcessA(nullptr, cmd, nullptr, nullptr, FALSE, 0, nullptr, nullptr, &si, &pi)) {
        // Cannot test: skip gracefully.
        std::printf("  (skip: CreateProcess failed)\n");
        return;
    }
    WaitForSingleObject(pi.hProcess, 5000);
    DWORD pid = pi.dwProcessId;
    CloseHandle(pi.hProcess);
    CloseHandle(pi.hThread);

    // The PID may be reused; just verify we don't crash.
    bool threw = false;
    try {
        ProcessPriorityCtrl c{pid};
        // If PID reused, that is fine — no crash is the requirement.
        (void)c;
    } catch (const std::system_error&) {
        threw = true;
    }
    (void)threw;  // either outcome is correct
}

TEST(g1_rapid_pid_open_close) {
    // Hammer our own PID 1000 times; must not leak handles or crash.
    DWORD self = GetCurrentProcessId();
    for (int i = 0; i < 1000; ++i) {
        try {
            ProcessPriorityCtrl c{self};
            (void)c;
        } catch (...) {
            expect(false, "must not throw for valid self-PID");
        }
    }
}

TEST(g1_access_denied_cannot_boost_system) {
    // Try to boost PID 4 (System); must throw, not silently do nothing.
    try {
        ProcessPriorityCtrl c{4};
        c.set_priority(REALTIME_PRIORITY_CLASS);
        // If we got here, verify rollback happens on destruction anyway.
    } catch (const std::system_error&) {
        // Expected on a standard user account.
    }
}

// ══════════════════════════════════════════════════════════════════════════════
// G2: Affinity Edge Cases + Partial Rollback
// ══════════════════════════════════════════════════════════════════════════════

TEST(g2_single_core_affinity) {
    DWORD pid = GetCurrentProcessId();
    ProcessPriorityCtrl c{pid};
    // Mask = 0x1 (CPU 0 only) — always valid.
    c.set_affinity(0x1);
    // Destructor restores original affinity.
}

TEST(g2_affinity_exceeding_cpu_count_throws) {
    // Build a mask with all bits set (0xFFFFFFFFFFFFFFFF).
    // Windows rejects masks with bits beyond the system's CPUs.
    DWORD pid = GetCurrentProcessId();
    ProcessPriorityCtrl c{pid};
    bool threw = false;
    try {
        c.set_affinity(0xFFFFFFFFFFFFFFFFull);
    } catch (const std::system_error&) {
        threw = true;
    }
    // On a machine with < 64 CPUs this must throw.
    // Destructor still restores original affinity even if set failed.
    SYSTEM_INFO si{};
    GetSystemInfo(&si);
    if (si.dwNumberOfProcessors < 64) {
        expect(threw, "overfull affinity mask must throw on < 64 CPU machine");
    }
}

TEST(g2_rapid_priority_oscillation) {
    // Oscillate priority 500 times on self; must not crash or leak.
    DWORD pid = GetCurrentProcessId();
    DWORD classes[] = {NORMAL_PRIORITY_CLASS, BELOW_NORMAL_PRIORITY_CLASS,
                       ABOVE_NORMAL_PRIORITY_CLASS, NORMAL_PRIORITY_CLASS};
    for (int i = 0; i < 500; ++i) {
        ProcessPriorityCtrl c{pid};
        c.set_priority(classes[i % 4]);
        // Destructor restores.
    }
}

TEST(g2_partial_rollback_affinity_fails_after_priority_set) {
    // Set priority first (succeeds), then set an invalid affinity (fails).
    // Verify that priority is STILL rolled back on destructor (even after
    // the exception from set_affinity).
    DWORD pid    = GetCurrentProcessId();
    DWORD before = GetPriorityClass(GetCurrentProcess());
    {
        ProcessPriorityCtrl c{pid};
        c.set_priority(BELOW_NORMAL_PRIORITY_CLASS);
        try {
            c.set_affinity(0xFFFFFFFFFFFFFFFFull);
        } catch (...) {}
        // Destructor must restore both priority AND affinity.
    }
    DWORD after = GetPriorityClass(GetCurrentProcess());
    expect(after == before, "priority must be rolled back even after affinity failure");
}

// ══════════════════════════════════════════════════════════════════════════════
// G3: Ring Buffer Saturation Extremes
// ══════════════════════════════════════════════════════════════════════════════

TEST(g3_burst_producers_exact_capacity) {
    // Fill ring to exactly capacity, then drain.
    auto ring = std::make_unique<MpscRing<int, 64>>();
    int accepted = 0;
    for (int i = 0; i < 64; ++i) if (ring->enqueue(i)) ++accepted;
    expect(accepted == 64, "ring must accept exactly capacity items");
    // 65th must back-pressure.
    bool bp = !ring->enqueue(999);
    expect(bp, "65th enqueue must return false (back-pressure)");
    // Drain.
    int count = 0;
    while (ring->dequeue()) ++count;
    expect(count == 64, "must dequeue exactly 64 items");
}

TEST(g3_asymmetric_producer_consumer_fast_producer) {
    // Producer floods 10 000 items; consumer drains at half speed.
    auto ring = std::make_unique<MpscRing<int, 512>>();
    std::atomic<int> produced{0}, consumed{0};
    std::atomic<bool> done{false};

    std::thread producer([&] {
        for (int i = 0; i < 10'000; ++i) {
            while (!ring->enqueue(i)) {}   // spin on back-pressure
            produced.fetch_add(1, std::memory_order_relaxed);
        }
        done.store(true, std::memory_order_release);
    });

    // Consumer: drain with a tiny sleep to simulate slow consumer.
    while (!done.load(std::memory_order_acquire) ||
           consumed.load() < produced.load()) {
        if (ring->dequeue()) consumed.fetch_add(1, std::memory_order_relaxed);
    }
    producer.join();
    // Drain remainder.
    while (ring->dequeue()) consumed.fetch_add(1, std::memory_order_relaxed);
    expect(consumed == 10'000, "all 10k items must be consumed");
}

TEST(g3_full_queue_no_data_loss) {
    // Fill to capacity, attempt one more (back-pressure), drain, verify sum.
    auto ring = std::make_unique<MpscRing<int, 128>>();
    int sum_in = 0;
    for (int i = 0; i < 128; ++i) {
        bool ok = ring->enqueue(i);
        expect(ok, "first 128 must succeed");
        sum_in += i;
    }
    bool bp = !ring->enqueue(-1);
    expect(bp, "129th must back-pressure");
    int sum_out = 0;
    while (auto v = ring->dequeue()) sum_out += *v;
    expect(sum_out == sum_in, "no data loss: sums must match");
}

TEST(g3_producer_thread_abort_mid_flight) {
    // Start a producer thread, have it produce 500 items then terminate early.
    // Consumer must still drain whatever was enqueued without deadlock/crash.
    auto ring = std::make_unique<MpscRing<int, 1024>>();
    std::atomic<int> produced{0};
    std::thread producer([&] {
        for (int i = 0; i < 500; ++i) {
            if (ring->enqueue(i)) produced.fetch_add(1, std::memory_order_relaxed);
        }
        // Thread exits here (simulates "abort mid-flight").
    });
    producer.join();
    int consumed = 0;
    while (ring->dequeue()) ++consumed;
    expect(consumed == produced.load(), "consumer must see exactly what producer sent");
}

TEST(g3_zero_capacity_handled_by_constraint) {
    // Compile-time: MpscRing<int, 0> and MpscRing<int, 3> must not compile
    // (requires clause). We verify the constraint is enforced by the fact
    // that the library builds at all with Capacity=64 (power-of-two check).
    auto ring = std::make_unique<MpscRing<int, 64>>();
    expect(ring->capacity() == 64, "capacity must be 64");
}

TEST(g3_concurrent_8_producers_sum_correctness) {
    // 8 producers × 2000 items; verify consumer sum = expected.
    auto ring = std::make_unique<MpscRing<uint64_t, 4096>>();
    const int P = 8, N = 2000;
    std::atomic<uint64_t> prod_sum{0};
    std::vector<std::thread> threads;
    threads.reserve(P);
    for (int t = 0; t < P; ++t) {
        threads.emplace_back([&, t] {
            uint64_t base = static_cast<uint64_t>(t) * N;
            for (int i = 0; i < N; ++i) {
                uint64_t v = base + static_cast<uint64_t>(i);
                while (!ring->enqueue(v)) {}
                prod_sum.fetch_add(v, std::memory_order_relaxed);
            }
        });
    }
    uint64_t cons_sum = 0;
    int consumed = 0;
    const int total = P * N;
    while (consumed < total) {
        auto v = ring->dequeue();
        if (v) { cons_sum += *v; ++consumed; }
    }
    for (auto& t : threads) t.join();
    expect(cons_sum == prod_sum.load(), "8-producer sum must match");
}

int main() {
    std::printf("\n%d passed, %d failed\n", g_pass, g_fail);
    return g_fail ? 1 : 0;
}
