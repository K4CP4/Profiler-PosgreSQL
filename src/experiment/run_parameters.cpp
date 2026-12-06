#include "experiment/run_parameters.hpp"

#include <ctime>
#include <format>

#include <nlohmann/json.hpp>

namespace profiler
{

std::vector<RunParameters> expand_matrix(const Config& config)
{
    const MatrixSettings& matrix = config.matrix;
    std::vector<RunParameters> runs;
    runs.reserve(matrix.schema_variant.size() * matrix.cpu_limit.size() *
                 matrix.memory_limit_mb.size() * matrix.scenario.size() * matrix.threads.size() *
                 static_cast<std::size_t>(config.experiment.repetitions));

    for (const SchemaVariant variant : matrix.schema_variant)
    {
        for (const double cpu : matrix.cpu_limit)
        {
            for (const int memory : matrix.memory_limit_mb)
            {
                for (const Scenario scenario : matrix.scenario)
                {
                    for (const int threads : matrix.threads)
                    {
                        for (int repetition = 1; repetition <= config.experiment.repetitions;
                             ++repetition)
                        {
                            runs.push_back({variant, scenario, threads, cpu, memory, repetition, config.dataset.database});
                        }
                    }
                }
            }
        }
    }
    return runs;
}

std::string make_run_key(const RunParameters& parameters)
{
    return std::format("{}-{}-{}-t{}-c{:g}-m{}-r{}", parameters.database,
                       to_string(parameters.schema_variant), to_string(parameters.scenario),
                       parameters.threads, parameters.cpu_limit, parameters.memory_limit_mb,
                       parameters.repetition);
}

std::string make_run_id(const RunParameters& parameters,
                        std::chrono::system_clock::time_point started_at)
{
    const std::time_t seconds = std::chrono::system_clock::to_time_t(started_at);
    std::tm utc{};
    gmtime_r(&seconds, &utc);

    char stamp[32];
    std::strftime(stamp, sizeof stamp, "%Y%m%dT%H%M%SZ", &utc);

    return std::string(stamp) + "-" + make_run_key(parameters);
}

nlohmann::json to_json(const RunParameters& parameters)
{
    return {
        {"database", parameters.database},
        {"schema_variant", to_string(parameters.schema_variant)},
        {"scenario", to_string(parameters.scenario)},
        {"threads", parameters.threads},
        {"cpu_limit", parameters.cpu_limit},
        {"memory_limit_mb", parameters.memory_limit_mb},
        {"repetition", parameters.repetition},
    };
}

} // namespace profiler
