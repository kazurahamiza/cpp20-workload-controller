# SKILL.md — Engine Swarm Rulebook

Synthesized by Supervisor/CTO from Builder, Breaker, and Optimizer passes.

---

## Rules — Concurrency (Python pass)

**R1: Sentinel must not enter the `task_done` finally block.**
A `None` poison pill that hits a `try/finally` calling `task_done()` raises `ValueError`. Guard the sentinel above the `try`:
```python
if job is None:
    return   # never enters finally
try:
    ...
finally:
    self._queue.task_done()
```

**R2: Use a counter for in-flight tracking, not a scan.**
Scanning `_jobs` for PENDING/RUNNING races with code that mutates `_jobs` under the same lock. Keep a dedicated `_inflight` integer; decrement it atomically when a job becomes terminal; use a `Condition` to wake `wait_all`.

**R3: Fire `_fire_done` outside the state-change lock.**
`cancel()` must set state inside `_lock`, then call `_fire_done` after releasing it. Calling `_fire_done` inside the lock serializes wake-up against any thread already in `job.wait()` — deadlock.

**R4: Jobs must never blocking-wait on sibling jobs.**
A fixed-size thread pool where all workers block on inner jobs deadlocks: inner jobs queue with no free worker. The safe pattern is fire-and-forget (`submit`, no `wait` inside a job).

**R5: Prune `_jobs` only after the inflight counter is correct.**
Pruning (deleting terminal entries from `_jobs`) is safe only as a secondary step after `_inflight` is authoritative. Never let pruning be the signal for "all done".

---

## Patterns — Performance (Python pass)

**P1: `Condition.wait_for` is cheaper than a polling sleep loop.**
Wakes immediately when signalled, costs no CPU while idle, avoids sleep-interval latency. Replace `while True: ... time.sleep(N)` drain loops with it.

**P2: Batch `_jobs` cleanup at a threshold (2 048), not on every job.**
Pruning on every completion adds lock overhead per job. Prune opportunistically once the registry exceeds a threshold.

**P3: Cache `time.monotonic()` to a local before entering the lock.**
Assign to `t_end` before `with self._lock`, then write `job.finished_at = t_end` inside. Avoids a syscall under the lock.

---

## Concurrency Cautions (Python pass)

**C1: Cancelled job inflight counter must decrement under the same lock as the state flip.**
If `cancel()` changes `state` in one acquisition and decrements `_inflight` in another, a racing worker can see `state != PENDING` and skip its own decrement — `wait_all` hangs forever.

**C2: `wait_all` must be robust to new jobs submitted after it starts.**
A `_inflight == 0` check that fires before all nested `submit()` calls are made returns a false "done". The counter solves this only if `submit()` increments it before putting the job on the queue.

**C3: Shutdown flag must be checked after `queue.get()`, not before.**
A worker that checks `_shutdown` before `get()` can miss the flag set between the check and the get. Set the flag, then send one sentinel per worker; each exits on its own sentinel.

---

## Rules — C++20 Builder pass

**CC1: `cv_all_.notify_all()` must be called under `mux_`.**
`condition_variable::wait_for` checks the predicate under the lock. Notifying outside the lock lets the waiter miss the signal between its predicate check and wait entry.

**CC2: `std::vector` + erase-front is O(n) — use `std::queue`.**
`erase(begin())` shifts every remaining element → O(n²) for n jobs. `std::queue` gives O(1) amortized `pop()`.

**CC3: `-pthread` is required on MinGW for `<thread>` and `<mutex>` to link.**
Without it, `std::thread` and related types are present in headers but the linker fails.

**CC4: Static-initializer test registration works in C++20.**
A `TEST()` macro creates a file-scope struct whose constructor runs the test at startup. Keep each test in the same TU as `main` so the linker doesn't strip it.

**CC5: `-Werror` catches `set-but-not-used` on `auto` stat structs.**
Asserting fields of an `auto s = stats()` struct still triggers `-Wunused-but-set-variable`. Add `(void)s;` after the last use.

---

## Rules — C++20 Breaker pass

**CB1: `std::queue` for job queues, never `std::vector` + erase-front.**
O(1) `pop()` vs O(n²) total. Already covered by CC2; stated here as a Breaker finding because it surfaces under burst load.

**CB2: `std::mt19937` is not thread-safe.**
Sharing one RNG across worker jobs is UB. Use per-job seed or `thread_local` RNG.

**CB3: Catch exceptions in the worker loop as `...`, not a specific type.**
`std::function<void()>` erases the throw site. Use catch-all, then record `failed_` count.

---

## Rules — MPSC Ring + Priority Daemon (new swarm)

**DR1: Bounded MPSC rings must use CAS-on-head, not `fetch_add`+gap.**
The `fetch_add` design advances `head_` unconditionally on claim; on back-pressure there is no way to un-claim. Gap slots leave the consumer waiting for `sequence == slot+1` that never comes — a hang. Vyukov-style CAS (load sequence, compare, CAS head, write, release-store sequence+1) has a correct "full → return false" path with no gaps.

**DR2: `alignas(64)` cells × large capacity = stack overflow.**
65 536 cells × 64 B = 4 MB. Default Windows stack is 1 MB → `0xC00000FD` (STATUS_STACK_OVERFLOW) with no useful diagnostic. Allocate large rings on the heap (`std::make_unique`).

**DR3: `_mm_pause()` on CAS failure only, never on the fast path.**
A pause in the uncontended path can halve single-producer throughput (observed: 5.4M → 2.4M items/s when misplaced). Pause belongs exclusively in the CAS-failure branch.

**DR4: Back-pressure spinning corrupts latency measurements.**
A ring too small for the workload makes producers spin, and p50/p99 measure the stall, not the pipeline. Size the ring ≥ workload or block, and re-measure before trusting numbers.

**DR5: `#ifndef NOMINMAX` guard is mandatory on MinGW.**
GCC's MinGW headers pre-define `NOMINMAX 1` in `os_defines.h`; a bare `#define NOMINMAX` is `-Werror=builtin-macro-redefined`.

**DR6: `ntldd.exe` (ships with WinLibs) diagnoses `STATUS_DLL_NOT_FOUND`.**
`0xC0000135` after a clang build usually means the exe was linked against LLVM-MinGW runtimes not on the test shell's PATH. Run `ntldd <exe>` to list DLLs; static-link (`-static-libgcc -static-libstdc++`) or prepend the toolchain's `bin/`.

**DR7: Exit code translation.** `0xC00000FD` = stack overflow; `0xC0000135` = DLL not found. Convert with `$p.ExitCode.ToString('X')` in PowerShell — the decimal is negative and opaque.

## Rules — Compiler / CMake (Optimizer + sanitizer pass)

**CC6: Clang's `-Wunused-variable` and `-Wunused-lambda-capture` are stricter than GCC.**
GCC silently passes unused atomics and unused lambda captures; Clang errors under `-Werror`. Remove unused variables and captures before CI.

**CC7: Use `CheckCXXSourceCompiles` with `CMAKE_REQUIRED_LINK_OPTIONS` to probe sanitizers.**
`CheckCXXCompilerFlag("-fsanitize=address")` returns true even when `libclang_rt.asan` is absent at link time. A full compile+link probe is the only correct check.

---

## Patterns — Optimizer pass

**OP1: Adaptive batch-steal cuts mutex round-trips under load.**
When `queue.size() >= worker_count`, steal up to 8 jobs per lock acquisition. Fall back to 1 when queue is shallow to keep per-job latency low.

**OP2: Noop micro-benchmark measures the dispatcher overhead, not the engine.**
Sub-microsecond jobs make scheduler overhead dominant. Use alloc or cpu workloads for realistic throughput numbers. A noop regression after a batch-steal optimization is expected.

---

## Verified Baselines

| Suite | Language | Compiler | Tests | Result |
|---|---|---|---|---|
| Unit (Builder) | C++20 | GCC 16.2 | 6 | ✅ |
| Breaker stress | C++20 | GCC 16.2 | 7 | ✅ |
| Optimizer (post-patch) | C++20 | GCC 16.2 | 13 | ✅ |
| MPSC daemon unit | C++20 | GCC 16.2 | 10 | ✅ |
| MPSC daemon breaker | C++20 | GCC 16.2 | 9 | ✅ |
| UBSan (trap mode) | C++20 | Clang 23.1 | 4 | ✅ |
| ASan + UBSan | C++20 | Clang 23.1 | 6 | ✅ |

**Compile gate:** `g++ -O3 -std=c++20 -Wall -Wextra -Werror -pthread` → 0 warnings.
**Full CMake gate:** `cmake -B build -DCMAKE_CXX_COMPILER=clang++ -G Ninja && cmake --build build && ctest --test-dir build` → 6/6.

---

## Rules — First-Place Build (wl_controller)

**FB1: `g++` on PATH can resolve to an LLVM-MinGW alias that links incompatible runtimes.**
After installing LLVM-MinGW, `g++` on a fresh shell may be the clang wrapper. Binaries then exit `0xC0000135` (DLL not found). Always build with the absolute WinLibs `g++.exe` path, or prepend WinLibs `bin/` to PATH before both build and run.

**FB2: `[[maybe_unused]]` on a flag you set but never read.**
A `bool boost_ok = true;` you only assign in catch is `-Werror=unused-but-set-variable`. Mark it `[[maybe_unused]]` or log it.

**FB3: The gauntlet's partial-rollback test is the strongest RAII check.**
Set priority (succeeds), then set an invalid affinity (throws), then leave scope. The destructor must still restore priority. If your RAII rollback only runs on the "happy" exception path, this test catches it.

**FB4: PID-reuse tests cannot assert "must throw".**
An exited process's PID can be reused by the OS before you open it. Test for no-crash/no-hang only; assert throwing only for PID 0 and implausible PIDs like 0xFFFFFFF0.

**FB5: Affinity mask validation depends on live CPU count.**
`0xFFFFFFFFFFFFFFFF` throws on < 64-CPU machines but is legal on a 64-CPU host. Gate the assertion behind `GetSystemInfo`/`dwNumberOfProcessors < 64`.

**FB6: Peak RSS via PowerShell `Start-Process` + `WorkingSet64` sampling.**
Poll `$p.WorkingSet64 / 1MB` every 20 ms while the process runs; track the max. Good enough for MB-granularity reporting without adding a profiler dependency.

**FB7: Use `CreateProcess` over `std::system()` for child job execution.**
`std::system()` goes through the shell twice (spawns `cmd.exe`, which spawns the target), loses the real exit code on many programs, is vulnerable to command-line injection via metacharacters, and cannot inherit handles cleanly. `CreateProcess` with `bInheritHandles=TRUE`, `WaitForSingleObject(hProcess, INFINITE)`, and `GetExitCodeProcess` gives the real exit code, proper stdout/stderr inheritance, and no shell injection surface. Pattern:
```cpp
char cmdline[512];
std::snprintf(cmdline, sizeof(cmdline), "cmd.exe /C %s", item.cmd);
STARTUPINFOA si{}; si.cb = sizeof(si);
PROCESS_INFORMATION pi{};
CreateProcessA(nullptr, cmdline, nullptr, nullptr, TRUE, 0, nullptr, nullptr, &si, &pi);
CloseHandle(pi.hThread);
WaitForSingleObject(pi.hProcess, INFINITE);
DWORD exit_code; GetExitCodeProcess(pi.hProcess, &exit_code);
CloseHandle(pi.hProcess);
```
Wrap in `cmd.exe /C` only for shell built-ins (`echo`, `dir`, `type`). For real executables pass the path directly as `lpApplicationName`.
