#include <gtest/gtest.h>

#include "test_support.hpp"

#include <filesystem>
#include <fstream>
#include <set>
#include <sstream>

#include <nlohmann/json.hpp>
#include <zlib.h>

#include "experiment/runner.hpp"

namespace
{

namespace fs = std::filesystem;

std::string read_gzip(const fs::path& path)
{
    gzFile file = gzopen(path.c_str(), "rb");
    EXPECT_NE(file, nullptr);
    std::string content;
    char buffer[8192];
    int n = 0;
    while ((n = gzread(file, buffer, sizeof buffer)) > 0)
    {
        content.append(buffer, static_cast<std::size_t>(n));
    }
    gzclose(file);
    return content;
}

std::size_t count_lines(const std::string& text)
{
    return static_cast<std::size_t>(std::count(text.begin(), text.end(), '\n'));
}

class RecordingObserver : public profiler::RunObserver
{
public:
    void on_campaign_start(const std::vector<profiler::RunParameters>& runs) override
    {
        planned = runs.size();
    }
    void on_stage(profiler::RunStage stage, const std::string&) override
    {
        stages.push_back(stage);
    }
    void on_live(const profiler::LiveStats& live) override
    {
        ++live_updates;
        max_elapsed = std::max(max_elapsed, live.elapsed_s);
        saw_resources = saw_resources || live.cpu_cores >= 0;
        phases.insert(live.phase);
    }
    void on_run_finished(std::size_t, const profiler::RunParameters&,
                         const profiler::RunReport& r) override
    {
        finished.push_back(r);
    }
    void on_campaign_end(const profiler::CampaignSummary& s) override
    {
        summary = s;
        ended = true;
    }

    std::size_t planned = 0;
    std::vector<profiler::RunStage> stages;
    int live_updates = 0;
    double max_elapsed = 0;
    bool saw_resources = false;
    std::set<std::string> phases;
    std::vector<profiler::RunReport> finished;
    profiler::CampaignSummary summary;
    bool ended = false;
};

} // namespace

// Pełny przebieg: dane -> limity kontenera -> obciążenie + próbkowanie -> zapis plików.
// Wymaga PostgreSQL (PGCONNINFO) i kontenera profiler-db; uruchamiać z katalogu projektu.
TEST(ExperimentIntegration, RunsOneMeasurementAndWritesConsistentFiles)
{
    if (!database_conninfo() || !fs::exists("/var/run/docker.sock"))
    {
        GTEST_SKIP() << "Brak PGCONNINFO lub Dockera";
    }

    const fs::path raw = fs::temp_directory_path() / "profiler_experiment_test";
    fs::remove_all(raw);

    profiler::RunnerOptions options;
    options.config = profiler::parse_config(nlohmann::json::parse(R"({
        "experiment": {"name": "it", "repetitions": 1, "warmup_seconds": 1,
                       "duration_seconds": 2, "cooldown_seconds": 1, "seed": 5},
        "database": {"conninfo_env": "PGCONNINFO"},
        "dataset": {"scale": 1},
        "matrix": {"schema_variant": ["nf1"], "threads": [3], "cpu_limit": [1.0],
                   "memory_limit_mb": [1024], "scenario": ["join_read"]},
        "docker": {"container_name": "profiler-db"},
        "monitoring": {"interval_ms": 200, "enabled": true},
        "output": {}
    })"));
    options.config.output.raw_dir = raw;
    options.catalog = std::make_shared<const profiler::Catalog>(
        profiler::load_catalog(std::string(PROFILER_SOURCE_DIR) + "/bazy"));
    options.settle_seconds = 0;

    RecordingObserver observer;
    options.observer = &observer;
    profiler::ExperimentRunner runner(options);
    const auto runs = profiler::expand_matrix(options.config);
    ASSERT_EQ(runs.size(), 1u);

    const auto summary_first = runner.run_all(runs);
    EXPECT_EQ(summary_first.completed, 1);
    ASSERT_EQ(observer.finished.size(), 1u);
    const auto written = observer.finished.front();

    // Odbiornik widzi plan, kolejne etapy, stan na żywo (w tym zasoby kontenera) i wynik okna.
    EXPECT_EQ(observer.planned, 1u);
    EXPECT_TRUE(observer.ended);
    EXPECT_EQ(observer.stages.front(), profiler::RunStage::PreparingData);
    EXPECT_EQ(observer.stages.back(), profiler::RunStage::Saving);
    EXPECT_GT(observer.live_updates, 10);
    EXPECT_GT(observer.max_elapsed, 3.0);
    EXPECT_TRUE(observer.saw_resources);
    EXPECT_EQ(observer.phases, (std::set<std::string>{"warm-up", "pomiar", "cool-down"}));
    EXPECT_GT(written.window.count, 50u);
    EXPECT_GT(written.throughput_ops, 10.0);

    const auto metadata = nlohmann::json::parse(std::ifstream(written.directory / "metadata.json"));
    EXPECT_EQ(metadata["workload"]["operations_total"].get<std::uint64_t>(), written.operations);
    EXPECT_EQ(metadata["workload"]["by_outcome"]["ok"].get<std::uint64_t>(), written.operations);
    EXPECT_NEAR(metadata["phases"]["measure_s"].get<double>(), 2.0, 1e-6);
    EXPECT_EQ(metadata["container"]["memory_bytes"].get<std::int64_t>(), 1024LL * 1024 * 1024);

    const auto queries = read_gzip(written.directory / "queries.csv.gz");
    EXPECT_EQ(count_lines(queries), written.operations + 1); // + nagłówek
    EXPECT_GT(written.operations, 100u);

    const auto resources = read_gzip(written.directory / "resources.csv.gz");
    EXPECT_GE(count_lines(resources), 1u + 15u); // 4 s przebiegu co 200 ms
    EXPECT_EQ(metadata["monitoring"]["docker_errors"].get<int>(), 0);

    // Wznowienie: przebieg z istniejącymi wynikami jest pomijany, a dane nie są ładowane ponownie.
    const auto summary = runner.run_all(runs);
    EXPECT_EQ(summary.skipped, 1);
    EXPECT_EQ(summary.completed, 0);

    fs::remove_all(raw);
}
