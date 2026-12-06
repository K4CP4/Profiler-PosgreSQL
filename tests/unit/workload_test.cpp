#include <gtest/gtest.h>

#include "workload/record.hpp"

TEST(RecordBuffer, KeepsRecordsAcrossBlockBoundaries)
{
    profiler::RecordBuffer buffer;
    const std::size_t count = profiler::RecordBuffer::kBlockSize * 2 + 5;

    for (std::size_t i = 0; i < count; ++i)
    {
        buffer.push({.start_ns = static_cast<std::int64_t>(i)});
    }

    ASSERT_EQ(buffer.size(), count);
    EXPECT_EQ(buffer[0].start_ns, 0);
    EXPECT_EQ(buffer[profiler::RecordBuffer::kBlockSize].start_ns,
              static_cast<std::int64_t>(profiler::RecordBuffer::kBlockSize));
    EXPECT_EQ(buffer[count - 1].start_ns, static_cast<std::int64_t>(count - 1));
}
