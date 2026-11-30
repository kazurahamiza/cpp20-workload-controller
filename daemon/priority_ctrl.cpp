// priority_ctrl.cpp -- Windows process/thread priority & affinity (C++20)
#include "priority_ctrl.h"

namespace daemon {

ProcessPriorityCtrl::ProcessPriorityCtrl(DWORD pid, DWORD desired_access) {
    // Try to open the process with requested rights first; fall back to query-only
    // so we can at least read (and report) the original priority.
    proc_ = UniqueHandle{ OpenProcess(desired_access, FALSE, pid) };
    if (!proc_.valid()) {
        // Retry with query-only access to distinguish "no such process"
        // from "no permission".
        const DWORD err = GetLastError();
        UniqueHandle q = UniqueHandle{
            OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid)
        };
        if (!q.valid())
            throw_last_error("OpenProcess: no such process or access denied");
        throw std::system_error{
            static_cast<int>(err),
            std::system_category(),
            "OpenProcess: process exists but access denied"
        };
    }

    DWORD pri = GetPriorityClass(proc_.get());
    if (pri == 0)
        throw_last_error("GetPriorityClass");
    original_priority_ = pri;

    DWORD_PTR proc_mask = 0, sys_mask = 0;
    if (GetProcessAffinityMask(proc_.get(), &proc_mask, &sys_mask))
        original_affinity_ = proc_mask;
}

void ProcessPriorityCtrl::set_priority(DWORD priority_class) {
    if (!SetPriorityClass(proc_.get(), priority_class))
        throw_last_error("SetPriorityClass");
    priority_changed_ = true;
}

void ProcessPriorityCtrl::set_affinity(DWORD_PTR affinity_mask) {
    if (!SetProcessAffinityMask(proc_.get(), affinity_mask))
        throw_last_error("SetProcessAffinityMask");
    affinity_changed_ = true;
}

ProcessPriorityCtrl::~ProcessPriorityCtrl() noexcept {
    // Roll back to original state on destruction (best-effort, never throws).
    if (priority_changed_) {
        SetPriorityClass(proc_.get(), original_priority_);   // best-effort
    }
    if (affinity_changed_ && original_affinity_ != 0) {
        SetProcessAffinityMask(proc_.get(), original_affinity_);   // best-effort
    }
}

ThreadPriorityCtrl::ThreadPriorityCtrl(HANDLE thread_handle)
    : thread_{thread_handle}
{
    if (thread_ == nullptr || thread_ == INVALID_HANDLE_VALUE)
        throw std::system_error{
            static_cast<int>(ERROR_INVALID_HANDLE),
            std::system_category(),
            "ThreadPriorityCtrl: invalid thread handle"
        };

    original_priority_ = GetThreadPriority(thread_);
    if (original_priority_ == THREAD_PRIORITY_ERROR_RETURN)
        throw_last_error("GetThreadPriority");
}

void ThreadPriorityCtrl::set_priority(int priority) {
    if (thread_ == nullptr || thread_ == INVALID_HANDLE_VALUE)
        throw std::system_error{
            static_cast<int>(ERROR_INVALID_HANDLE),
            std::system_category(),
            "set_priority: invalid thread handle"
        };
    if (SetThreadPriority(thread_, priority) == 0)
        throw_last_error("SetThreadPriority");
    priority_changed_ = true;
}

ThreadPriorityCtrl::~ThreadPriorityCtrl() noexcept {
    // Roll back on destruction, best-effort.
    if (priority_changed_) {
        SetThreadPriority(thread_, original_priority_);   // best-effort
    }
}

} // namespace daemon
