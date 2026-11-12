#pragma once

#include <condition_variable>
#include <cstddef>
#include <cstdio>
#include <functional>
#include <mutex>
#include <queue>
#include <cstdint>
#include <string>
#include <thread>
#include <vector>

namespace metroplex::jobs {

struct JobFailure {
    std::uint64_t sequence = 0;
    std::string name;
    std::string message;
};

class JobSystem {
public:
    explicit JobSystem(std::size_t worker_count = 0);
    ~JobSystem();

    JobSystem(const JobSystem&) = delete;
    JobSystem& operator=(const JobSystem&) = delete;

    void submit(std::function<void()> job);
    void submit_named(std::string name, std::function<void()> job);
    void submit_many(std::vector<std::function<void()>> jobs);
    // Global owner-side barrier. Calling it from one of this pool's jobs is a
    // logic error rather than an unbounded self-wait.
    void wait_idle();
    // Fire-and-forget owners must poll this so a failed job cannot disappear.
    [[nodiscard]] std::vector<JobFailure> take_failures();
    [[nodiscard]] std::size_t worker_count() const noexcept { return workers_.size(); }

private:
    struct QueuedJob {
        std::uint64_t sequence = 0;
        std::string name;
        std::function<void()> function;
    };
    void worker_loop();

    const bool diagnostic_shutdown_;
    std::string last_submitted_job_;
    std::vector<std::thread> workers_;
    std::queue<QueuedJob> queue_;
    std::vector<JobFailure> failures_;
    mutable std::mutex mutex_;
    std::condition_variable work_available_;
    std::condition_variable idle_;
    std::size_t active_jobs_ = 0;
    std::uint64_t next_sequence_ = 1;
    bool stopping_ = false;
};

} // namespace metroplex::jobs
