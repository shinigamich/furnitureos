// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include <atomic>
#include <condition_variable>
#include <functional>
#include <mutex>
#include <thread>
#include <vector>

namespace fos::render {

/// Fixed set of worker threads executing one parallelFor() at a time. The calling thread
/// participates; parallelFor() returns when every index has been processed. Owned by one
/// Renderer; not shared.
class ThreadPool {
public:
    explicit ThreadPool(int threads);
    ~ThreadPool();
    ThreadPool(const ThreadPool&) = delete;
    ThreadPool& operator=(const ThreadPool&) = delete;

    /// Calls fn(i) for i in [0, count) on all threads; indices are taken in increasing order.
    void parallelFor(int count, const std::function<void(int)>& fn);
    int size() const noexcept { return static_cast<int>(workers_.size()) + 1; }

private:
    void workerLoop();
    void drain();

    std::vector<std::thread> workers_;
    std::mutex mutex_;
    std::condition_variable wake_, done_;
    const std::function<void(int)>* job_ = nullptr;
    int count_ = 0;
    std::atomic<int> next_{0};
    int busy_ = 0;
    std::uint64_t generation_ = 0;
    bool quit_ = false;
};

} // namespace fos::render
