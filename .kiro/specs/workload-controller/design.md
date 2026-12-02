\# Technical Design — C++20 Workload Controller



\## Architecture

\- \*\*Shared Core \& Entry (`wl\_controller.cpp`, `CMakeLists.txt`):\*\* Defines C++20 build targets, shared workload structures, and CLI/control dispatch.

\- \*\*Application 1 (`./daemon`):\*\* Lightweight background service loop responsible for system state polling, threshold checks, and lifecycle supervision.

\- \*\*Application 2 (`./engine`):\*\* High-throughput C++20 execution module responsible for process/thread priority adjustments and workload throttling.

\- \*\*Reporting Layer (`./reports`):\*\* Structured output sink capturing execution logs and performance summaries.

