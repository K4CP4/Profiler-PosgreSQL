#include <gtest/gtest.h>

#include "test_support.hpp"

#include <atomic>
#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <iostream>
#include <thread>

#include <pqxx/pqxx>

#include "monitor/http.hpp"
#include "workload/dataset_loader.hpp"
#include "workload/operations.hpp"
#include "workload/runner.hpp"

using namespace std::chrono_literals;

namespace
{

using profiler::Outcome;
using profiler::Scenario;
using profiler::SchemaVariant;

// Testy odporności i obciążeniowe; wymagają PostgreSQL (PGCONNINFO). Dane: skala 1, wariant 3NF.
class StressIntegration : public ::testing::Test
{
protected:
    static void SetUpTestSuite()
    {
        const auto value = database_conninfo();
        if (!value)
        {
            return;
        }
        conninfo_ = *value;
        ensure_loaded(conninfo_, test_database("sklep"), SchemaVariant::Nf3, {.scale = 1, .seed = 3});
    }

    void SetUp() override
    {
        if (conninfo_.empty())
        {
            GTEST_SKIP() << "Brak PGCONNINFO";
        }
    }

    static profiler::WorkloadSettings settings(Scenario scenario, int threads)
    {
        profiler::WorkloadSettings s;
        s.conninfo = test_db_conninfo(conninfo_, test_database("sklep"));
        s.def = &test_database("sklep");
        s.variant = SchemaVariant::Nf3;
        s.scenario = scenario;
        s.threads = threads;
        s.scale = 1;
        s.seed = 21;
        return s;
    }

    static std::string conninfo_;
};

std::string StressIntegration::conninfo_;

std::uint64_t count_outcome(const profiler::WorkloadRunner& runner, Outcome outcome,
                            std::int64_t from_ns = 0)
{
    std::uint64_t count = 0;
    for (int t = 0; t < runner.threads(); ++t)
    {
        const auto& records = runner.records(t);
        for (std::size_t i = 0; i < records.size(); ++i)
        {
            count += records[i].outcome == outcome && records[i].start_ns >= from_ns;
        }
    }
    return count;
}

} // namespace

TEST_F(StressIntegration, ManyThreadsMixedWorkloadStaysCorrect)
{
    constexpr int kThreads = 64;
    profiler::WorkloadRunner runner(settings(Scenario::WriteTx, kThreads));
    runner.start();
    runner.release();
    std::this_thread::sleep_for(4s);
    runner.stop();

    std::uint64_t total = 0;
    for (int t = 0; t < kThreads; ++t)
    {
        EXPECT_GT(runner.records(t).size(), 0u) << "wątek " << t << " nie wykonał żadnej operacji";
        total += runner.records(t).size();
    }
    std::cout << kThreads << " wątków: " << total << " operacji w 4 s\n";

    // Pod dużą współbieżnością dopuszczalne są tylko błędy współbieżności (zakleszczenie,
    // konflikt serializacji), nigdy utrata połączenia ani nieznany błąd.
    EXPECT_EQ(count_outcome(runner, Outcome::ConnectionLost), 0u);
    EXPECT_EQ(count_outcome(runner, Outcome::OtherError), 0u);
    EXPECT_EQ(count_outcome(runner, Outcome::Timeout), 0u);
    EXPECT_GT(count_outcome(runner, Outcome::Ok), total * 95 / 100);

    profiler::cleanup_generated(test_db_conninfo(conninfo_, test_database("sklep")), test_database("sklep"),
                                SchemaVariant::Nf3);
}

TEST_F(StressIntegration, SurvivesBackendsBeingTerminatedMidRun)
{
    profiler::WorkloadRunner runner(settings(Scenario::JoinRead, 6));
    runner.start();
    runner.release();

    // Co 150 ms zabija wszystkie połączenia obciążenia (symulacja awarii sieci / restartu).
    std::atomic<bool> stop_killer{false};
    std::thread killer(
        [&]
        {
            pqxx::connection connection{conninfo_};
            while (!stop_killer)
            {
                pqxx::nontransaction tx{connection};
                tx.exec("SELECT pg_terminate_backend(pid) FROM pg_stat_activity "
                        "WHERE application_name LIKE 'profiler_w%'");
                std::this_thread::sleep_for(150ms);
            }
        });
    std::this_thread::sleep_for(2s);
    stop_killer = true;
    killer.join();

    const std::int64_t recovery_from = profiler::steady_now_ns();
    std::this_thread::sleep_for(1s);
    runner.stop();

    EXPECT_GT(count_outcome(runner, Outcome::ConnectionLost), 0u);
    // Po zakończeniu awarii wszystkie wątki wracają do pracy na odtworzonych połączeniach.
    EXPECT_GT(count_outcome(runner, Outcome::Ok, recovery_from), 1000u);
    EXPECT_EQ(count_outcome(runner, Outcome::OtherError), 0u);
}

TEST_F(StressIntegration, RecoversAfterDatabaseContainerRestart)
{
    if (!std::filesystem::exists("/var/run/docker.sock"))
    {
        GTEST_SKIP() << "Brak gniazda Docker";
    }

    profiler::WorkloadRunner runner(settings(Scenario::JoinRead, 4));
    runner.start();
    runner.release();
    std::this_thread::sleep_for(500ms);

    profiler::UnixHttpClient docker("/var/run/docker.sock", 60s);
    ASSERT_EQ(docker.post("/containers/profiler-db/restart?t=2", "{}").status, 204);

    // Czekamy, aż baza znów przyjmuje połączenia.
    bool ready = false;
    for (int i = 0; i < 60 && !ready; ++i)
    {
        try
        {
            pqxx::connection connection{conninfo_};
            pqxx::nontransaction{connection}.exec("SELECT 1");
            ready = true;
        }
        catch (const std::exception&)
        {
            std::this_thread::sleep_for(500ms);
        }
    }
    ASSERT_TRUE(ready) << "baza nie wróciła po restarcie";

    const std::int64_t after_restart = profiler::steady_now_ns();
    std::this_thread::sleep_for(1500ms);
    runner.stop();

    EXPECT_GT(count_outcome(runner, Outcome::ConnectionLost), 0u);
    EXPECT_GT(count_outcome(runner, Outcome::Ok, after_restart), 500u);
}
