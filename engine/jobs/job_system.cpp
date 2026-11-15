#include "engine/jobs/job_system.h"

#include <algorithm>
#include <exception>
#include <cstdio>
#include <cstdlib>
#include <stdexcept>

namespace metroplex::jobs {
namespace {

thread_local const JobSystem* executing_pool = nullptr;

bool shutdown_diagnostic_enabled() noexcept {
#ifdef _WIN32
    char* value = nullptr;
    std::size_t length = 0;
    const auto result = _dupenv_s(&value, &length, "METROPLEX_DIAGNOSTIC_SHUTDOWN");
    const bool enabled = result == 0 && value && length == 2 && value[0] == '1';
    std::free(value);
    return enabled;
#else
    const char* value = std::getenv("METROPLEX_DIAGNOSTIC_SHUTDOWN");
    return value && value[0] == '1' && value[1] == '\0';
#endif
}

} // namespace

JobSystem::JobSystem(std::size_t worker_count)
    : diagnostic_shutdown_(shutdown_diagnostic_enabled()) {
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
    std::size_t active = 0;
    std::size_t queued = 0;
    std::string last_job;
    {
        std::scoped_lock lock(mutex_);
        stopping_ = true;
        if (diagnostic_shutdown_) {
            active = active_jobs_;
            queued = queue_.size();
            try { last_job = last_submitted_job_; } catch (...) {}
        }
    }
    if (diagnostic_shutdown_) {
        std::fprintf(stderr, "Shutdown probe: JobSystem pool=%p last_job=%s workers=%zu active=%zu queued=%zu\n",
            static_cast<void*>(this), last_job.c_str(), workers_.size(), active, queued);
        std::fflush(stderr);
    }
    work_available_.notify_all();
    for (auto& worker : workers_) {
        if (worker.joinable()) {
            worker.join();
        }
    }
    if (diagnostic_shutdown_) {
        std::fprintf(stderr, "Shutdown probe: JobSystem pool=%p joins complete\n", static_cast<void*>(this));
        std::fflush(stderr);
    }
}

void JobSystem::submit(std::function<void()> job) {
    submit_named("unnamed job", std::move(job));
}

void JobSystem::submit_named(std::string name, std::function<void()> job) {
    if (!job) throw std::invalid_argument("cannot submit an empty job");
    if (name.empty()) name = "unnamed job";
    {
        std::scoped_lock lock(mutex_);
        if (stopping_) {
            throw std::runtime_error("cannot submit work after JobSystem shutdown");
        }
        queue_.push(QueuedJob{next_sequence_++, std::move(name), std::move(job)});
        if (diagnostic_shutdown_) {
            try { last_submitted_job_ = queue_.back().name; } catch (...) {}
        }
    }
    work_available_.notify_one();
}

void JobSystem::submit_many(std::vector<std::function<void()>> jobs) {
    if (jobs.empty()) return;
    if (std::any_of(jobs.begin(), jobs.end(), [](const auto& job) { return !job; }))
        throw std::invalid_argument("cannot submit an empty job");
    {
        std::scoped_lock lock(mutex_);
        if (stopping_) {
            throw std::runtime_error("cannot submit work after JobSystem shutdown");
        }
        for (auto& job : jobs) {
            queue_.push(QueuedJob{next_sequence_++, "batch job", std::move(job)});
            if (diagnostic_shutdown_) {
                try { last_submitted_job_ = queue_.back().name; } catch (...) {}
            }
        }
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
    if (!failures_.empty()) {
        auto failure = std::move(failures_.front());
        failures_.erase(failures_.begin());
        lock.unlock();
        throw std::runtime_error("background job '" + failure.name + "' failed: " +
            failure.message);
    }
}

std::vector<JobFailure> JobSystem::take_failures() {
    std::scoped_lock lock(mutex_);
    auto failures = std::move(failures_);
    failures_.clear();
    return failures;
}

void JobSystem::worker_loop() {
    while (true) {
        QueuedJob job;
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
            job.function();
        } catch (const std::exception& error) {
            std::scoped_lock lock(mutex_);
            failures_.push_back(JobFailure{job.sequence, std::move(job.name), error.what()});
        } catch (...) {
            std::scoped_lock lock(mutex_);
            failures_.push_back(JobFailure{job.sequence, std::move(job.name),
                "non-standard exception"});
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
