#include "engine/jobs/job_system.h"

#include <algorithm>
#include <stdexcept>

namespace metroplex::jobs {
namespace {

thread_local const JobSystem* executing_pool = nullptr;

} // namespace

JobSystem::JobSystem(std::size_t worker_count) {
    if (worker_count == 0) {
        const auto hardware = std::thread::hardware_concurrency();
        worker_count = hardware > 1 ? static_cast<std::size_t>(hardware - 1) : 1;
    }
    workers_.reserve(worker_count);
    for (std::size_t i = 0; i < worker_count; ++i) {
        workers_.emplace_back(&JobSystem::worker_loop, this);
    }
}

JobSystem::~JobSystem() {
    {
        std::scoped_lock lock(mutex_);
        stopping_ = true;
    }
    work_available_.notify_all();
    for (auto& worker : workers_) {
        if (worker.joinable()) {
            worker.join();
        }
    }
}

void JobSystem::submit(std::function<void()> job) {
    {
        std::scoped_lock lock(mutex_);
        if (stopping_) {
            throw std::runtime_error("cannot submit work after JobSystem shutdown");
        }
        queue_.push(std::move(job));
    }
    work_available_.notify_one();
}

void JobSystem::submit_many(std::vector<std::function<void()>> jobs) {
    if (jobs.empty()) return;
    {
        std::scoped_lock lock(mutex_);
        if (stopping_) {
            throw std::runtime_error("cannot submit work after JobSystem shutdown");
        }
        for (auto& job : jobs) queue_.push(std::move(job));
    }
    work_available_.notify_all();
}

void JobSystem::wait_idle() {
    if (executing_pool == this) {
        throw std::logic_error(
            "a JobSystem worker cannot wait for its own pool to become idle");
    }
    std::unique_lock lock(mutex_);
    idle_.wait(lock, [this] { return queue_.empty() && active_jobs_ == 0; });
}

void JobSystem::worker_loop() {
    while (true) {
        std::function<void()> job;
        {
            std::unique_lock lock(mutex_);
            work_available_.wait(lock, [this] { return stopping_ || !queue_.empty(); });
            if (stopping_ && queue_.empty()) {
                return;
            }
            job = std::move(queue_.front());
            queue_.pop();
            ++active_jobs_;
        }

        const auto* previous_pool = executing_pool;
        executing_pool = this;
        try {
            job();
        } catch (...) {
            // Jobs are fire-and-forget at this layer. Callers should capture
            // failure state explicitly when they need to propagate an error.
        }
        executing_pool = previous_pool;

        {
            std::scoped_lock lock(mutex_);
            --active_jobs_;
        }
        idle_.notify_all();
    }
}

} // namespace metroplex::jobs
