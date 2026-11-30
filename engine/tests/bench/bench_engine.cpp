// bench_engine.cpp -- Optimizer pass: latency, throughput, memory
#include "../../job_engine.h"
#include <chrono>
#include <cstdio>
#include <cstring>
#include <vector>

using namespace engine;
using namespace std::chrono_literals;

using Clock = std::chrono::steady_clock;

struct BenchResult {
    const char* name;
    unsigned workers;
    unsigned n_jobs;
    double mean_ms;
    double jobs_per_s;
    double per_job_us;
};

template <typename F>
static double run_once(Engine& e, unsigned n, F make_jobs) {
    auto t0 = Clock::now();
    make_jobs(e, n);
    e.wait_all(60'000ms);
    auto t1 = Clock::now();
    return std::chrono::duration<double, std::milli>(t1 - t0).count();
}

static void bench(const char* name, unsigned workers, unsigned n,
                  std::function<void(Engine&, unsigned)> filler,
                  std::vector<BenchResult>& out) {
    // warmup
    { Engine e{workers}; filler(e, n / 10 + 1); e.wait_all(30'000ms); }
    double total = 0;
    const int reps = 3;
    for (int r = 0; r < reps; ++r) {
        Engine e{workers};
        total += run_once(e, n, filler);
    }
    double mean = total / reps;
    out.push_back({name, workers, n, mean, n / (mean / 1000.0), mean * 1000.0 / n});
}

int main() {
    std::vector<BenchResult> results;

    bench("noop    w=2 n=50k", 2, 50'000,
        [](Engine& e, unsigned n) {
            for (unsigned i = 0; i < n; ++i) e.submit([]{});
        }, results);

    bench("noop    w=8 n=50k", 8, 50'000,
        [](Engine& e, unsigned n) {
            for (unsigned i = 0; i < n; ++i) e.submit([]{});
        }, results);

    bench("alloc1k w=8 n=20k", 8, 20'000,
        [](Engine& e, unsigned n) {
            for (unsigned i = 0; i < n; ++i)
                e.submit([]{
                    volatile char* p = new char[1024];
                    p[0] = 1;
                    delete[] p;
                });
        }, results);

    bench("cpu-heavy w=4 n=2k", 4, 2'000,
        [](Engine& e, unsigned n) {
            for (unsigned i = 0; i < n; ++i)
                e.submit([]{
                    unsigned long long s = 0;
                    for (int j = 0; j < 5'000; ++j) s += j * j;
                    (void)s;
                });
        }, results);

    std::printf("\n%-22s %10s %12s %14s\n", "Scenario", "Mean ms", "jobs/s", "us/job");
    std::printf("---------------------------------------------------------------\n");
    for (auto& r : results)
        std::printf("%-22s %10.1f %12.0f %14.2f\n",
                    r.name, r.mean_ms, r.jobs_per_s, r.per_job_us);
    std::printf("\n");
    return 0;
}
