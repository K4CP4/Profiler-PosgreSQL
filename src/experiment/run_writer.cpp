#include "experiment/run_writer.hpp"

#include <array>
#include <fstream>

#include "experiment/csv_writer.hpp"

namespace profiler
{

namespace
{

using nlohmann::json;

constexpr std::array<Outcome, 6> kOutcomes{
    Outcome::Ok,      Outcome::SerializationFailure, Outcome::Deadlock,
    Outcome::Timeout, Outcome::ConnectionLost,       Outcome::OtherError};

struct WorkloadSummary
{
    std::uint64_t total = 0;
    std::array<std::uint64_t, kOutcomes.size()> by_outcome{};
};

WorkloadSummary write_queries(const std::filesystem::path& dir, const RunData& data, bool gzip)
{
    CsvWriter csv(dir / "queries", gzip, "thread,operation,start_ns,latency_ns,rows,outcome");
    const std::int64_t release = data.metadata.phases.release_ns;
    WorkloadSummary summary;

    for (int thread = 0; thread < data.workload.threads(); ++thread)
    {
        const RecordBuffer& records = data.workload.records(thread);
        for (std::size_t i = 0; i < records.size(); ++i)
        {
            const Record& r = records[i];
            csv.write("{},{},{},{},{},{}\n", r.thread, data.metadata.operation_names[r.operation], r.start_ns - release,
                      r.latency_ns, r.rows, to_string(r.outcome));
            ++summary.total;
            ++summary.by_outcome[static_cast<std::size_t>(r.outcome)];
        }
    }
    csv.close();
    return summary;
}

void write_resources(const std::filesystem::path& dir, const RunData& data, bool gzip)
{
    CsvWriter csv(dir / "resources", gzip,
                  "request_ns,response_ns,docker_read_unix_ns,cpu_total_ns,memory_usage_bytes,"
                  "memory_inactive_file_bytes,blkio_read_bytes,blkio_write_bytes");
    const std::int64_t release = data.metadata.phases.release_ns;
    for (const ResourceSample& s : data.resources)
    {
        csv.write("{},{},{},{},{},{},{},{}\n", s.request_ns - release, s.response_ns - release,
                  s.docker_read_unix_ns, s.cpu_total_ns, s.memory_usage_bytes,
                  s.memory_inactive_file_bytes, s.blkio_read_bytes, s.blkio_write_bytes);
    }
    csv.close();
}

json build_metadata(const RunData& data, const WorkloadSummary& summary, bool gzip)
{
    const RunMetadata& m = data.metadata;
    const std::string suffix = gzip ? ".csv.gz" : ".csv";

    json by_outcome = json::object();
    for (const Outcome outcome : kOutcomes)
    {
        by_outcome[std::string(to_string(outcome))] =
            summary.by_outcome[static_cast<std::size_t>(outcome)];
    }
    json first_errors = json::object();
    for (const auto& [outcome, message] : data.workload.first_errors())
    {
        first_errors[std::string(to_string(outcome))] = message;
    }

    const auto seconds = [](std::int64_t from, std::int64_t to)
    { return static_cast<double>(to - from) / 1e9; };

    return {
        {"schema_version", 1},
        {"run_id", m.run_id},
        {"experiment", m.experiment},
        {"started_at_utc", m.started_at_utc},
        {"finished_at_utc", m.finished_at_utc},
        {"parameters", to_json(m.parameters)},
        {"dataset",
         {{"database", m.database.id},
          {"database_title", m.database.title},
          {"scale", m.dataset.scale},
          {"seed", m.dataset.seed}}},
        {"time_base",
         "Czasy *_ns w plikach CSV są liczone od release_ns (zegar monotoniczny, nanosekundy)."},
        {"phases",
         {{"release_ns", m.phases.release_ns},
          {"warmup_end_ns", m.phases.warmup_end_ns},
          {"measure_end_ns", m.phases.measure_end_ns},
          {"end_ns", m.phases.end_ns},
          // Te same granice względem release_ns, w jakich wyrażone są pliki CSV.
          {"warmup_end_rel_ns", m.phases.warmup_end_ns - m.phases.release_ns},
          {"measure_end_rel_ns", m.phases.measure_end_ns - m.phases.release_ns},
          {"end_rel_ns", m.phases.end_ns - m.phases.release_ns},
          {"warmup_s", seconds(m.phases.release_ns, m.phases.warmup_end_ns)},
          {"measure_s", seconds(m.phases.warmup_end_ns, m.phases.measure_end_ns)},
          {"cooldown_s", seconds(m.phases.measure_end_ns, m.phases.end_ns)}}},
        {"clock_anchor", {{"steady_ns", m.anchor.steady_ns}, {"unix_ns", m.anchor.unix_ns}}},
        {"monitoring",
         {{"interval_ms", m.monitoring_interval_ms},
          {"docker_samples", data.resources.size()},
          {"docker_errors", m.docker_errors},
          {"docker_overruns", m.docker_overruns}}},
        {"workload",
         {{"threads", data.workload.threads()},
          {"operations_total", summary.total},
          {"by_outcome", by_outcome},
          {"first_errors", first_errors}}},
        {"profiler_usage",
         {{"wall_s", m.profiler_usage.wall_seconds},
          {"process_user_cpu_s", m.profiler_usage.process_user_cpu_s},
          {"process_system_cpu_s", m.profiler_usage.process_system_cpu_s},
          {"workload_threads_cpu_s", m.profiler_usage.workload_threads_cpu_s},
          {"docker_sampler_cpu_s", m.profiler_usage.docker_sampler_cpu_s},
          {"max_rss_kb", m.profiler_usage.max_rss_kb}}},
        {"container",
         {{"id", m.container.id},
          {"cpus", m.container.cpus},
          {"memory_bytes", m.container.memory_bytes}}},
        {"postgres_version", m.postgres_version},
        {"docker_version", m.docker_version},
        {"environment", m.environment},
        {"config", m.config},
        {"files",
         {{"queries", "queries" + suffix}, {"resources", "resources" + suffix}}},
    };
}

} // namespace

WrittenRun write_run(const std::filesystem::path& raw_dir, const RunData& data, bool gzip)
{
    namespace fs = std::filesystem;
    const fs::path final_dir = raw_dir / data.metadata.run_id;
    const fs::path temp_dir = raw_dir / (data.metadata.run_id + ".partial");

    fs::remove_all(temp_dir);
    fs::create_directories(temp_dir);

    const WorkloadSummary summary = write_queries(temp_dir, data, gzip);
    write_resources(temp_dir, data, gzip);

    {
        std::ofstream metadata(temp_dir / "metadata.json");
        metadata << build_metadata(data, summary, gzip).dump(2) << '\n';
        metadata.flush();
        if (!metadata)
        {
            throw std::runtime_error("Błąd zapisu metadata.json w " + temp_dir.string());
        }
    }

    fs::remove_all(final_dir);
    fs::rename(temp_dir, final_dir);
    return {final_dir, summary.total};
}

bool run_exists(const std::filesystem::path& raw_dir, const RunParameters& parameters)
{
    namespace fs = std::filesystem;
    if (!fs::is_directory(raw_dir))
    {
        return false;
    }
    // Nazwa katalogu: <znacznik czasu>-<klucz parametrów>; klucz jest sufiksem po pierwszym '-'.
    const std::string key = make_run_key(parameters);
    for (const auto& entry : fs::directory_iterator(raw_dir))
    {
        const std::string name = entry.path().filename().string();
        if (entry.is_directory() && !name.ends_with(".partial") && name.ends_with(key) &&
            name.size() > key.size() && name[name.size() - key.size() - 1] == '-' &&
            fs::exists(entry.path() / "metadata.json"))
        {
            return true;
        }
    }
    return false;
}

} // namespace profiler
