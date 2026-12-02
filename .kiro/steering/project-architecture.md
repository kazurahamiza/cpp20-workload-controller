---
inclusion: always
---

# C++20 Workload Controller — Skeleton Crew Architecture

## Project Overview
This repository implements a C++20 system workload controller structured under the Skeleton Crew pattern, splitting core responsibilities into two distinct applications built on a shared CMake C++20 foundation:
1. `./daemon` — Background workload monitoring and service daemon.
2. `./engine` — Active workload execution, scheduling, and priority optimization engine.
3. `./wl_controller.cpp` — Unified C++20 controller entry point and orchestration layer.
4. `./reports` — Runtime telemetry, benchmarks, and audit output logs.

## Coding & Build Standards
- **Language Standard:** Strict ISO C++20 (`CMAKE_CXX_STANDARD 20`, `CMAKE_CXX_STANDARD_REQUIRED ON`).
- **Memory & Concurrency:** Prefer RAII, `std::jthread`, `std::stop_token`, `std::atomic`, and deterministic resource cleanup over raw pointers or manual thread detachment.
- **Build System:** All targets must build cleanly via root `CMakeLists.txt` (`cmake -B build -DCMAKE_BUILD_TYPE=Release && cmake --build build --config Release`).
- **Agent & Skill Alignment:** Respect role boundaries defined in `AGENTS.md` and reusable execution workflows in `SKILL.md`.