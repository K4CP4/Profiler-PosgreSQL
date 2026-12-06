#include <gtest/gtest.h>

#include <atomic>
#include <chrono>
#include <thread>

#include "app/campaign.hpp"
#include "app/plans.hpp"
#include "util/log.hpp"
#include "util/process.hpp"

TEST(Process, StreamsOutputLinesAndReturnsExitCode)
{
    std::vector<std::string> lines;
    const auto result = profiler::run_process(
        {.argv = {"sh", "-c", "echo one; echo two >&2; printf tail; exit 3"},
         .on_line = [&](std::string_view line) { lines.emplace_back(line); }});

    EXPECT_TRUE(result.started);
    EXPECT_EQ(result.exit_code, 3);
    EXPECT_EQ(lines, (std::vector<std::string>{"one", "two", "tail"}));
}

TEST(Process, PassesEnvironmentAndWorkingDirectory)
{
    std::string output;
    profiler::run_process(
        {.argv = {"sh", "-c", "echo $PROFILER_X; pwd"},
         .environment = {{"PROFILER_X", "value"}},
         .working_directory = "/tmp",
         .on_line = [&](std::string_view line) { output += std::string(line) + "|"; }});

    EXPECT_EQ(output, "value|/tmp|");
}

TEST(Process, ReportsMissingProgram)
{
    const auto result = profiler::run_process({.argv = {"definitely-not-a-program-xyz"}});

    EXPECT_FALSE(result.started);
    EXPECT_EQ(result.exit_code, 127);
}

TEST(Process, CancelTerminatesLongRunningChild)
{
    std::atomic<bool> cancel{false};
    std::thread canceller(
        [&]
        {
            std::this_thread::sleep_for(std::chrono::milliseconds(200));
            cancel = true;
        });
    const auto start = std::chrono::steady_clock::now();

    const auto result = profiler::run_process({.argv = {"sleep", "30"}, .cancel = &cancel});
    canceller.join();

    EXPECT_TRUE(result.cancelled);
    EXPECT_LT(std::chrono::steady_clock::now() - start, std::chrono::seconds(5));
}

TEST(Log, SinkReceivesMessagesInsteadOfStderr)
{
    std::vector<std::string> received;
    profiler::log::set_sink([&](profiler::log::Level, std::string_view message)
                            { received.emplace_back(message); });

    profiler::log::info("wartość {}", 7);
    profiler::log::set_sink({});

    EXPECT_EQ(received, (std::vector<std::string>{"wartość 7"}));
}

TEST(CampaignController, FailingPreStepFailsThePlanBeforeAnyMeasurement)
{
    profiler::app::CampaignController controller;
    profiler::app::CampaignPlan plan;
    plan.title = "test";
    plan.pre_steps.push_back({"Przygotowanie", {"sh", "-c", "echo start; exit 5"}, {}});

    controller.start(plan);
    controller.wait();

    const auto snapshot = controller.snapshot();
    EXPECT_EQ(snapshot.phase, profiler::app::CampaignPhase::Failed);
    EXPECT_NE(snapshot.error.find("Przygotowanie"), std::string::npos);
    EXPECT_EQ(snapshot.completed, 0);
    ASSERT_FALSE(snapshot.log.empty());
    EXPECT_EQ(snapshot.log.back(), "[X] Krok 'Przygotowanie' nie powiódł się (kod 5)");
}

TEST(CampaignController, SuccessfulPreStepLeadsToFinishedPlan)
{
    profiler::app::CampaignController controller;
    profiler::app::CampaignPlan plan;
    plan.pre_steps.push_back({"ok", {"true"}, {}});

    controller.start(plan);
    controller.wait();

    EXPECT_EQ(controller.snapshot().phase, profiler::app::CampaignPhase::Finished);
}

TEST(Plans, DatabaseStartStepPassesLimitsToCompose)
{
    const auto step = profiler::app::make_database_start_step("/proj", 1.5, 768);

    EXPECT_EQ(step.argv[0], "docker");
    EXPECT_EQ(step.argv[3], "/proj/docker-compose.yml");
    EXPECT_EQ(step.environment.at("CPU_LIMIT"), "1.5");
    EXPECT_EQ(step.environment.at("MEMORY_LIMIT"), "768m");
}
