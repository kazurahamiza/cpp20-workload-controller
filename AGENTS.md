# AGENTS.md — Autonomous Swarm Orchestration

## Topology

```
Supervisor/CTO (this session)
├── Builder Agent         — wl_controller: MPSC job queue + priority daemon + CLI
├── Adversarial Breaker   — edge cases: bad PIDs, affinity limits, saturation, cancel
└── Optimizer Agent       — enqueue/dequeue overhead, peak RSS, compile stability
```

---

## Architectural Rules (enforced, not optional)

### 1. LANGUAGE LOCK
All core modules: native **C++20**, stdlib + Windows API only. No third-party deps.

### 2. MANDATORY COMPILE GATE
```
g++ -O3 -std=c++20 -Wall -Wextra -Werror -pthread <sources> -I engine -I daemon
```
Zero warnings or errors. Gate must pass before any hand-off.

### 3. DELIVERABLES

| Path | Owner |
|---|---|
| `engine/mpsc_ring.h` | Builder (bounded lock-free MPSC, `alignas(64)`, CAS-on-head) |
| `daemon/priority_ctrl.h` / `.cpp` | Builder (RAII, rollback, dry-run, JSON status) |
| `wl_controller.cpp` | Builder (CLI entry point, job dispatch) |
| `build/wl_controller.exe` | Builder |
| `daemon/tests/unit/test_gauntlet.cpp` | Breaker |
| `reports/first_place_build.md` | Optimizer |
| `SKILL.md` | Supervisor (all failures + fixes) |

### 4. DESIGN CONSTRAINTS
- MPSC ring: `std::atomic`, explicit `acquire`/`release`/`relaxed`, `alignas(64)` on head/tail/cells.
- Bounded capacity; back-pressure returns `false`, never drops silently.
- Priority controller: RAII `UniqueHandle`, rollback on any `SetPriority*` / `SetAffinity*` failure.
- Dry-run mode: print actions without applying them.
- JSON status output: `--status` flag writes `{pid, priority_class, affinity_mask, jobs_pending}`.
- No dynamic allocation in the hot enqueue/dequeue path.
- Large rings (>= 4096 cells at 64 B each = 256 KB+): heap-allocate via `std::make_unique`.

### 5. STRICT PROOF RULE
Every bug found must have:
1. A dedicated failing test case that reproduces it.
2. A fix applied to `engine/` or `daemon/`.
3. A passing re-verification run.
No fabricated metrics. Report exact command output.

### 6. SKILL SYNTHESIS
Every compiler error, edge-case failure, and fix is appended to `SKILL.md` immediately.

---

## Compile + test commands
```
# Build everything
g++ -O3 -std=c++20 -Wall -Wextra -Werror -pthread \
    daemon/priority_ctrl.cpp wl_controller.cpp \
    -I engine -I daemon -o build/wl_controller.exe

# Gauntlet tests
g++ -O3 -std=c++20 -Wall -Wextra -Werror -pthread \
    daemon/priority_ctrl.cpp daemon/tests/unit/test_gauntlet.cpp \
    -I engine -I daemon -o build/test_gauntlet.exe && build/test_gauntlet.exe
```
