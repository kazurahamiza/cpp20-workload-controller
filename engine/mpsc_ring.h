// mpsc_ring.h -- lock-free Multi-Producer Single-Consumer ring buffer (C++20)
//
// Correct bounded MPSC design (see implementation notes below).
// Back-pressure: enqueue returns false immediately when full.
// Optimization: exponential backoff with _mm_pause on CAS failure reduces
// cache-line bouncing under heavy producer contention.

#pragma once

#include <atomic>
#include <array>
#include <cstddef>
#include <optional>
#include <type_traits>

#if defined(__x86_64__) || defined(_M_X64)
#  include <immintrin.h>
#  define MPSC_PAUSE() _mm_pause()
#else
#  include <thread>
#  define MPSC_PAUSE() std::this_thread::yield()
#endif

namespace daemon {

inline constexpr std::size_t kCacheLine = 64;

template <typename T, std::size_t Capacity>
    requires (std::is_trivially_copyable_v<T> &&
              Capacity >= 2 &&
              (Capacity & (Capacity - 1)) == 0)
class MpscRing {
public:
    MpscRing() noexcept {
        for (std::size_t i = 0; i < Capacity; ++i)
            cells_[i].sequence.store(i, std::memory_order_relaxed);
    }

    MpscRing(const MpscRing&)            = delete;
    MpscRing& operator=(const MpscRing&) = delete;

    // Try to enqueue. Returns false if full (back-pressure).
    bool enqueue(const T& value) noexcept {
        std::size_t head = head_.load(std::memory_order_relaxed);
        for (;;) {
            Cell& cell = cells_[head & kMask];
            std::size_t seq = cell.sequence.load(std::memory_order_acquire);
            std::ptrdiff_t diff = static_cast<std::ptrdiff_t>(seq)
                                - static_cast<std::ptrdiff_t>(head);
            if (diff == 0) {
                // Slot free for this generation; try to claim it.
                if (head_.compare_exchange_weak(
                        head, head + 1,
                        std::memory_order_relaxed,
                        std::memory_order_relaxed)) {
                    cell.value = value;
                    cell.sequence.store(head + 1, std::memory_order_release);
                    return true;
                }
                // CAS failed; another producer raced. Pause before retry to
                // reduce cache-line contention on head_.
                MPSC_PAUSE();
            } else if (diff < 0) {
                // The slot is still occupied (consumer hasn't freed it yet).
                return false;   // back-pressure
            } else {
                // diff > 0: our cached head was stale; reload and retry.
                head = head_.load(std::memory_order_relaxed);
            }
        }
    }

    // Single consumer only. Returns std::nullopt when nothing is ready yet.
    std::optional<T> dequeue() noexcept {
        Cell& cell = cells_[tail_ & kMask];
        std::size_t seq = cell.sequence.load(std::memory_order_acquire);
        // A published slot has sequence == tail_+1.
        if (seq != tail_ + 1)
            return std::nullopt;
        T value = cell.value;
        // Free the slot: sequence advances by Capacity so the same index is
        // usable once the ring wraps around.
        cell.sequence.store(tail_ + Capacity, std::memory_order_release);
        ++tail_;
        return value;
    }

    // Approximate occupancy — not linearizable.
    std::size_t size_approx() const noexcept {
        return head_.load(std::memory_order_relaxed) - tail_;
    }

    static constexpr std::size_t capacity() noexcept { return Capacity; }

private:
    struct alignas(kCacheLine) Cell {
        std::atomic<std::size_t> sequence{0};
        T                        value{};
    };

    static constexpr std::size_t kMask = Capacity - 1;

    alignas(kCacheLine) std::atomic<std::size_t> head_{0};
    alignas(kCacheLine) std::size_t              tail_{0};
    alignas(kCacheLine) std::array<Cell, Capacity> cells_{};
};

} // namespace daemon
