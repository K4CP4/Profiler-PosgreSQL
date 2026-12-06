#include "experiment/runner.hpp"

#include <chrono>
#include <csignal>
#include <format>
#include <sys/resource.h>
#include <thread>

#include <pqxx/pqxx>

#include "experiment/environment.hpp"
#include "experiment/summary.hpp"
#include "monitor/sampler.hpp"
#include "util/log.hpp"
#include "workload/dataset_loader.hpp"
#include "workload/operations.hpp"
#include "workload/runner.hpp"

namespace profiler
{

namespace
{

using Clock = std::chrono::steady_clock;

std::atomic<bool> g_cancelled{false};

Clock::time_point to_time_point(std::int64_t steady_ns)
{
    return Clock::time_point{std::chrono::nanoseconds{steady_ns}};
}

struct RusageSnapshot
{
    double user_s = 0;
    double system_s = 0;
    std::int64_t max_rss_kb = 0;
};

RusageSnapshot capture_rusage()
{
    rusage usage{};
    getrusage(RUSAGE_SELF, &usage);
    const auto seconds = [](const timeval& tv)
    { return static_cast<double>(tv.tv_sec) + static_cast<double>(tv.tv_usec) * 1e-6; };
    return {seconds(usage.ru_utime), seconds(usage.ru_stime), usage.ru_maxrss};
}

std::string utc_now()
{
    return std::format("{:%Y-%m-%dT%H:%M:%SZ}",
                       std::chrono::floor<std::chrono::seconds>(std::chrono::system_clock::now()));
}

constexpr std::chrono::nanoseconds seconds_ns(int seconds)
{
    return std::chrono::seconds(seconds);
}

const char* phase_name(std::int64_t now_ns, const PhaseBounds& phases)
{
    if (now_ns < phases.warmup_end_ns)
    {
        return "warm-up";
    }
    return now_ns < phases.measure_end_ns ? "pomiar" : "cool-down";
}

// Czeka do `end_ns`, co 200 ms przekazując odbiornikowi stan na żywo, a co kilka sekund logując
// przepustowość. Rzuca RunCancelled po przerwaniu.
void wait_for_run(const PhaseBounds& phases, const WorkloadRunner& workload,
                  const ResourceSampler* resources, RunObserver* observer)
{
    constexpr auto kLogEvery = std::chrono::seconds(5);
    constexpr auto kTick = std::chrono::milliseconds(200);
    std::uint64_t last_ops = 0;
    std::int64_t last_ns = phases.release_ns;
    double rate = 0;
    auto next_log = to_time_point(phases.release_ns) + kLogEvery;
    auto next_tick = Clock::now();

    while (steady_now_ns() < phases.end_ns)
    {
        if (ExperimentRunner::cancelled())
        {
            throw RunCancelled();
        }
        std::this_thread::sleep_until(
            std::min({to_time_point(phases.end_ns), next_log, next_tick, Clock::now() + kTick}));

        const std::int64_t now = steady_now_ns();
        if (Clock::now() >= next_tick)
        {
            next_tick += kTick;
            const std::uint64_t ops = workload.completed_operations();
            // Przepustowość z okna ok. sekundy, żeby wartość nie skakała co 200 ms.
            if (now - last_ns >= 1'000'000'000)
            {
                rate =
                    static_cast<double>(ops - last_ops) * 1e9 / static_cast<double>(now - last_ns);
                last_ops = ops;
                last_ns = now;
            }
            if (observer != nullptr)
            {
                LiveStats live;
                live.phase = phase_name(now, phases);
                live.elapsed_s = static_cast<double>(now - phases.release_ns) / 1e9;
                live.total_s = static_cast<double>(phases.end_ns - phases.release_ns) / 1e9;
                live.ops_per_s = rate;
                live.operations = ops;
                live.failed = workload.failed_operations();
                if (resources != nullptr)
                {
                    if (const auto latest = resources->latest_two())
                    {
                        const auto& [a, b] = *latest;
                        const double dt =
                            static_cast<double>(b.docker_read_unix_ns - a.docker_read_unix_ns) /
                            1e9;
                        if (dt > 0)
                        {
                            constexpr double kMb = 1024.0 * 1024.0;
                            live.cpu_cores =
                                static_cast<double>(b.cpu_total_ns - a.cpu_total_ns) / 1e9 / dt;
                            live.io_read_mb_s =
                                static_cast<double>(b.blkio_read_bytes - a.blkio_read_bytes) / kMb /
                                dt;
                            live.io_write_mb_s =
                                static_cast<double>(b.blkio_write_bytes - a.blkio_write_bytes) /
                                kMb / dt;
                        }
                        live.memory_mb = static_cast<double>(b.memory_usage_bytes -
                                                             b.memory_inactive_file_bytes) /
                                         (1024.0 * 1024.0);
                    }
                }
                observer->on_live(live);
            }
        }
        if (Clock::now() >= next_log)
        {
            log::info("  [{}] {:>3.0f}/{:.0f} s  {:.0f} op/s", phase_name(now, phases),
                      static_cast<double>(now - phases.release_ns) / 1e9,
                      static_cast<double>(phases.end_ns - phases.release_ns) / 1e9, rate);
            next_log += kLogEvery;
        }
    }
}

LatencySummary summarize_window(const WorkloadRunner& workload, const PhaseBounds& phases,
                                std::uint64_t& failed)
{
    std::vector<double> latencies;
    failed = 0;
    for (int thread = 0; thread < workload.threads(); ++thread)
    {
        const RecordBuffer& records = workload.records(thread);
        for (std::size_t i = 0; i < records.size(); ++i)
        {
            const Record& r = records[i];
            if (r.start_ns < phases.warmup_end_ns || r.start_ns >= phases.measure_end_ns)
            {
                continue;
            }
            if (r.outcome == Outcome::Ok)
            {
                latencies.push_back(static_cast<double>(r.latency_ns) / 1e6);
            }
            else
            {
                ++failed;
            }
        }
    }
    return summarize_latencies(latencies);
}

} // namespace

ExperimentRunner::ExperimentRunner(RunnerOptions options)
    : options_(std::move(options)), conninfo_(resolve_conninfo(options_.config.database)),
      docker_(std::make_unique<DockerClient>(options_.config.docker))
{
    if (!options_.catalog)
    {
        throw std::logic_error("RunnerOptions::catalog jest wymagane");
    }
    def_ = options_.catalog->find(options_.config.dataset.database);
    if (def_ == nullptr)
    {
        throw std::runtime_error("Nieznana baza '" + options_.config.dataset.database +
                                 "' (katalog bazy/ nie zawiera poprawnej definicji)");
    }
    db_conninfo_ = conninfo_for_database(conninfo_, def_->database_name());
}

ExperimentRunner::~ExperimentRunner() = default;

void ExperimentRunner::request_cancel() noexcept
{
    g_cancelled.store(true);
}

bool ExperimentRunner::cancelled() noexcept
{
    return g_cancelled.load();
}

void ExperimentRunner::reset_cancel() noexcept
{
    g_cancelled.store(false);
}

void ExperimentRunner::notify_stage(RunStage stage, const std::string& detail) const
{
    if (options_.observer != nullptr)
    {
        options_.observer->on_stage(stage, detail);
    }
}

void ExperimentRunner::prepare_environment(const RunParameters& parameters)
{
    if (loaded_variant_ != parameters.schema_variant)
    {
        const dataset::DatasetSpec spec{options_.config.dataset.scale,
                                        options_.config.experiment.seed};

        // Pozostałe warianty tej bazy są usuwane, aby nie zajmowały pamięci podręcznej i nie były
        // porządkowane przez autovacuum w trakcie pomiarów. Inne badane bazy leżą w osobnych bazach
        // PostgreSQL i nie są ruszane.
        dataset::ensure_database(conninfo_, *def_);
        {
            pqxx::connection connection{db_conninfo_};
            pqxx::nontransaction tx{connection};
            for (const auto other : {SchemaVariant::Nf3, SchemaVariant::Nf2, SchemaVariant::Nf1})
            {
                if (other != parameters.schema_variant)
                {
                    tx.exec("DROP SCHEMA IF EXISTS " + connection.quote_name(to_string(other)) +
                            " CASCADE")
                        .no_rows();
                }
            }
        }

        notify_stage(RunStage::PreparingData, std::string(to_string(parameters.schema_variant)));
        if (options_.reuse_data &&
            dataset::loaded_spec(conninfo_, *def_, parameters.schema_variant) == spec)
        {
            log::info("Używam istniejących danych wariantu '{}' (skala {}, ziarno {})",
                      to_string(parameters.schema_variant), spec.scale, spec.seed);
        }
        else
        {
            dataset::LoadOptions load;
            load.conninfo = conninfo_;
            load.def = def_;
            load.variant = parameters.schema_variant;
            load.spec = spec;
            dataset::load_dataset(load);
        }
        loaded_variant_ = parameters.schema_variant;
    }

    const std::pair<double, int> limits{parameters.cpu_limit, parameters.memory_limit_mb};
    if (applied_limits_ != limits)
    {
        notify_stage(RunStage::SettingLimits,
                     std::format("{:g} CPU, {} MB RAM", limits.first, limits.second));
        log::info("Limity kontenera: {:g} CPU, {} MB RAM", limits.first, limits.second);
        docker_->update_limits(limits.first,
                               static_cast<std::int64_t>(limits.second) * 1024 * 1024);
        const ContainerInfo info = docker_->inspect();
        if (!info.running ||
            info.memory_bytes != static_cast<std::int64_t>(limits.second) * 1024 * 1024)
        {
            throw std::runtime_error("Nie udało się ustawić limitów kontenera");
        }
        applied_limits_ = limits;
    }

    // Stan wyjściowy: usunięte zamówienia z poprzedniego przebiegu, odświeżone statystyki,
    // zapisane brudne strony (CHECKPOINT), żeby ich zapis nie trafił do okna pomiarowego.
    notify_stage(RunStage::Settling, "");
    cleanup_generated(db_conninfo_, *def_, parameters.schema_variant);
    {
        pqxx::connection connection{db_conninfo_};
        pqxx::nontransaction tx{connection};
        tx.exec("CHECKPOINT").no_rows();
    }
    std::this_thread::sleep_for(std::chrono::seconds(options_.settle_seconds));
}

RunReport ExperimentRunner::run_one(const RunParameters& parameters)
{
    const Config& config = options_.config;
    const ExperimentSettings& experiment = config.experiment;

    prepare_environment(parameters);

    const auto started_at = std::chrono::system_clock::now();
    RunMetadata meta;
    meta.run_id = make_run_id(parameters, started_at);
    meta.experiment = experiment.name;
    meta.parameters = parameters;
    meta.dataset = {config.dataset.scale, experiment.seed};
    meta.database = {def_->id, def_->title};
    for (const Operation& op : def_->operations)
    {
        meta.operation_names.push_back(op.name);
    }
    meta.started_at_utc = utc_now();
    meta.monitoring_interval_ms = config.monitoring.interval_ms;
    meta.environment = collect_environment();
    meta.config = to_json(config);
    meta.container = docker_->inspect();
    meta.docker_version = docker_->server_version();
    {
        pqxx::connection connection{conninfo_};
        pqxx::nontransaction tx{connection};
        meta.postgres_version = tx.query_value<std::string>("SELECT version()");
    }

    log::info("Przebieg {}", meta.run_id);

    const auto interval = std::chrono::milliseconds(config.monitoring.interval_ms);
    ResourceSampler resources(config.docker, interval);
    const bool sample_resources = config.monitoring.enabled;

    WorkloadSettings workload_settings;
    workload_settings.conninfo = db_conninfo_;
    workload_settings.def = def_;
    workload_settings.variant = parameters.schema_variant;
    workload_settings.scenario = parameters.scenario;
    workload_settings.threads = parameters.threads;
    workload_settings.scale = config.dataset.scale;
    workload_settings.seed = experiment.seed + static_cast<std::uint64_t>(parameters.repetition);
    WorkloadRunner workload(workload_settings);

    // Najpierw połączenia i próbkowanie, potem jednoczesny start obciążenia: okres przed
    // release_ns daje próbki zasobów w stanie spoczynku.
    notify_stage(RunStage::Connecting, std::to_string(parameters.threads) + " wątków");
    workload.start();
    if (sample_resources)
    {
        resources.start();
    }

    const RusageSnapshot usage_before = capture_rusage();
    meta.anchor = ClockAnchor::capture();
    workload.release();
    meta.phases.release_ns = workload.released_at_ns();
    meta.phases.warmup_end_ns =
        meta.phases.release_ns + seconds_ns(experiment.warmup_seconds).count();
    meta.phases.measure_end_ns =
        meta.phases.warmup_end_ns + seconds_ns(experiment.duration_seconds).count();
    meta.phases.end_ns =
        meta.phases.measure_end_ns + seconds_ns(experiment.cooldown_seconds).count();

    notify_stage(RunStage::Running, "");
    try
    {
        wait_for_run(meta.phases, workload, sample_resources ? &resources : nullptr,
                     options_.observer);
    }
    catch (const RunCancelled&)
    {
        workload.stop();
        throw;
    }

    workload.stop();
    resources.stop();
    const RusageSnapshot usage_after = capture_rusage();
    meta.finished_at_utc = utc_now();
    meta.profiler_usage = {
        .wall_seconds = static_cast<double>(steady_now_ns() - meta.phases.release_ns) / 1e9,
        .process_user_cpu_s = usage_after.user_s - usage_before.user_s,
        .process_system_cpu_s = usage_after.system_s - usage_before.system_s,
        .workload_threads_cpu_s = workload.worker_cpu_seconds(),
        .docker_sampler_cpu_s = resources.cpu_seconds(),
        .max_rss_kb = usage_after.max_rss_kb,
    };
    meta.docker_errors = resources.errors();
    meta.docker_overruns = resources.overruns();

    std::uint64_t failed = 0;
    const LatencySummary window = summarize_window(workload, meta.phases, failed);
    log::info(
        "  okno pomiarowe: {} op ({:.0f} op/s), błędy: {}, opóźnienie ms: śr {:.2f}, p50 {:.2f}, "
        "p95 {:.2f}, p99 {:.2f}",
        window.count, static_cast<double>(window.count) / experiment.duration_seconds, failed,
        window.mean_ms, window.p50_ms, window.p95_ms, window.p99_ms);

    notify_stage(RunStage::Saving, "");
    const RunData data{meta, workload, resources.samples()};
    const WrittenRun written = write_run(config.output.raw_dir, data, options_.compress);
    log::info("  zapisano {} operacji w {}", written.operations, written.directory.string());

    RunReport report;
    report.directory = written.directory;
    report.operations = written.operations;
    report.window = window;
    report.window_failed = failed;
    report.throughput_ops = static_cast<double>(window.count) / experiment.duration_seconds;
    return report;
}

CampaignSummary ExperimentRunner::run_all(const std::vector<RunParameters>& runs)
{
    CampaignSummary summary;
    int consecutive_failures = 0;
    RunObserver* observer = options_.observer;
    run_total_ = runs.size();
    if (observer != nullptr)
    {
        observer->on_campaign_start(runs);
    }

    for (std::size_t i = 0; i < runs.size() && !cancelled(); ++i)
    {
        const RunParameters& parameters = runs[i];
        run_index_ = i;
        if (options_.resume && run_exists(options_.config.output.raw_dir, parameters))
        {
            ++summary.skipped;
            log::info("[{}/{}] pominięto (wyniki już istnieją): {}", i + 1, runs.size(),
                      make_run_key(parameters));
            if (observer != nullptr)
            {
                observer->on_run_skipped(i, parameters);
            }
            continue;
        }

        log::info("[{}/{}] {}", i + 1, runs.size(), make_run_key(parameters));
        if (observer != nullptr)
        {
            observer->on_run_start(i, runs.size(), parameters);
        }
        try
        {
            const RunReport report = run_one(parameters);
            ++summary.completed;
            consecutive_failures = 0;
            if (observer != nullptr)
            {
                observer->on_run_finished(i, parameters, report);
            }
        }
        catch (const RunCancelled&)
        {
            log::warning("Przerwano; wyniki bieżącego przebiegu nie zostały zapisane");
            break;
        }
        catch (const std::exception& error)
        {
            ++summary.failed;
            log::error("Przebieg nieudany: {}", error.what());
            if (observer != nullptr)
            {
                observer->on_run_failed(i, parameters, error.what());
            }
            if (++consecutive_failures >= 3)
            {
                log::error("Trzy błędy z rzędu - przerywam kampanię");
                break;
            }
        }
    }
    summary.cancelled = cancelled();
    if (observer != nullptr)
    {
        observer->on_campaign_end(summary);
    }
    return summary;
}

} // namespace profiler
