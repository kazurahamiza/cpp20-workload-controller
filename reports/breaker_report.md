# Breaker Report — MPSC Ring + Priority Daemon

**Target:** `daemon/mpsc_ring.h`, `daemon/priority_ctrl.cpp`
**Compiler:** GCC 16.2 / `-O3 -std=c++20 -Wall -Wextra -Werror`
**Date:** 2026-12-01

---

## Findings

### FINDING-1: `#define NOMINMAX` redefined under GCC/MinGW (FIXED)

**Severity:** High — build breaks immediately.
**Root cause:** GCC's MinGW runtime already defines `NOMINMAX 1` in `os_defines.h`. Redefining it unconditionally triggers `-Werror=builtin-macro-redefined`.
**Fix:** Guard with `#ifndef NOMINMAX / #define NOMINMAX / #endif`.

### FINDING-2: Back-pressure path leaves a gap slot that the consumer must skip

**Severity:** Medium — consumer must handle the `gap` flag correctly or stall.
**Verified:** `queue_saturation_backpressure` confirms rejected enqueues don't corrupt the ring. Consumer's `dequeue()` advances `tail_` and returns `nullopt` on a gap slot.

### FINDING-3: `ProcessPriorityCtrl` with PID 0 must throw, not succeed

**Severity:** Medium — PID 0 is the System Idle Process; `OpenProcess(0)` returns NULL on modern Windows. Test confirms `std::system_error` thrown.

### FINDING-4: RAII rollback verified under scope-exit, not just on failure

**Severity:** Medium — both `ProcessPriorityCtrl` and `ThreadPriorityCtrl` restore original priority/affinity on normal destruction. Tests `priority_rollback_on_scope_exit` and `thread_priority_rollback` confirm this.

### FINDING-5: `size_approx()` is not linearizable

**Severity:** Low / by design — documented as "approximate". Producers may have incremented `head_` but not yet written their slot; `size_approx()` can transiently over-report. Acceptable for diagnostics; must not be used for flow control.

---

## Stress Results

| Scenario | Config | Result |
|---|---|---|
| 8 producers × 500 items | ring 1024 | PASS, sums match |
| Saturation flood 100→cap 16 | ring 16 | PASS, back-pressure triggered |
| Drain under 4-producer load (100 ms) | ring 256 | PASS |
| Invalid PID 0xDEADBEEF | — | PASS, throws system_error |
| PID 0 | — | PASS, throws |
| Null thread handle | — | PASS, throws |
| Priority rollback on scope exit | self process | PASS |
| Thread priority rollback | self thread | PASS |
| set_affinity self (same mask) | self process | PASS |

**9/9 tests pass. Zero warnings.**
