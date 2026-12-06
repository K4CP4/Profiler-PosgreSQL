#include <gtest/gtest.h>

#include "workload/session.hpp"

TEST(Outcome, ClassifiesLibpqxxExceptions)
{
    using profiler::Outcome;

    EXPECT_EQ(profiler::classify_exception(pqxx::serialization_failure("m", "q")),
              Outcome::SerializationFailure);
    EXPECT_EQ(profiler::classify_exception(pqxx::deadlock_detected("m", "q")), Outcome::Deadlock);
    EXPECT_EQ(profiler::classify_exception(pqxx::sql_error("m", "q", "57014")), Outcome::Timeout);
    EXPECT_EQ(profiler::classify_exception(pqxx::broken_connection("m")), Outcome::ConnectionLost);
    EXPECT_EQ(profiler::classify_exception(pqxx::sql_error("m", "q", "57P01")),
              Outcome::ConnectionLost);
    EXPECT_EQ(profiler::classify_exception(pqxx::sql_error("m", "q", "42P01")),
              Outcome::OtherError);
    EXPECT_EQ(profiler::classify_exception(std::runtime_error("x")), Outcome::OtherError);
}
