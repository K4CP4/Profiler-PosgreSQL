#include "workload/runner.hpp"

#include <atomic>
#include <latch>
#include <mutex>
#include <set>
#include <stdexcept>
#include <thread>
#include <vector>

#include "util/log.hpp"
#include "workload/operations.hpp"

namespace profiler
{

struct WorkloadRunner::Impl
{
    // Licznik na osobnej linii cache, by wątki nie współdzieliły jej przy inkrementacji.
    struct alignas(64) Worker
    {
        RecordBuffer records;
        std::atomic<std::uint64_t> completed{0};
        std::atomic<std::uint64_t> failed{0};
        std::map<Outcome, std::string> first_errors; // tylko ścieżka błędu
        double cpu_seconds = 0;
    };

    explicit Impl(WorkloadSettings s)
        : settings(std::move(s)), mix(OperationMix::for_scenario(*settings.def, settings.scenario)),
          workers(static_cast<std::size_t>(settings.threads)), ready(settings.threads)
    {
    }

    void worker_main(int index)
    {
        Worker& worker = workers[static_cast<std::size_t>(index)];
        std::unique_ptr<Session> session;
        std::unique_ptr<OperationExecutor> executor;

        try
        {
            SessionOptions options;
            options.conninfo = settings.conninfo;
            options.schema = std::string(to_string(settings.variant));
            options.application_name = "profiler_w" + std::to_string(index);
            options.statement_timeout = settings.statement_timeout;
            session = std::make_unique<Session>(std::move(options));
            const auto& all = settings.def->queries[static_cast<std::size_t>(settings.variant)];
            for (const std::string& name : used_queries)
            {
                session->prepare(name, all.at(name));
            }
            executor = std::make_unique<OperationExecutor>(*session, *settings.def, settings.variant,
                                                           settings.scale, index, settings.seed);
        }
        catch (const std::exception& error)
        {
            const std::lock_guard lock(error_mutex);
            if (startup_error.empty())
            {
                startup_error = "wątek " + std::to_string(index) + ": " + error.what();
            }
        }
        ready.count_down();

        released.wait(false);
        if (!executor)
        {
            return;
        }

        const double cpu_before = thread_cpu_seconds();
        while (!stopping.load(std::memory_order_relaxed))
        {
            const std::size_t operation = mix.pick(executor->rng());
            const Measurement m = executor->execute(operation);
            worker.records.push({m.start_ns, m.latency_ns, m.rows, m.outcome,
                                 static_cast<std::uint8_t>(operation), static_cast<std::uint16_t>(index)});
            worker.completed.fetch_add(1, std::memory_order_relaxed);

            if (m.outcome != Outcome::Ok)
            {
                worker.failed.fetch_add(1, std::memory_order_relaxed);
                worker.first_errors.try_emplace(m.outcome, session->last_error());
            }

            if (m.outcome == Outcome::ConnectionLost)
            {
                std::this_thread::sleep_for(std::chrono::milliseconds(100));
            }
        }
        worker.cpu_seconds = thread_cpu_seconds() - cpu_before;
    }

    WorkloadSettings settings;
    OperationMix mix;
    std::set<std::string> used_queries;
    std::vector<Worker> workers;
    std::vector<std::jthread> threads;
    std::latch ready;
    std::atomic<bool> released{false};
    std::atomic<bool> stopping{false};
    std::int64_t released_at = 0;
    std::mutex error_mutex;
    std::string startup_error;
    bool started = false;
};

WorkloadRunner::WorkloadRunner(WorkloadSettings settings)
{
    if (settings.threads < 1)
    {
        throw std::invalid_argument("Liczba wątków musi być dodatnia");
    }
    impl_ = std::make_unique<Impl>(std::move(settings));
}

WorkloadRunner::~WorkloadRunner()
{
    stop();
}

void WorkloadRunner::start()
{
    if (impl_->started)
    {
        throw std::logic_error("WorkloadRunner::start wywołane dwukrotnie");
    }
    impl_->started = true;

    impl_->used_queries =
        impl_->settings.def->queries_used(impl_->settings.variant, impl_->settings.scenario);

    impl_->threads.reserve(static_cast<std::size_t>(impl_->settings.threads));
    for (int i = 0; i < impl_->settings.threads; ++i)
    {
        impl_->threads.emplace_back([this, i] { impl_->worker_main(i); });
    }

    impl_->ready.wait();
    if (!impl_->startup_error.empty())
    {
        const std::string message = impl_->startup_error;
        stop();
        throw std::runtime_error("Nie udało się uruchomić generatora obciążenia: " + message);
    }
}

void WorkloadRunner::release()
{
    impl_->released_at = steady_now_ns();
    impl_->released.store(true);
    impl_->released.notify_all();
}

void WorkloadRunner::stop()
{
    if (!impl_)
    {
        return;
    }
    impl_->stopping.store(true);
    impl_->released.store(true);
    impl_->released.notify_all();
    impl_->threads.clear(); // jthread dołącza się w destruktorze
}

std::int64_t WorkloadRunner::released_at_ns() const noexcept
{
    return impl_->released_at;
}

std::uint64_t WorkloadRunner::completed_operations() const noexcept
{
    std::uint64_t total = 0;
    for (const auto& worker : impl_->workers)
    {
        total += worker.completed.load(std::memory_order_relaxed);
    }
    return total;
}

std::uint64_t WorkloadRunner::failed_operations() const noexcept
{
    std::uint64_t total = 0;
    for (const auto& worker : impl_->workers)
    {
        total += worker.failed.load(std::memory_order_relaxed);
    }
    return total;
}

int WorkloadRunner::threads() const noexcept
{
    return impl_->settings.threads;
}

const RecordBuffer& WorkloadRunner::records(int thread) const
{
    return impl_->workers.at(static_cast<std::size_t>(thread)).records;
}

double WorkloadRunner::worker_cpu_seconds() const
{
    double total = 0;
    for (const auto& worker : impl_->workers)
    {
        total += worker.cpu_seconds;
    }
    return total;
}

std::map<Outcome, std::string> WorkloadRunner::first_errors() const
{
    std::map<Outcome, std::string> merged;
    for (const auto& worker : impl_->workers)
    {
        for (const auto& [outcome, message] : worker.first_errors)
        {
            merged.try_emplace(outcome, message);
        }
    }
    return merged;
}

} // namespace profiler
