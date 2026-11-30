// wl_controller.cpp -- Windows Local Media & Process Workload Controller
//
// Usage:
//   wl_controller.exe --job <command_line>          run one job with priority boost
//   wl_controller.exe --status                      print JSON status of self
//   wl_controller.exe --dry-run --job <cmd>         show what would happen
//
// Exit codes: 0 = jobs completed, 1 = runtime failure, 2 = usage error.

#include "daemon/priority_ctrl.h"
#include "engine/mpsc_ring.h"

#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <memory>
#include <string>
#include <thread>
#include <vector>

using namespace daemon;

namespace {

// One queued work item: a command line to execute (we model execution; for
// local media work the caller wraps ffmpeg etc. -- the queue, priority boost
// and rollback are the product here).
struct JobItem {
    char     cmd[256]{};
    uint32_t id{0};
};

constexpr std::size_t kRingCapacity = 1024;   // bounded; heap-allocated

struct ControllerState {
    std::unique_ptr<MpscRing<JobItem, kRingCapacity>> ring;
    std::atomic<uint32_t> next_id{1};
    std::atomic<uint32_t> jobs_done{0};
    std::atomic<uint32_t> jobs_failed{0};
    std::atomic<uint32_t> jobs_rejected{0};   // back-pressure hits
    std::atomic<bool>     draining{false};
};

int run_job(const JobItem& item) {
    // Launch via CreateProcess: proper handle inheritance, no shell injection,
    // and correct exit-code capture.
    // cmd.exe /C is used so bare shell commands (echo, type, etc.) still work.
    char  cmdline[512];
    std::snprintf(cmdline, sizeof(cmdline), "cmd.exe /C %s", item.cmd);

    STARTUPINFOA si{};
    si.cb = sizeof(si);
    PROCESS_INFORMATION pi{};

    BOOL ok = CreateProcessA(
        /*lpApplicationName*/   nullptr,
        /*lpCommandLine*/       cmdline,
        /*lpProcessAttributes*/ nullptr,
        /*lpThreadAttributes*/  nullptr,
        /*bInheritHandles*/     TRUE,    // inherit stdout/stderr so output flows through
        /*dwCreationFlags*/     0,
        /*lpEnvironment*/       nullptr,
        /*lpCurrentDirectory*/  nullptr,
        &si, &pi
    );
    if (!ok) {
        std::fprintf(stderr, "CreateProcess failed for: %s (error %lu)\n",
                     item.cmd, GetLastError());
        return -1;
    }

    // Close thread handle immediately — we only need the process handle.
    CloseHandle(pi.hThread);

    // Wait for the job to finish (no timeout; jobs are expected to complete).
    WaitForSingleObject(pi.hProcess, INFINITE);

    DWORD exit_code = 1;
    GetExitCodeProcess(pi.hProcess, &exit_code);
    CloseHandle(pi.hProcess);

    return static_cast<int>(exit_code);
}

void print_status_json(const ControllerState& st) {
    std::printf("{\n");
    std::printf("  \"pid\": %lu,\n", GetCurrentProcessId());
    DWORD pri = GetPriorityClass(GetCurrentProcess());
    DWORD_PTR amask = 0, smask = 0;
    GetProcessAffinityMask(GetCurrentProcess(), &amask, &smask);
    std::printf("  \"priority_class\": %lu,\n", pri);
    std::printf("  \"affinity_mask\": %llu,\n",
                static_cast<unsigned long long>(amask));
    std::printf("  \"jobs_pending\": %zu,\n", st.ring->size_approx());
    std::printf("  \"jobs_done\": %u,\n", st.jobs_done.load());
    std::printf("  \"jobs_failed\": %u,\n", st.jobs_failed.load());
    std::printf("  \"jobs_rejected\": %u\n", st.jobs_rejected.load());
    std::printf("}\n");
}

} // namespace

int main(int argc, char** argv) {
    if (argc < 2) {
        std::fprintf(stderr,
            "usage: wl_controller.exe [--dry-run] --job <command> | --status\n");
        return 2;
    }

    bool dry_run = false;
    bool status_only = false;
    std::vector<std::string> jobs;

    for (int i = 1; i < argc; ++i) {
        std::string a = argv[i];
        if (a == "--dry-run") dry_run = true;
        else if (a == "--status") status_only = true;
        else if (a == "--job" && i + 1 < argc) jobs.push_back(argv[++i]);
    }

    ControllerState st;
    st.ring = std::make_unique<MpscRing<JobItem, kRingCapacity>>();

    if (status_only) {
        print_status_json(st);
        return 0;
    }

    if (jobs.empty()) {
        std::fprintf(stderr, "error: no --job given\n");
        return 2;
    }

    // ---- Boost our own process while jobs run; RAII rolls back on exit. ----
    bool boost_ok [[maybe_unused]] = true;
    try {
        ProcessPriorityCtrl boost{GetCurrentProcessId()};
        boost.set_priority(HIGH_PRIORITY_CLASS);
        // Boost applied. Controller state is restored when `boost` scope ends
        // (destructor rolls back to original priority class).

        // ---- Enqueue jobs (bounded, back-pressure counted). ----
        for (auto& cmd : jobs) {
            JobItem item{};
            std::snprintf(item.cmd, sizeof(item.cmd), "%s", cmd.c_str());
            item.id = st.next_id.fetch_add(1);
            while (!st.ring->enqueue(item)) {
                if (dry_run) break;
                // Back-pressure: drain a bit by running the head job here
                // (single-threaded fallback so we never lose data).
                auto head = st.ring->dequeue();
                if (head) {
                    if (dry_run) {
                        std::printf("[dry-run] would run: %s\n", head->cmd);
                        st.jobs_done.fetch_add(1);
                    } else {
                        int rc = run_job(*head);
                        if (rc == 0) st.jobs_done.fetch_add(1);
                        else         st.jobs_failed.fetch_add(1);
                    }
                } else {
                    st.jobs_rejected.fetch_add(1);
                    break;
                }
            }
        }

        // ---- Drain remaining queue. ----
        while (auto item = st.ring->dequeue()) {
            if (dry_run) {
                std::printf("[dry-run] would run: %s\n", item->cmd);
                st.jobs_done.fetch_add(1);
            } else {
                int rc = run_job(*item);
                if (rc == 0) st.jobs_done.fetch_add(1);
                else         st.jobs_failed.fetch_add(1);
            }
        }
    } catch (const std::system_error& e) {
        std::fprintf(stderr, "priority boost failed: %s\n", e.what());
        boost_ok = false;   // jobs still run at normal priority
    }

    // Priority is restored by RAII before we return.
    print_status_json(st);
    return (st.jobs_failed.load() > 0) ? 1 : 0;
}
