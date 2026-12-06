#include "monitor/sampler.hpp"

#include <pqxx/pqxx>

#include "util/clock.hpp"
#include "util/log.hpp"

namespace profiler
{

ResourceSampler::ResourceSampler(DockerSettings settings, std::chrono::milliseconds interval)
    : settings_(std::move(settings)), interval_(interval)
{
}

ResourceSampler::~ResourceSampler()
{
    stop();
}

void ResourceSampler::start()
{
    auto client = std::make_shared<DockerClient>(settings_);
    const ContainerInfo info = client->inspect();
    if (!info.running)
    {
        throw HttpError("Kontener " + settings_.container_name + " nie działa");
    }

    samples_.reserve(4096);
    thread_ = std::jthread([this, client](std::stop_token stop) { run(stop, *client); });
}

void ResourceSampler::run(std::stop_token stop, DockerClient& client)
{
    const auto tick = [&]
    {
        try
        {
            samples_.push_back(client.sample());
            if (samples_.size() >= 2)
            {
                const std::lock_guard lock(latest_mutex_);
                latest_ = std::make_pair(samples_[samples_.size() - 2], samples_.back());
            }
        }
        catch (const std::exception& error)
        {
            ++errors_;
            log::debug("Błąd próbkowania Docker API: {}", error.what());
        }
    };
    overruns_ = run_periodic(stop, interval_, tick);
    cpu_seconds_ = thread_cpu_seconds();
}

std::optional<std::pair<ResourceSample, ResourceSample>> ResourceSampler::latest_two() const
{
    const std::lock_guard lock(latest_mutex_);
    return latest_;
}

void ResourceSampler::stop()
{
    if (thread_.joinable())
    {
        thread_.request_stop();
        thread_.join();
    }
}

} // namespace profiler
