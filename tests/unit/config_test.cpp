#include <gtest/gtest.h>

#include <filesystem>
#include <fstream>

#include <nlohmann/json.hpp>

#include "config/config.hpp"
#include "config/presets.hpp"
#include "experiment/run_parameters.hpp"

namespace
{

nlohmann::json valid_document()
{
    return nlohmann::json::parse(R"({
        "experiment": {"name": "t", "repetitions": 2, "warmup_seconds": 1,
                       "duration_seconds": 5, "seed": 7},
        "database": {"conninfo_env": "PGCONNINFO"},
        "dataset": {"scale": 2},
        "matrix": {"schema_variant": ["nf3", "nf1"], "threads": [1, 4],
                   "cpu_limit": [1.0], "memory_limit_mb": [512], "scenario": ["join_read"]},
        "docker": {"container_name": "db"},
        "monitoring": {"interval_ms": 500, "enabled": false},
        "output": {"raw_dir": "raw", "results_dir": "res"}
    })");
}

} // namespace

TEST(Config, ParsesValidDocument)
{
    const auto config = profiler::parse_config(valid_document());

    EXPECT_EQ(config.experiment.repetitions, 2);
    EXPECT_EQ(config.experiment.cooldown_seconds, 0);
    EXPECT_EQ(config.experiment.seed, 7u);
    EXPECT_EQ(config.matrix.threads, (std::vector<int>{1, 4}));
    ASSERT_EQ(config.matrix.schema_variant.size(), 2u);
    EXPECT_EQ(config.matrix.schema_variant[1], profiler::SchemaVariant::Nf1);
    EXPECT_EQ(config.docker.socket_path, "/var/run/docker.sock");
    EXPECT_FALSE(config.monitoring.enabled);
}

TEST(Config, RoundTripsThroughJson)
{
    const auto config = profiler::parse_config(valid_document());
    const auto again = profiler::parse_config(profiler::to_json(config));

    EXPECT_EQ(profiler::to_json(config), profiler::to_json(again));
}

TEST(Config, RejectsUnknownScenario)
{
    auto document = valid_document();
    document["matrix"]["scenario"] = {"nonexistent"};

    EXPECT_THROW(profiler::parse_config(document), profiler::ConfigError);
}

TEST(Config, RejectsNonPositiveThreads)
{
    auto document = valid_document();
    document["matrix"]["threads"] = {0};

    EXPECT_THROW(profiler::parse_config(document), profiler::ConfigError);
}

TEST(Config, RejectsMissingSection)
{
    auto document = valid_document();
    document.erase("docker");

    EXPECT_THROW(profiler::parse_config(document), profiler::ConfigError);
}

TEST(Config, RejectsWrongFieldType)
{
    auto document = valid_document();
    document["experiment"]["repetitions"] = "three";

    EXPECT_THROW(profiler::parse_config(document), profiler::ConfigError);
}

TEST(Presets, OltpAndOlapAreValidAndDistinct)
{
    for (const auto preset : {profiler::Preset::Oltp, profiler::Preset::Olap})
    {
        const auto config = profiler::make_preset(preset);

        // Round-trip przez JSON przechodzi walidację konfiguracji.
        EXPECT_NO_THROW(profiler::parse_config(profiler::to_json(config)));
        EXPECT_FALSE(profiler::expand_matrix(config).empty());
        EXPECT_NE(profiler::preset_description(preset), "");
    }

    const auto oltp = profiler::make_preset(profiler::Preset::Oltp);
    const auto olap = profiler::make_preset(profiler::Preset::Olap);
    EXPECT_EQ(olap.matrix.scenario, (std::vector{profiler::Scenario::Analytical}));
    EXPECT_NE(oltp.output.raw_dir, olap.output.raw_dir);
    EXPECT_GT(olap.dataset.scale, oltp.dataset.scale);
}

TEST(Conninfo, BuildsConnectionStringFromEnvFile)
{
    const auto path = std::filesystem::temp_directory_path() / "profiler_test.env";
    std::ofstream(path)
        << "# komentarz\nPOSTGRES_USER=app\nPOSTGRES_PASSWORD=\"p'a ss\"\nPOSTGRES_DB=db1\n";

    const auto conninfo = profiler::conninfo_from_env_file(path);

    EXPECT_NE(conninfo.find("user='app'"), std::string::npos);
    EXPECT_NE(conninfo.find("dbname='db1'"), std::string::npos);
    EXPECT_NE(conninfo.find("password='p\\'a ss'"), std::string::npos);
    std::filesystem::remove(path);
}

TEST(Conninfo, RejectsMissingVariablesAndFile)
{
    const auto path = std::filesystem::temp_directory_path() / "profiler_incomplete.env";
    std::ofstream(path) << "POSTGRES_USER=app\n";

    EXPECT_THROW(profiler::conninfo_from_env_file(path), profiler::ConfigError);
    std::filesystem::remove(path);
    EXPECT_THROW(profiler::conninfo_from_env_file("/nonexistent/.env"), profiler::ConfigError);
}
