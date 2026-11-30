// job_engine.h -- minimal concurrent job engine (C++20, stdlib only)
#pragma once

#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <functional>
#include <mutex>
#include <queue>
#include <string>
#include <thread>
#include <vector>

namespace engine {

enum class JobState : std::uint8_t {
    Pending, Running, Done, Failed, Cancelled
};

struct JobResult {
    JobState state{JobState::Pending};
    std::string error;   // non-empty iff Failed
};

class Engine {
public:
    explicit Engine(unsigned workers = 4);
    ~Engine();

    Engine(const Engine&) = delete;
    Engine& operator=(const Engine&) = delete;

    // Submit a task; returns its index (usable with wait/get/once it runs).
    // Tasks are std::function<void()> -- results are delivered by the task
    // itself (capture a promise/pointer), keeping the core zero-bloat.
    std::size_t submit(std::function<void()> fn, std::string name = {});

    // Wait for ALL submitted jobs to reach a terminal state.
    bool wait_all(std::chrono::milliseconds timeout);

    // In-flight and completed counters (snapshot).
    struct Stats {
        std::uint64_t submitted{0};
        std::uint64_t completed{0};   // done + failed
        std::uint64_t failed{0};
        std::uint64_t inflight{0};
    };
    Stats stats() const;

    // Stop: drain (default) or force. Idempotent.
    void shutdown(bool drain = true);

private:
    void worker_loop();

    std::vector<std::thread> workers_;
    std::mutex mux_;
    std::condition_variable cv_jobs_;   // signals workers: queue non-empty
    std::condition_variable cv_all_;    // signals wait_all: inflight == 0
    std::queue<std::pair<std::function<void()>, std::string>> queue_;
    std::atomic<std::uint64_t> inflight_{0};
    std::atomic<std::uint64_t> submitted_{0};
    std::atomic<std::uint64_t> completed_{0};
    std::atomic<std::uint64_t> failed_{0};
    bool stopping_ = false;
    unsigned worker_count_ = 0;
};

} // namespace engine
