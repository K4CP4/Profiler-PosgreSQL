#include <gtest/gtest.h>

#include <chrono>

#include <nlohmann/json.hpp>

#include "config/config.hpp"
#include "experiment/run_parameters.hpp"

namespace
{

profiler::Config small_config()
{
    return profiler::parse_config(nlohmann::json::parse(R"({
        "experiment": {"name": "t", "repetitions": 2, "warmup_seconds": 0, "duration_seconds": 1},
        "database": {},
        "dataset": {"scale": 1},
        "matrix": {"schema_variant": ["nf3", "nf2"], "threads": [1, 2, 4],
                   "cpu_limit": [1.0, 2.5], "memory_limit_mb": [512], "scenario": ["join_read"]},
        "docker": {"container_name": "db"},
        "monitoring": {"interval_ms": 100},
        "output": {}
    })"));
}

} // namespace

TEST(RunParameters, ExpandsFullCartesianProduct)
{
    const auto runs = profiler::expand_matrix(small_config());

    EXPECT_EQ(runs.size(), 2u * 2u * 1u * 1u * 3u * 2u);
}

TEST(RunParameters, KeepsSchemaVariantAsOutermostLoop)
{
    const auto runs = profiler::expand_matrix(small_config());

    // Wariant schematu zmienia się dokładnie raz: kosztowne przeładowanie danych jest rzadkie.
    int changes = 0;
    for (std::size_t i = 1; i < runs.size(); ++i)
    {
        changes += runs[i].schema_variant != runs[i - 1].schema_variant;
    }
    EXPECT_EQ(changes, 1);
    EXPECT_EQ(runs.front().repetition, 1);
    EXPECT_EQ(runs[1].repetition, 2);
}

TEST(RunParameters, BuildsReadableRunId)
{
    const profiler::RunParameters parameters{
        profiler::SchemaVariant::Nf2, profiler::Scenario::JoinRead, 8, 2.5, 1024, 3, "pilka"};
    const std::chrono::sys_seconds started =
        std::chrono::sys_days{std::chrono::year{2026} / 11 / 29} + std::chrono::hours{15};

    EXPECT_EQ(profiler::make_run_id(parameters, started),
              "20261129T150000Z-pilka-nf2-join_read-t8-c2.5-m1024-r3");
}
