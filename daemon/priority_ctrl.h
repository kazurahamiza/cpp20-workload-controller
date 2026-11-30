// priority_ctrl.h -- Windows process/thread priority & affinity controller (C++20)
// RAII wrappers; rolls back to original priority on destruction or failure.
#pragma once

#ifndef _WIN32
#  error "priority_ctrl.h is Windows-only"
#endif

#include <cstdint>
#include <string>
#include <system_error>

#define WIN32_LEAN_AND_MEAN
#ifndef NOMINMAX
#  define NOMINMAX
#endif
#include <windows.h>

namespace daemon {

// RAII wrapper around a raw HANDLE that calls CloseHandle on destruction.
struct UniqueHandle {
    HANDLE h = INVALID_HANDLE_VALUE;

    explicit UniqueHandle(HANDLE handle = INVALID_HANDLE_VALUE) noexcept : h{handle} {}
    ~UniqueHandle() noexcept { reset(); }

    UniqueHandle(UniqueHandle&& o) noexcept : h{o.h} { o.h = INVALID_HANDLE_VALUE; }
    UniqueHandle& operator=(UniqueHandle&& o) noexcept {
        if (this != &o) { reset(); h = o.h; o.h = INVALID_HANDLE_VALUE; }
        return *this;
    }

    UniqueHandle(const UniqueHandle&)            = delete;
    UniqueHandle& operator=(const UniqueHandle&) = delete;

    bool valid() const noexcept {
        return h != INVALID_HANDLE_VALUE && h != nullptr;
    }

    void reset() noexcept {
        if (valid()) { CloseHandle(h); h = INVALID_HANDLE_VALUE; }
    }

    HANDLE get() const noexcept { return h; }
};

// Error helper: throw std::system_error with the last Win32 error.
[[noreturn]] inline void throw_last_error(const char* ctx) {
    throw std::system_error{
        static_cast<int>(GetLastError()),
        std::system_category(),
        ctx
    };
}

// Priority controller for a process by PID.
// Saves original priority class on construction; rolls back on destruction
// or if set() throws.
class ProcessPriorityCtrl {
public:
    // Open the target process. Throws std::system_error on failure.
    explicit ProcessPriorityCtrl(DWORD pid,
                                 DWORD desired_access = PROCESS_SET_INFORMATION |
                                                        PROCESS_QUERY_INFORMATION);
    ~ProcessPriorityCtrl() noexcept;

    ProcessPriorityCtrl(const ProcessPriorityCtrl&)            = delete;
    ProcessPriorityCtrl& operator=(const ProcessPriorityCtrl&) = delete;
    ProcessPriorityCtrl(ProcessPriorityCtrl&&)                 = default;

    // Set a new priority class (e.g. HIGH_PRIORITY_CLASS). Throws on failure;
    // rollback is attempted automatically before the exception propagates.
    void set_priority(DWORD priority_class);

    // Set CPU affinity mask. Throws on failure.
    void set_affinity(DWORD_PTR affinity_mask);

    DWORD original_priority() const noexcept { return original_priority_; }

private:
    UniqueHandle proc_;
    DWORD        original_priority_{NORMAL_PRIORITY_CLASS};
    DWORD_PTR    original_affinity_{0};
    bool         priority_changed_{false};
    bool         affinity_changed_{false};
};

// Priority controller for a thread by HANDLE (the caller owns the handle).
class ThreadPriorityCtrl {
public:
    // Does NOT take ownership of the handle.
    explicit ThreadPriorityCtrl(HANDLE thread_handle);
    ~ThreadPriorityCtrl() noexcept;

    ThreadPriorityCtrl(const ThreadPriorityCtrl&)            = delete;
    ThreadPriorityCtrl& operator=(const ThreadPriorityCtrl&) = delete;

    void set_priority(int priority);   // e.g. THREAD_PRIORITY_HIGHEST

    int original_priority() const noexcept { return original_priority_; }

private:
    HANDLE thread_;          // non-owning
    int    original_priority_{THREAD_PRIORITY_NORMAL};
    bool   priority_changed_{false};
};

} // namespace daemon
