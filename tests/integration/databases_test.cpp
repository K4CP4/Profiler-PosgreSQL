#include <gtest/gtest.h>

#include "test_support.hpp"

#include <array>
#include <chrono>
#include <iostream>
#include <thread>

#include <pqxx/pqxx>

#include "workload/operations.hpp"
#include "workload/runner.hpp"

namespace
{

using profiler::DatabaseDef;
using profiler::Scenario;
using profiler::SchemaVariant;
using profiler::dataset::DatasetSpec;

constexpr std::array<SchemaVariant, 3> kVariants{SchemaVariant::Nf3, SchemaVariant::Nf2,
                                                 SchemaVariant::Nf1};
constexpr DatasetSpec kSpec{.scale = 1, .seed = 3};

// Wymaga PostgreSQL (PGCONNINFO). Każda badana baza (katalog bazy/) leży w osobnej bazie
// PostgreSQL `profiler_<id>`; w danej chwili załadowany jest jeden wariant normalizacji.
class DatabasesIntegration : public ::testing::Test
{
protected:
    void SetUp() override
    {
        const auto value = database_conninfo();
        if (!value)
        {
            GTEST_SKIP() << "Brak PGCONNINFO";
        }
        conninfo = *value;
    }

    profiler::WorkloadSettings settings(const DatabaseDef& def, SchemaVariant variant,
                                        Scenario scenario, int threads) const
    {
        profiler::WorkloadSettings s;
        s.conninfo = test_db_conninfo(conninfo, def);
        s.def = &def;
        s.variant = variant;
        s.scenario = scenario;
        s.threads = threads;
        s.scale = kSpec.scale;
        s.seed = 11;
        return s;
    }

    std::int64_t total_rows(const DatabaseDef& def, SchemaVariant variant) const
    {
        std::int64_t total = 0;
        for (const auto& [table, rows] :
             profiler::dataset::count_rows(test_db_conninfo(conninfo, def), variant))
        {
            total += rows;
        }
        return total;
    }

    std::string conninfo;
};

} // namespace

TEST_F(DatabasesIntegration, EveryVariantHoldsTheSameLogicalContent)
{
    for (const DatabaseDef& def : test_catalog().databases)
    {
        std::vector<std::string> fingerprints;
        for (const SchemaVariant variant : kVariants)
        {
            profiler::dataset::LoadOptions options;
            options.conninfo = conninfo;
            options.def = &def;
            options.variant = variant;
            options.spec = {.scale = 1, .seed = 7};
            profiler::dataset::load_dataset(options);

            pqxx::connection connection{test_db_conninfo(conninfo, def)};
            pqxx::nontransaction tx{connection};
            tx.exec("SET search_path TO " + connection.quote_name(to_string(variant)));
            const pqxx::row row =
                tx.exec(def.queries[static_cast<std::size_t>(variant)].at("check")).one_row();
            std::string fingerprint;
            for (const auto& field : row)
            {
                EXPECT_FALSE(field.is_null()) << def.id << "/" << to_string(variant);
                fingerprint += field.c_str();
                fingerprint += '|';
            }
            fingerprints.push_back(fingerprint);

            EXPECT_EQ(profiler::dataset::loaded_spec(conninfo, def, variant),
                      (DatasetSpec{.scale = 1, .seed = 7}));
        }
        EXPECT_EQ(fingerprints[0], fingerprints[1]) << def.id << ": 3NF != 2NF";
        EXPECT_EQ(fingerprints[0], fingerprints[2]) << def.id << ": 3NF != 1NF";
        std::cout << def.id << ": " << fingerprints[0] << "\n";
    }
}

TEST_F(DatabasesIntegration, ConnectionStringOverridesTheDatabaseName)
{
    const DatabaseDef& def = test_database("iot");
    profiler::dataset::ensure_database(conninfo, def);

    pqxx::connection connection{test_db_conninfo(conninfo, def)};
    pqxx::nontransaction tx{connection};
    EXPECT_EQ(tx.query_value<std::string>("SELECT current_database()"), def.database_name());
}

TEST_F(DatabasesIntegration, KeepsEachDatabaseInItsOwnPostgresDatabase)
{
    for (const DatabaseDef& def : test_catalog().databases)
    {
        ensure_loaded(conninfo, def, SchemaVariant::Nf3, kSpec);
    }

    pqxx::connection connection{conninfo};
    pqxx::nontransaction tx{connection};
    for (const DatabaseDef& def : test_catalog().databases)
    {
        EXPECT_EQ(tx.query_value<int>("SELECT count(*) FROM pg_database WHERE datname = " +
                                      connection.quote(def.database_name())),
                  1)
            << def.id;
    }
}

TEST_F(DatabasesIntegration, EveryScenarioRunsWithoutErrorsOnEveryVariant)
{
    for (const DatabaseDef& def : test_catalog().databases)
    {
        for (const SchemaVariant variant : kVariants)
        {
            ensure_loaded(conninfo, def, variant, kSpec);
            for (const auto scenario : {Scenario::JoinRead, Scenario::WriteTx, Scenario::Analytical})
            {
                profiler::WorkloadRunner runner(settings(def, variant, scenario, 4));
                runner.start();
                runner.release();
                std::this_thread::sleep_for(std::chrono::milliseconds(600));
                runner.stop();

                std::uint64_t total = 0;
                std::uint64_t failed = 0;
                for (int t = 0; t < runner.threads(); ++t)
                {
                    const auto& records = runner.records(t);
                    total += records.size();
                    for (std::size_t i = 0; i < records.size(); ++i)
                    {
                        failed += records[i].outcome != profiler::Outcome::Ok;
                        EXPECT_GE(records[i].start_ns, runner.released_at_ns());
                        EXPECT_LT(records[i].operation, def.operations.size());
                    }
                }

                const std::string label =
                    def.id + "/" + std::string(to_string(variant)) + "/" + std::string(to_string(scenario));
                std::cout << label << ": " << total << " operacji, " << failed << " błędów\n";
                EXPECT_GT(total, 0u) << label;
                EXPECT_EQ(failed, 0u) << label;
                EXPECT_EQ(total, runner.completed_operations());

                profiler::cleanup_generated(test_db_conninfo(conninfo, def), def, variant);
            }
        }
    }
}

TEST_F(DatabasesIntegration, WriteTransactionsAddRowsAndCleanupRemovesThem)
{
    for (const DatabaseDef& def : test_catalog().databases)
    {
        for (const SchemaVariant variant : {SchemaVariant::Nf3, SchemaVariant::Nf1})
        {
            ensure_loaded(conninfo, def, variant, kSpec);
            const std::int64_t before = total_rows(def, variant);

            profiler::WorkloadRunner runner(settings(def, variant, Scenario::WriteTx, 2));
            runner.start();
            runner.release();
            std::this_thread::sleep_for(std::chrono::milliseconds(500));
            runner.stop();

            EXPECT_GT(total_rows(def, variant), before) << def.id << "/" << to_string(variant);
            profiler::cleanup_generated(test_db_conninfo(conninfo, def), def, variant);
            EXPECT_EQ(total_rows(def, variant), before) << def.id << "/" << to_string(variant);
        }
    }
}

TEST_F(DatabasesIntegration, StartFailsForUnreachableDatabase)
{
    const DatabaseDef& def = test_database("sklep");
    auto s = settings(def, SchemaVariant::Nf3, Scenario::JoinRead, 2);
    s.conninfo = "host=127.0.0.1 port=1 connect_timeout=1";
    profiler::WorkloadRunner runner(s);

    EXPECT_THROW(runner.start(), std::runtime_error);
}
