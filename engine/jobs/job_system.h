#pragma once

#include <condition_variable>
#include <cstddef>
#include <functional>
#include <mutex>
#include <queue>
#include <thread>
#include <vector>

namespace metroplex::jobs {

class JobSystem {
public:
    explicit JobSystem(std::size_t worker_count = 0);
    ~JobSystem();

    JobSystem(const JobSystem&) = delete;
    JobSystem& operator=(const JobSystem&) = delete;

    void submit(std::function<void()> job);
    void submit_many(std::vector<std::function<void()>> jobs);
    // Global owner-side barrier. Calling it from one of this pool's jobs is a
    // logic error rather than an unbounded self-wait.
    void wait_idle();
    [[nodiscard]] std::size_t worker_count() const noexcept { return workers_.size(); }

private:
    void worker_loop();

    std::vector<std::thread> workers_;
    std::queue<std::function<void()>> queue_;
    mutable std::mutex mutex_;
    std::condition_variable work_available_;
    std::condition_variable idle_;
    std::size_t active_jobs_ = 0;
    bool stopping_ = false;
};

} // namespace metroplex::jobs
