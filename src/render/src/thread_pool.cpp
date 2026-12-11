// SPDX-License-Identifier: AGPL-3.0-only
#include "thread_pool.hpp"

namespace fos::render {

ThreadPool::ThreadPool(int threads) {
    const int extra = std::max(0, threads - 1);
    workers_.reserve(static_cast<std::size_t>(extra));
    for (int i = 0; i < extra; ++i) workers_.emplace_back([this] { workerLoop(); });
}

ThreadPool::~ThreadPool() {
    {
        std::lock_guard lock(mutex_);
        quit_ = true;
    }
    wake_.notify_all();
    for (auto& t : workers_) t.join();
}

void ThreadPool::drain(const std::function<void(int)>& fn, int count) {
    for (;;) {
        const int i = next_.fetch_add(1);
        if (i >= count) return;
        fn(i);
    }
}

void ThreadPool::workerLoop() {
    std::uint64_t seen = 0;
    for (;;) {
        const std::function<void(int)>* job = nullptr;
        int count = 0;
        {
            std::unique_lock lock(mutex_);
            // Only a posted job: once parallelFor() has returned (job_ reset) a late wake-up waits
            // for the next generation instead of joining a finished one.
            wake_.wait(lock, [&] { return quit_ || (job_ != nullptr && generation_ != seen); });
            if (quit_) return;
            seen = generation_;
            job = job_;
            count = count_;
            ++busy_;
        }
        drain(*job, count);
        {
            std::lock_guard lock(mutex_);
            --busy_;
        }
        done_.notify_all();
    }
}

void ThreadPool::parallelFor(int count, const std::function<void(int)>& fn) {
    if (count <= 0) return;
    {
        std::lock_guard lock(mutex_);
        job_ = &fn;
        count_ = count;
        next_.store(0);
        ++generation_;
    }
    wake_.notify_all();
    drain(fn, count);
    std::unique_lock lock(mutex_);
    // Every index is taken once next_ >= count_; wait for the workers still finishing theirs.
    done_.wait(lock, [&] { return busy_ == 0 && next_.load() >= count_; });
    job_ = nullptr;
}

} // namespace fos::render
