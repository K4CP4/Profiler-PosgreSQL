#include <gtest/gtest.h>

#include "test_support.hpp"

#include <cstdlib>

#include "workload/session.hpp"

namespace
{

// Testy wymagają działającego PostgreSQL i zmiennej PGCONNINFO; bez niej są pomijane.
class SessionIntegration : public ::testing::Test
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

    std::string conninfo;
};

} // namespace

TEST_F(SessionIntegration, MeasuresSuccessfulQuery)
{
    profiler::Session session({.conninfo = conninfo});
    session.prepare("one", "SELECT generate_series(1, $1::int)");

    const auto result = session.measure(
        [](pqxx::connection& connection)
        {
            pqxx::nontransaction tx{connection};
            return tx.exec(pqxx::prepped{"one"}, pqxx::params{5}).size();
        });

    EXPECT_EQ(result.outcome, profiler::Outcome::Ok);
    EXPECT_EQ(result.rows, 5u);
    EXPECT_GT(result.latency_ns, 0);
}

TEST_F(SessionIntegration, ClassifiesSqlErrorWithoutThrowing)
{
    profiler::Session session({.conninfo = conninfo});

    const auto result = session.measure(
        [](pqxx::connection& connection)
        {
            pqxx::nontransaction tx{connection};
            return tx.exec("SELECT * FROM table_that_does_not_exist").size();
        });

    EXPECT_EQ(result.outcome, profiler::Outcome::OtherError);
    EXPECT_FALSE(session.last_error().empty());
}

TEST_F(SessionIntegration, ReportsStatementTimeout)
{
    profiler::Session session(
        {.conninfo = conninfo, .statement_timeout = std::chrono::milliseconds{50}});

    const auto result = session.measure(
        [](pqxx::connection& connection)
        {
            pqxx::nontransaction tx{connection};
            return tx.exec("SELECT pg_sleep(2)").size();
        });

    EXPECT_EQ(result.outcome, profiler::Outcome::Timeout);
}

TEST_F(SessionIntegration, RecoversAfterConnectionLoss)
{
    profiler::Session session({.conninfo = conninfo});
    session.prepare("ping", "SELECT 1");

    // Zabicie własnego backendu symuluje utratę połączenia.
    const auto killed = session.measure(
        [](pqxx::connection& connection)
        {
            pqxx::nontransaction tx{connection};
            return tx.exec("SELECT pg_terminate_backend(pg_backend_pid())").size();
        });
    EXPECT_NE(killed.outcome, profiler::Outcome::Ok);

    const auto after = session.measure(
        [](pqxx::connection& connection)
        {
            pqxx::nontransaction tx{connection};
            return tx.exec(pqxx::prepped{"ping"}).size();
        });
    EXPECT_EQ(after.outcome, profiler::Outcome::Ok);
}
