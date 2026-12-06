#include <gtest/gtest.h>

#include "test_support.hpp"

#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <thread>

#include "monitor/docker.hpp"
#include "monitor/sampler.hpp"

using namespace std::chrono_literals;

namespace
{

// Wymaga Dockera z kontenerem profiler-db (oraz PGCONNINFO dla statystyk PostgreSQL).
class DockerIntegration : public ::testing::Test
{
protected:
    void SetUp() override
    {
        settings.container_name = "profiler-db";
        if (!std::filesystem::exists(settings.socket_path))
        {
            GTEST_SKIP() << "Brak gniazda Docker";
        }
        try
        {
            profiler::DockerClient(settings).inspect();
        }
        catch (const std::exception& error)
        {
            GTEST_SKIP() << "Kontener niedostępny: " << error.what();
        }
    }

    profiler::DockerSettings settings;
};

} // namespace

TEST_F(DockerIntegration, InspectsContainerAndTakesSample)
{
    profiler::DockerClient client(settings);

    const auto info = client.inspect();
    EXPECT_TRUE(info.running);
    EXPECT_FALSE(info.id.empty());

    const auto first = client.sample();
    EXPECT_GT(first.cpu_total_ns, 0);
    EXPECT_GT(first.memory_usage_bytes, 0);
    EXPECT_GE(first.response_ns, first.request_ns);

    // Kolejne żądanie korzysta z utrzymywanego połączenia i daje nowszy odczyt.
    const auto second = client.sample();
    EXPECT_GE(second.docker_read_unix_ns, first.docker_read_unix_ns);
    EXPECT_GE(second.cpu_total_ns, first.cpu_total_ns);
}

TEST_F(DockerIntegration, UpdatesLimitsOfRunningContainer)
{
    profiler::DockerClient client(settings);
    const auto original = client.inspect();

    client.update_limits(1.5, 768LL * 1024 * 1024);
    const auto changed = client.inspect();
    EXPECT_DOUBLE_EQ(changed.cpus, 1.5);
    EXPECT_EQ(changed.memory_bytes, 768LL * 1024 * 1024);

    client.update_limits(original.cpus, original.memory_bytes);
    EXPECT_DOUBLE_EQ(client.inspect().cpus, original.cpus);
}

TEST_F(DockerIntegration, RejectsUnknownContainer)
{
    settings.container_name = "no-such-container-xyz";
    profiler::DockerClient client(settings);

    EXPECT_THROW(client.inspect(), profiler::HttpError);
}

TEST_F(DockerIntegration, SamplerCollectsRegularSamplesOnSteadyClock)
{
    profiler::ResourceSampler sampler(settings, 100ms);
    sampler.start();
    std::this_thread::sleep_for(1050ms);
    sampler.stop();

    const auto& samples = sampler.samples();
    EXPECT_NEAR(static_cast<int>(samples.size()), 11, 2);
    EXPECT_EQ(sampler.errors(), 0u);
    for (std::size_t i = 1; i < samples.size(); ++i)
    {
        EXPECT_GT(samples[i].request_ns, samples[i - 1].request_ns);
        EXPECT_GE(samples[i].docker_read_unix_ns, samples[i - 1].docker_read_unix_ns);
    }
}
