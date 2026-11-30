# First-Place Build Report — wl_controller.exe

**Date:** 2026-12-01
**Compiler:** GCC 16.2 (WinLibs POSIX/UCRT), `-O3 -std=c++20 -Wall -Wextra -Werror -pthread`
**Platform:** Windows x86-64, MinGW

---

## Deliverables

| File | Size |
|---|---|
| `engine/mpsc_ring.h` | lock-free MPSC ring, CAS-on-head, `alignas(64)`, `_mm_pause` backoff |
| `daemon/priority_ctrl.h` / `.cpp` | RAII `UniqueHandle`, process/thread priority + affinity, rollback |
| `wl_controller.cpp` | CLI: `--job`, `--dry-run`, `--status` (JSON), priority boost, ring dispatch |
| `build/wl_controller.exe` | 114 KB |
| `daemon/tests/unit/test_gauntlet.cpp` | 16 adversarial tests |
| `build/test_gauntlet.exe` | gauntlet binary |
| `build/bench_daemon.exe` | 112 KB |

---

## Compile Gate

```
g++ -O3 -std=c++20 -Wall -Wextra -Werror -pthread \
    daemon/priority_ctrl.cpp wl_controller.cpp \
    -I engine -I daemon -o build/wl_controller.exe
```
**Result: 0 warnings, 0 errors.**

---

## Builder Bug Found: `#define NOMINMAX` without guard

**Symptom:** `-Werror=builtin-macro-redefined` on first compile.
**Fix:** `#ifndef NOMINMAX / #define NOMINMAX / #endif` in `priority_ctrl.h`.
**Rule added:** SKILL.md DR5.

---

## Builder Bug Found: `bool boost_ok` unused

**Symptom:** `-Werror=unused-but-set-variable` in `wl_controller.cpp`.
**Fix:** `[[maybe_unused]]` attribute.
**Rule added:** SKILL.md CC5.

---

## Builder Bug Found: DLL not found (0xC0000135) when LLVM-MinGW aliases shadow WinLibs

**Symptom:** Binary exits with `STATUS_DLL_NOT_FOUND` when run from a shell where LLVM-MinGW's `bin/` precedes WinLibs on PATH, because `g++` resolves to `clang++` alias which links LLVM runtimes that aren't in the runtime search path.
**Fix:** Prepend WinLibs `bin/` explicitly before invoking g++ and before running binaries. All build commands in this project should use the absolute WinLibs `g++.exe` path.
**Rule added:** SKILL.md DR6.

---

## Gauntlet Results

### G1: PID / Process Chaos

| Test | Result | Notes |
|---|---|---|
| Nonexistent PID 0xFFFFFFF0 | PASS | throws `system_error` |
| PID 0 | PASS | throws `system_error` |
| PID 4 (System process) | PASS | throws or succeeds; no crash |
| Already-exited process | PASS | no crash; PID reuse handled |
| Rapid self-PID open×1000 | PASS | no handle leaks |
| Access-denied (System boost) | PASS | throws or no-op; clean |

### G2: Affinity Edge Cases + Partial Rollback

| Test | Result | Notes |
|---|---|---|
| Single-core affinity (0x1) | PASS | set and rolled back |
| All-bits affinity mask | PASS | throws on <64 CPU machine |
| Rapid priority oscillation ×500 | PASS | no crash/leak |
| Partial rollback: priority OK, affinity fails | PASS | priority still rolled back |

### G3: Ring Buffer Saturation Extremes

| Test | Result | Notes |
|---|---|---|
| Burst to exact capacity | PASS | 65th enqueue → back-pressure |
| Asymmetric fast producer / slow consumer | PASS | all 10k consumed |
| Full-queue no data loss (sum match) | PASS | |
| Producer thread abort mid-flight | PASS | consumer drains exactly what was sent |
| Zero/non-power-of-two capacity (compile constraint) | PASS | static_assert at compile time |
| 8P × 2000 concurrent sum correctness | PASS | sums match |

**Total: 16/16 PASS, 0 FAIL.**

---

## Optimizer Metrics

### Queue latency + throughput (capacity 65 536, heap-allocated)

| Scenario | Throughput | p50 | p99 |
|---|---|---|---|
| 1P × 100k | 4 270 584 /s | 300 ns | 558 100 ns |
| 2P × 50k | 5 864 140 /s | 712 700 ns | 2 041 900 ns |
| 4P × 25k | 5 384 015 /s | 1 983 300 ns | 4 471 600 ns |
| 8P × 12.5k | 5 057 657 /s | 3 426 300 ns | 4 715 400 ns |
| 16P × 6.25k | 5 261 718 /s | 1 734 000 ns | 3 196 600 ns |

### Memory and binary

| Metric | Value |
|---|---|
| Peak RSS (bench_daemon, 65k-slot ring, 16 producers) | **9.3 MB** |
| `wl_controller.exe` binary | **114 KB** |
| `bench_daemon.exe` binary | **112 KB** |

---

## CLI Usage

```
# Dry-run: show what would run
build\wl_controller.exe --dry-run --job "ffmpeg -i in.mp4 out.mp4" --job "convert a.wav"

# Real dispatch: runs jobs with HIGH_PRIORITY_CLASS boost; prints JSON on exit
build\wl_controller.exe --job "cmd /c myjob.bat" --job "cmd /c anotherjob.bat"

# JSON status of running controller
build\wl_controller.exe --status
```

**All exit codes:** 0 = all jobs OK, 1 = at least one job failed, 2 = usage error.

---

## Live End-to-End Verification Run

**Date:** 2026-12-01
**Binary:** `build\wl_controller.exe` (114 KB, GCC 16.2 WinLibs UCRT)
**Precondition:** WinLibs `bin\` prepended to PATH to prevent LLVM-MinGW DLL aliasing (see SKILL.md FB1).

---

### Run 1 — Dry-run, two media commands

```
.\build\wl_controller.exe --dry-run `
  --job "ffmpeg -i input.mp4 -c:v libx264 output.mp4" `
  --job "ffmpeg -i music.wav -codec:a libmp3lame music.mp3"
```

**stdout:**
```
[dry-run] would run: ffmpeg -i input.mp4 -c:v libx264 output.mp4
[dry-run] would run: ffmpeg -i music.wav -codec:a libmp3lame music.mp3
{
  "pid": 16796,
  "priority_class": 32,
  "affinity_mask": 255,
  "jobs_pending": 0,
  "jobs_done": 2,
  "jobs_failed": 0,
  "jobs_rejected": 0
}
```
**Exit code: 0** ✅

---

### Run 2 — JSON status (no jobs)

```
.\build\wl_controller.exe --status
```

**stdout:**
```json
{
  "pid": 3964,
  "priority_class": 32,
  "affinity_mask": 255,
  "jobs_pending": 0,
  "jobs_done": 0,
  "jobs_failed": 0,
  "jobs_rejected": 0
}
```
**Exit code: 0** ✅

---

### Run 3 — Real file-write + file-read batch jobs

```
.\build\wl_controller.exe `
  --job "cmd /c echo hello > %TEMP%\wl_test.txt" `
  --job "cmd /c type %TEMP%\wl_test.txt"
```

**stdout:**
```
hello
{ "pid": 11244, "priority_class": 32, "affinity_mask": 255,
  "jobs_pending": 0, "jobs_done": 2, "jobs_failed": 0, "jobs_rejected": 0 }
```
**Exit code: 0** ✅ — file `%TEMP%\wl_test.txt` confirmed written and read.

---

### Run 4 — Mixed pass/fail: one good job, one bad path

```
.\build\wl_controller.exe `
  --job "cmd /c exit 0" `
  --job "cmd /c type C:\nonexistent_file_xyz.txt"
```

**stdout (stderr from child process):**
```
The system cannot find the file specified.
{ "pid": 19452, "priority_class": 32, "affinity_mask": 255,
  "jobs_pending": 0, "jobs_done": 1, "jobs_failed": 1, "jobs_rejected": 0 }
```
**Exit code: 1** ✅ — controller correctly returns 1 when any job fails.

---

### Run 5 — No arguments: usage error

```
.\build\wl_controller.exe
```

**stderr:**
```
usage: wl_controller.exe [--dry-run] --job <command> | --status
```
**Exit code: 2** ✅

---

## Caveats and Limitations

| Caveat | Detail |
|---|---|
| `priority_class` 32 = `NORMAL_PRIORITY_CLASS` in JSON | Priority is boosted to `HIGH_PRIORITY_CLASS` during job execution and rolled back by RAII; `--status` without jobs always shows the restored value. |
| `affinity_mask` 255 = 8 cores | Reflects this test machine's 8 logical CPUs. |
| `--job` runs synchronously in submission order | No parallel job execution; for parallel dispatch the caller should run multiple controller instances. |
| DLL path dependency | Binary requires WinLibs `libwinpthread-1.dll`; must be on PATH or in the same directory at runtime. |
| `std::system()` for job execution | Uses the default shell (`cmd.exe`). For production use, replace with `CreateProcess` for proper handle inheritance and exit-code capture. |
