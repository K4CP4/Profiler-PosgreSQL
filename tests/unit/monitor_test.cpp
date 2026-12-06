#include <gtest/gtest.h>

#include <atomic>
#include <chrono>
#include <fstream>
#include <thread>

#include <nlohmann/json.hpp>

#include "monitor/docker.hpp"
#include "monitor/http.hpp"
#include "monitor/sampler.hpp"

using namespace std::chrono_literals;

namespace
{

// Podaje odpowiedź parserowi po `step` bajtów, aby sprawdzić obsługę dowolnego podziału.
profiler::HttpResponse parse_in_pieces(const std::string& raw, std::size_t step)
{
    profiler::HttpResponseParser parser;
    for (std::size_t i = 0; i < raw.size() && !parser.done(); i += step)
    {
        parser.feed(std::string_view(raw).substr(i, step));
    }
    EXPECT_TRUE(parser.done());
    return parser.response();
}

} // namespace

TEST(HttpParser, ParsesContentLengthBodyRegardlessOfChunking)
{
    const std::string raw =
        "HTTP/1.1 200 OK\r\nContent-Type: application/json\r\ncontent-length: 11\r\n\r\n"
        "{\"a\":\"b c\"}";

    for (const std::size_t step : {1u, 3u, 7u, 1000u})
    {
        const auto response = parse_in_pieces(raw, step);
        EXPECT_EQ(response.status, 200);
        EXPECT_EQ(response.body, "{\"a\":\"b c\"}");
        EXPECT_EQ(response.headers.at("Content-Type"), "application/json");
        EXPECT_EQ(response.headers.at("CONTENT-LENGTH"), "11");
    }
}

TEST(HttpParser, ParsesChunkedBody)
{
    const std::string raw = "HTTP/1.1 200 OK\r\nTransfer-Encoding: chunked\r\n\r\n"
                            "5\r\nhello\r\n"
                            "A;ext=1\r\n, world!!!\r\n"
                            "0\r\n\r\n";

    for (const std::size_t step : {1u, 2u, 5u, 1000u})
    {
        EXPECT_EQ(parse_in_pieces(raw, step).body, "hello, world!!!");
    }
}

TEST(HttpParser, NoBodyForStatus204)
{
    const auto response = parse_in_pieces("HTTP/1.1 204 No Content\r\nServer: x\r\n\r\n", 4);

    EXPECT_EQ(response.status, 204);
    EXPECT_TRUE(response.body.empty());
}

TEST(HttpParser, ReadsBodyUntilCloseWhenLengthUnknown)
{
    profiler::HttpResponseParser parser;
    EXPECT_FALSE(parser.feed("HTTP/1.0 200 OK\r\n\r\npartial "));
    EXPECT_FALSE(parser.feed("data"));
    EXPECT_TRUE(parser.finish_on_eof());
    EXPECT_EQ(parser.response().body, "partial data");
}

TEST(HttpParser, RejectsMalformedInput)
{
    profiler::HttpResponseParser bad_status;
    EXPECT_THROW(bad_status.feed("garbage\r\n\r\n"), profiler::HttpError);

    profiler::HttpResponseParser bad_chunk;
    EXPECT_THROW(bad_chunk.feed("HTTP/1.1 200 OK\r\nTransfer-Encoding: chunked\r\n\r\nZZ\r\n"),
                 profiler::HttpError);
}

TEST(Docker, ParsesRfc3339WithNanoseconds)
{
    EXPECT_EQ(profiler::parse_rfc3339_ns("1970-01-01T00:00:01.5Z"), 1'500'000'000);
    EXPECT_EQ(profiler::parse_rfc3339_ns("2026-11-29T16:14:24.780729033Z"),
              1'795'968'864'780'729'033LL);
    EXPECT_THROW(profiler::parse_rfc3339_ns("not a date"), profiler::HttpError);
}

TEST(Docker, ParsesRealStatsSampleFromCgroupV2Host)
{
    std::ifstream file(std::string(PROFILER_SOURCE_DIR) + "/tests/docker_stats_one_shot.json");
    ASSERT_TRUE(file.good());
    const auto sample = profiler::parse_stats(nlohmann::json::parse(file));

    EXPECT_GT(sample.docker_read_unix_ns, 0);
    EXPECT_GT(sample.cpu_total_ns, 0);
    EXPECT_GT(sample.memory_usage_bytes, sample.memory_inactive_file_bytes);
    EXPECT_GT(sample.blkio_write_bytes, 0);
}

TEST(Docker, MissingSectionsYieldZeros)
{
    const auto sample = profiler::parse_stats(nlohmann::json::parse(
        R"({"read":"2026-01-01T00:00:00Z","blkio_stats":{"io_service_bytes_recursive":null}})"));

    EXPECT_EQ(sample.cpu_total_ns, 0);
    EXPECT_EQ(sample.blkio_read_bytes, 0);
}

TEST(Periodic, KeepsFixedRateAndStopsPromptly)
{
    std::atomic<int> ticks{0};
    std::stop_source source;
    const auto start = std::chrono::steady_clock::now();

    std::jthread worker([&]
                        { profiler::run_periodic(source.get_token(), 20ms, [&] { ++ticks; }); });
    std::this_thread::sleep_for(310ms);
    source.request_stop();
    worker.join();

    EXPECT_NEAR(ticks.load(), 16, 3); // tick natychmiast, potem co 20 ms
    EXPECT_LT(std::chrono::steady_clock::now() - start, 500ms);
}

TEST(Periodic, SkipsMissedDeadlinesInsteadOfBursting)
{
    std::stop_source source;
    int ticks = 0;

    const auto overruns =
        profiler::run_periodic(source.get_token(), 10ms,
                               [&]
                               {
                                   if (++ticks == 1)
                                   {
                                       std::this_thread::sleep_for(55ms); // trwa ponad 5 okresów
                                   }
                                   else
                                   {
                                       source.request_stop();
                                   }
                               });

    EXPECT_EQ(ticks, 2);
    EXPECT_GE(overruns, 4u);
}
