#include "monitor/docker.hpp"

#include <cmath>
#include <ctime>

#include <nlohmann/json.hpp>

#include "util/clock.hpp"

namespace profiler
{

namespace
{

using nlohmann::json;

std::int64_t int_at(const json& object, const char* key)
{
    const auto it = object.find(key);
    if (it == object.end() || !it->is_number())
    {
        return 0;
    }
    // Wartości rzędu 2^64 (np. brak limitu) nie mieszczą się w int64; traktujemy je jako 0.
    return it->is_number_unsigned() && it->get<std::uint64_t>() > INT64_MAX
               ? 0
               : it->get<std::int64_t>();
}

const json& child(const json& object, const char* key)
{
    static const json empty = json::object();
    const auto it = object.find(key);
    return it != object.end() && it->is_object() ? *it : empty;
}

std::string checked_body(const HttpResponse& response, const char* what)
{
    if (response.status < 200 || response.status >= 300)
    {
        throw HttpError(std::string(what) + ": HTTP " + std::to_string(response.status) + " " +
                        response.body);
    }
    return response.body;
}

} // namespace

std::int64_t parse_rfc3339_ns(std::string_view text)
{
    std::tm tm{};
    const std::string copy(text);
    const char* end = strptime(copy.c_str(), "%Y-%m-%dT%H:%M:%S", &tm);
    if (end == nullptr)
    {
        throw HttpError("Niepoprawny znacznik czasu: " + copy);
    }

    std::int64_t fraction_ns = 0;
    if (*end == '.')
    {
        int digits = 0;
        ++end;
        while (*end >= '0' && *end <= '9')
        {
            if (digits < 9)
            {
                fraction_ns = fraction_ns * 10 + (*end - '0');
                ++digits;
            }
            ++end;
        }
        for (; digits < 9; ++digits)
        {
            fraction_ns *= 10;
        }
    }
    return static_cast<std::int64_t>(timegm(&tm)) * 1'000'000'000LL + fraction_ns;
}

ResourceSample parse_stats(const json& stats)
{
    ResourceSample sample;

    if (const auto read = stats.find("read"); read != stats.end() && read->is_string())
    {
        sample.docker_read_unix_ns = parse_rfc3339_ns(read->get<std::string>());
    }

    const json& cpu = child(stats, "cpu_stats");
    const json& usage = child(cpu, "cpu_usage");
    sample.cpu_total_ns = int_at(usage, "total_usage");

    const json& memory = child(stats, "memory_stats");
    sample.memory_usage_bytes = int_at(memory, "usage");
    sample.memory_inactive_file_bytes = int_at(child(memory, "stats"), "inactive_file");

    const json& blkio = child(stats, "blkio_stats");
    if (const auto it = blkio.find("io_service_bytes_recursive");
        it != blkio.end() && it->is_array())
    {
        for (const json& entry : *it)
        {
            const std::string op = entry.value("op", "");
            if (op == "read" || op == "Read")
            {
                sample.blkio_read_bytes += int_at(entry, "value");
            }
            else if (op == "write" || op == "Write")
            {
                sample.blkio_write_bytes += int_at(entry, "value");
            }
        }
    }

    return sample;
}

DockerClient::DockerClient(const DockerSettings& settings)
    : container_(settings.container_name), http_(settings.socket_path)
{
}

ContainerInfo DockerClient::inspect()
{
    const auto body = checked_body(http_.get("/containers/" + container_ + "/json"), "inspect");
    const json document = json::parse(body);
    const json& host = child(document, "HostConfig");

    ContainerInfo info;
    info.id = document.value("Id", "");
    info.running = child(document, "State").value("Running", false);
    info.cpus = static_cast<double>(int_at(host, "NanoCpus")) / 1e9;
    info.memory_bytes = int_at(host, "Memory");
    return info;
}

std::string DockerClient::server_version()
{
    const json document = json::parse(checked_body(http_.get("/version"), "version"));
    return "Docker " + document.value("Version", "?") + " (API " +
           document.value("ApiVersion", "?") + ")";
}

ResourceSample DockerClient::sample()
{
    const std::int64_t request_ns = steady_now_ns();
    const HttpResponse response =
        http_.get("/containers/" + container_ + "/stats?stream=false&one-shot=true");
    const std::int64_t response_ns = steady_now_ns();

    ResourceSample sample = parse_stats(json::parse(checked_body(response, "stats")));
    sample.request_ns = request_ns;
    sample.response_ns = response_ns;
    return sample;
}

void DockerClient::update_limits(double cpus, std::int64_t memory_bytes)
{
    const json body = {{"NanoCpus", static_cast<std::int64_t>(std::llround(cpus * 1e9))},
                       {"Memory", memory_bytes},
                       {"MemorySwap", memory_bytes}};
    checked_body(http_.post("/containers/" + container_ + "/update", body.dump()), "update");
}

} // namespace profiler
