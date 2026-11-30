// job_engine.cpp -- minimal concurrent job engine (C++20, stdlib only)
#include "job_engine.h"
#include <stdexcept>
#include <vector>

namespace engine {

Engine::Engine(unsigned workers) {
    if (workers == 0) throw std::invalid_argument("workers must be >= 1");
    worker_count_ = workers;
    workers_.reserve(workers);
    for (unsigned i = 0; i < workers; ++i)
        workers_.emplace_back([this]{ worker_loop(); });
}

Engine::~Engine() {
    shutdown(false);
}

std::size_t Engine::submit(std::function<void()> fn, std::string name) {
    if (!fn) throw std::invalid_argument("null job function");
    std::size_t idx;
    {
        std::lock_guard lock{mux_};
        if (stopping_) throw std::runtime_error("engine is shut down");
        idx = submitted_.load(std::memory_order_relaxed);
        queue_.emplace(std::move(fn), std::move(name));
        inflight_.fetch_add(1, std::memory_order_relaxed);
        submitted_.fetch_add(1, std::memory_order_relaxed);
    }
    cv_jobs_.notify_one();
    return idx;
}

bool Engine::wait_all(std::chrono::milliseconds timeout) {
    std::unique_lock lock{mux_};
    return cv_all_.wait_for(lock, timeout,
        [this]{ return inflight_.load(std::memory_order_relaxed) == 0; });
}

Engine::Stats Engine::stats() const {
    Stats s;
    s.submitted  = submitted_.load(std::memory_order_relaxed);
    s.failed     = failed_.load(std::memory_order_relaxed);
    s.completed  = completed_.load(std::memory_order_relaxed);
    s.inflight   = inflight_.load(std::memory_order_relaxed);
    return s;
}

void Engine::shutdown(bool drain) {
    if (drain)
        wait_all(std::chrono::milliseconds{10'000});
    {
        std::lock_guard lock{mux_};
        stopping_ = true;
    }
    cv_jobs_.notify_all();
    for (auto& t : workers_)
        if (t.joinable()) t.join();
    workers_.clear();
}

void Engine::worker_loop() {
    // Local batch: steal up to 8 jobs per lock — only when queue has depth.
    std::vector<std::function<void()>> batch;
    batch.reserve(8);

    while (true) {
        {
            std::unique_lock lock{mux_};
            cv_jobs_.wait(lock, [this]{
                return stopping_ || !queue_.empty();
            });
            if (stopping_ && queue_.empty()) return;
            // Single-job fast path when queue is shallow (low latency).
            // Batch path when backlog >= workers count (high throughput).
            const std::size_t steal = queue_.size() >= worker_count_ ? 8u : 1u;
            while (!queue_.empty() && batch.size() < steal) {
                batch.push_back(std::move(queue_.front().first));
                queue_.pop();
            }
        }
        for (auto& fn : batch) {
            try { fn(); } catch (...) {
                failed_.fetch_add(1, std::memory_order_relaxed);
            }
            completed_.fetch_add(1, std::memory_order_relaxed);
            auto prev = inflight_.fetch_sub(1, std::memory_order_acq_rel);
            if (prev == 1) {
                std::lock_guard lock{mux_};
                cv_all_.notify_all();
            }
        }
        batch.clear();
    }
}

} // namespace engine
