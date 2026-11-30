// bench_daemon.cpp -- p50/p99 latency + throughput for the MPSC ring (C++20)
#include "../../../engine/mpsc_ring.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdio>
#include <memory>
#include <thread>
#include <vector>

using namespace daemon;
using Clock = std::chrono::steady_clock;

static double percentile(std::vector<double>& v, double q) {
    if (v.empty()) return 0.0;
    std::sort(v.begin(), v.end());
    auto idx = static_cast<std::size_t>(q * static_cast<double>(v.size() - 1));
    return v[idx];
}

// Each item carries the enqueue timestamp so the consumer measures true
// enqueue-to-dequeue latency without shared atomics.
struct Item {
    Clock::time_point enqueued;
    int               value;
};

static void bench_scenario(const char* label, int producers, int per_prod) {
    auto ring_ptr = std::make_unique<MpscRing<Item, 65536>>();
    auto& ring = *ring_ptr;
    const int total = producers * per_prod;

    std::vector<double> latencies_ns;
    latencies_ns.reserve(static_cast<std::size_t>(total));

    std::atomic<bool> stop_consumer{false};
    [[maybe_unused]] std::atomic<int> consumed{0};

    // Consumer thread: spin-dequeue, record latency.
    std::thread consumer([&] {
        int n = 0;
        while (n < total) {
            auto item = ring.dequeue();
            if (item) {
                auto now = Clock::now();
                double ns = std::chrono::duration<double, std::nano>(
                                now - item->enqueued).count();
                latencies_ns.push_back(ns);
                ++n;
                consumed.fetch_add(1, std::memory_order_relaxed);
            }
        }
    });

    // Producers: timestamp then enqueue.
    std::vector<std::thread> prod_threads;
    prod_threads.reserve(static_cast<std::size_t>(producers));

    auto wall_start = Clock::now();
    for (int p = 0; p < producers; ++p) {
        prod_threads.emplace_back([&, p] {
            for (int i = 0; i < per_prod; ++i) {
                Item it{Clock::now(), p * per_prod + i};
                while (!ring.enqueue(it)) {}
            }
        });
    }
    for (auto& t : prod_threads) t.join();

    // Consumer self-terminates once it has seen `total` items.
    consumer.join();
    auto wall_end = Clock::now();

    double elapsed_s = std::chrono::duration<double>(wall_end - wall_start).count();
    double throughput = static_cast<double>(total) / elapsed_s;
    double p50 = percentile(latencies_ns, 0.50);
    double p99 = percentile(latencies_ns, 0.99);

    std::printf("%-30s  throughput %9.0f items/s  p50 %6.0f ns  p99 %7.0f ns\n",
                label, throughput, p50, p99);
}

int main() {
    std::printf("MPSC ring latency + throughput (capacity=65536)\n");
    std::printf("%-30s  %-26s  %-12s  %-12s\n",
                "Scenario", "Throughput", "p50", "p99");
    std::printf("%s\n", std::string(80, '-').c_str());

    bench_scenario("1P × 100k",   1, 100'000);
    bench_scenario("2P × 50k",    2,  50'000);
    bench_scenario("4P × 25k",    4,  25'000);
    bench_scenario("8P × 12.5k",  8,  12'500);
    bench_scenario("16P × 6.25k", 16,  6'250);
    return 0;
}
