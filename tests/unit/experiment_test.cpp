#include <gtest/gtest.h>

#include <filesystem>
#include <fstream>
#include <numeric>
#include <sstream>

#include <nlohmann/json.hpp>
#include <zlib.h>

#include "experiment/csv_writer.hpp"
#include "experiment/run_writer.hpp"
#include "experiment/summary.hpp"

namespace
{

namespace fs = std::filesystem;

std::string read_gzip(const fs::path& path)
{
    gzFile file = gzopen(path.c_str(), "rb");
    EXPECT_NE(file, nullptr);
    std::string content;
    char buffer[4096];
    int n = 0;
    while ((n = gzread(file, buffer, sizeof buffer)) > 0)
    {
        content.append(buffer, static_cast<std::size_t>(n));
    }
    gzclose(file);
    return content;
}

class TempDir
{
public:
    TempDir()
        : path_(fs::temp_directory_path() /
                ("profiler_test_" + std::to_string(::getpid()) + "_" + std::to_string(counter_++)))
    {
        fs::create_directories(path_);
    }
    ~TempDir() { fs::remove_all(path_); }
    const fs::path& path() const { return path_; }

private:
    static inline int counter_ = 0;
    fs::path path_;
};

} // namespace

TEST(Summary, ComputesNearestRankPercentiles)
{
    std::vector<double> latencies(100);
    std::iota(latencies.begin(), latencies.end(), 1.0); // 1..100 ms, w kolejności rosnącej
    std::reverse(latencies.begin(), latencies.end());

    const auto summary = profiler::summarize_latencies(latencies);

    EXPECT_EQ(summary.count, 100u);
    EXPECT_DOUBLE_EQ(summary.mean_ms, 50.5);
    EXPECT_DOUBLE_EQ(summary.p50_ms, 50.0);
    EXPECT_DOUBLE_EQ(summary.p95_ms, 95.0);
    EXPECT_DOUBLE_EQ(summary.p99_ms, 99.0);
}

TEST(Summary, HandlesEmptyInput)
{
    std::vector<double> none;

    EXPECT_EQ(profiler::summarize_latencies(none).count, 0u);
}

TEST(CsvWriter, RoundTripsThroughGzip)
{
    const TempDir dir;
    {
        profiler::CsvWriter csv(dir.path() / "out", true, "a,b");
        for (int i = 0; i < 20000; ++i) // powyżej progu opróżniania bufora
        {
            csv.write("{},{}\n", i, i * 2);
        }
        csv.close();
    }

    const std::string content = read_gzip(dir.path() / "out.csv.gz");
    std::istringstream lines(content);
    std::string line;
    std::getline(lines, line);
    EXPECT_EQ(line, "a,b");
    int count = 0;
    while (std::getline(lines, line))
    {
        EXPECT_EQ(line, std::to_string(count) + "," + std::to_string(count * 2));
        ++count;
    }
    EXPECT_EQ(count, 20000);
}

TEST(CsvWriter, FailsForUnwritableLocation)
{
    EXPECT_THROW(profiler::CsvWriter("/nonexistent_dir/x", false, "a"), std::runtime_error);
}

TEST(RunExists, MatchesCompletedRunsByParametersIgnoringTimestamp)
{
    const TempDir dir;
    const profiler::RunParameters done{
        profiler::SchemaVariant::Nf2, profiler::Scenario::WriteTx, 4, 2.0, 1024, 1};
    auto other = done;
    other.threads = 8;
    auto other_repetition = done;
    other_repetition.repetition = 11;

    EXPECT_FALSE(profiler::run_exists(dir.path(), done));

    const auto id = profiler::make_run_id(done, std::chrono::system_clock::now());
    fs::create_directories(dir.path() / id);
    EXPECT_FALSE(profiler::run_exists(dir.path(), done)); // brak metadata.json = niekompletny

    std::ofstream(dir.path() / id / "metadata.json") << "{}";
    EXPECT_TRUE(profiler::run_exists(dir.path(), done));
    EXPECT_FALSE(profiler::run_exists(dir.path(), other));
    EXPECT_FALSE(profiler::run_exists(dir.path(), other_repetition));
}
