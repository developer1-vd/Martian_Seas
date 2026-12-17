#pragma once
// Share work out between the CPU cores: fn(t) runs once for each t in 0..n-1,
// each on its own thread. The browser demo has no threads, so there it runs
// them one after another.
#include <algorithm>
#include <thread>
#include <vector>

inline int workerCount() {
#if defined(__EMSCRIPTEN__)
    return 1;
#else
    return int(std::max(1u, std::min(16u, std::thread::hardware_concurrency())));
#endif
}

template <class F>
void runWorkers(int n, F&& fn) {
    if (n <= 1) {
        fn(0);
        return;
    }
    std::vector<std::thread> pool;
    for (int t = 0; t < n; ++t) pool.emplace_back([&fn, t] { fn(t); });
    for (auto& th : pool) th.join();
}
