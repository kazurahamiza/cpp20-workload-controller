\# Requirements Specification — C++20 Workload Controller



\## Requirement 1: Dual-Application Skeleton Crew Separation

\- \*\*User Story:\*\* As a system operator, I want the background monitoring daemon (`./daemon`) and active execution engine (`./engine`) decoupled into separate application folders so each component can be built, tested, and deployed independently while sharing core C++20 workload definitions.

\- \*\*Acceptance Criteria:\*\*

&#x20; 1. `./daemon` and `./engine` reside in separate root-level directories.

&#x20; 2. Both applications compile cleanly under C++20 via root `CMakeLists.txt`.



\## Requirement 2: Deterministic Workload Control \& Reporting

\- \*\*User Story:\*\* As a developer, I want `wl\_controller.cpp` to coordinate workload states and output verifiable telemetry into `./reports`.

\- \*\*Acceptance Criteria:\*\*

&#x20; 1. Executing the controller initializes workload policies without memory leaks or unhandled exceptions.

&#x20; 2. Execution metrics and status reports are written deterministically to `./reports`.

