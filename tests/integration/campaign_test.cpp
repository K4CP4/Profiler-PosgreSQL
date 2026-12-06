#include <gtest/gtest.h>

#include "test_support.hpp"

#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <thread>

#include "app/campaign.hpp"
#include "app/plans.hpp"
#include "config/presets.hpp"

using namespace std::chrono_literals;
using namespace profiler;
using namespace profiler::app;

namespace
{

namespace fs = std::filesystem;

// Wymaga PostgreSQL, Dockera i środowiska Pythona projektu (.venv). Pracuje w katalogu tymczasowym.
class CampaignIntegration : public ::testing::Test
{
protected:
    void SetUp() override
    {
        if (!database_conninfo() || !fs::exists("/var/run/docker.sock"))
        {
            GTEST_SKIP() << "Brak PGCONNINFO lub Dockera";
        }
        if (!fs::exists(fs::path(PROFILER_SOURCE_DIR) / ".venv" / "bin" / "python"))
        {
            GTEST_SKIP() << "Brak .venv z pakietami Pythona";
        }
        previous_ = fs::current_path();
        work_ = fs::temp_directory_path() / "profiler_campaign_test";
        fs::remove_all(work_);
        fs::create_directories(work_);
        fs::current_path(work_);
    }

    void TearDown() override
    {
        if (!previous_.empty())
        {
            fs::current_path(previous_);
            fs::remove_all(work_);
        }
    }

    static Config small_config(const std::string& name)
    {
        Config config = make_preset(Preset::Oltp);
        config.experiment.name = name;
        set_default_output(config);
        config.experiment.repetitions = 2;
        config.experiment.warmup_seconds = 1;
        config.experiment.duration_seconds = 2;
        config.experiment.cooldown_seconds = 0;
        config.dataset.scale = 1;
        config.matrix.schema_variant = {SchemaVariant::Nf3, SchemaVariant::Nf1};
        config.matrix.threads = {2};
        config.matrix.cpu_limit = {1.0};
        config.matrix.memory_limit_mb = {1024};
        config.matrix.scenario = {Scenario::JoinRead};
        config.monitoring.interval_ms = 250;
        return config;
    }

    static CampaignOptions options()
    {
        CampaignOptions o;
        o.catalog = std::make_shared<const Catalog>(load_catalog(fs::path(PROFILER_SOURCE_DIR) / "bazy"));
        o.settle_seconds = 0;
        return o;
    }

    static void wait_until_idle(CampaignController& controller, std::chrono::seconds limit)
    {
        const auto deadline = std::chrono::steady_clock::now() + limit;
        while (controller.active() && std::chrono::steady_clock::now() < deadline)
        {
            std::this_thread::sleep_for(50ms);
        }
    }

    fs::path previous_;
    fs::path work_;
};

} // namespace

TEST_F(CampaignIntegration, RunsMeasurementsThenPythonAnalysisAutomatically)
{
    std::atomic<int> notifications{0};
    CampaignController controller([&] { ++notifications; });
    const auto plan = make_standard_plan(small_config("it-campaign"), true, PROFILER_SOURCE_DIR);

    controller.start(plan, options());
    wait_until_idle(controller, 120s);
    controller.wait();

    const auto snapshot = controller.snapshot();
    ASSERT_EQ(snapshot.phase, CampaignPhase::Finished) << snapshot.error;
    EXPECT_EQ(snapshot.total_runs, 4u);
    EXPECT_EQ(snapshot.completed, 4);
    EXPECT_EQ(snapshot.rows.size(), 4u);
    for (const auto& row : snapshot.rows)
    {
        EXPECT_EQ(row.status, "ok");
        EXPECT_GT(row.throughput_ops, 100.0);
    }
    ASSERT_EQ(snapshot.steps.size(), 2u);
    for (const auto& step : snapshot.steps)
    {
        EXPECT_EQ(step.state, "gotowe") << step.title;
    }
    EXPECT_TRUE(fs::exists(snapshot.report_path));
    EXPECT_TRUE(fs::exists("wyniki/it-campaign/processed/aggregated.csv"));
    EXPECT_GT(notifications.load(), 20);
    EXPECT_FALSE(snapshot.log.empty());

    // Powtórne uruchomienie tego samego planu pomija ukończone przebiegi.
    controller.start(plan, options());
    wait_until_idle(controller, 120s);
    controller.wait();
    EXPECT_EQ(controller.snapshot().skipped, 4);
    EXPECT_EQ(controller.snapshot().phase, CampaignPhase::Finished);
}

TEST_F(CampaignIntegration, CancelStopsQuicklyWithoutPostProcessing)
{
    CampaignController controller;
    auto config = small_config("it-cancel");
    config.experiment.duration_seconds = 60;
    controller.start(make_standard_plan(config, true, PROFILER_SOURCE_DIR), options());

    // Czekamy, aż obciążenie faktycznie ruszy.
    for (int i = 0; i < 200 && !controller.snapshot().has_live; ++i)
    {
        std::this_thread::sleep_for(50ms);
    }
    ASSERT_TRUE(controller.snapshot().has_live);

    const auto start = std::chrono::steady_clock::now();
    controller.cancel();
    wait_until_idle(controller, 30s);
    controller.wait();

    EXPECT_LT(std::chrono::steady_clock::now() - start, 10s);
    const auto snapshot = controller.snapshot();
    EXPECT_EQ(snapshot.phase, CampaignPhase::Cancelled);
    EXPECT_EQ(snapshot.completed, 0);
    EXPECT_FALSE(fs::exists("wyniki/it-cancel/processed"));
}

TEST_F(CampaignIntegration, OverheadPlanRunsAllModesAndProducesReport)
{
    OverheadSettings settings;
    settings.threads = 2;
    settings.cpu_limit = 1.0;
    settings.duration_seconds = 2;
    settings.warmup_seconds = 1;
    settings.repetitions = 2;
    settings.scale = 1;
    settings.with_pgbench = false;
    const auto plan = make_overhead_plan(settings, PROFILER_SOURCE_DIR);
    EXPECT_EQ(plan.jobs.size(), 2u * overhead_modes().size());

    CampaignController controller;
    controller.start(plan, options());
    wait_until_idle(controller, 300s);
    controller.wait();

    const auto snapshot = controller.snapshot();
    ASSERT_EQ(snapshot.phase, CampaignPhase::Finished) << snapshot.error;
    EXPECT_EQ(snapshot.completed, 2 * static_cast<int>(overhead_modes().size()));
    EXPECT_TRUE(fs::exists("wyniki/narzut/report/overhead.pdf"));
}
