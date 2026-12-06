#include <gtest/gtest.h>

#include "version.hpp"

TEST(Version, IsNotEmpty)
{
    EXPECT_FALSE(profiler::version().empty());
}
