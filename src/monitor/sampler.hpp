#pragma once

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#include <pqxx/pqxx>

#include "config/config.hpp"
#include "monitor/docker.hpp"

namespace profiler
{

// Wykonuje `tick()` ze stałą częstotliwością (nie z dryfem: kolejne terminy to start + k * okres)
// aż do żądania zatrzymania. Jeśli tick trwa dłużej niż okres, spóźnione terminy są pomijane
// i liczone jako `overruns`.
template <typename Tick>
std::uint64_t run_periodic(std::stop_token stop, std::chrono::nanoseconds period, Tick&& tick)
{
    std::mutex mutex;
    std::condition_variable_any wakeup;
    std::uint64_t overruns = 0;

    auto deadline = std::chrono::steady_clock::now();
    while (!stop.stop_requested())
    {
        tick();

        deadline += period;
        const auto now = std::chrono::steady_clock::now();
        while (deadline <= now)
        {
            deadline += period;
            ++overruns;
        }

        std::unique_lock lock(mutex);
        wakeup.wait_until(lock, stop, deadline, [] { return false; });
    }
    return overruns;
}

// Próbkuje zasoby kontenera przez Docker API w osobnym wątku. Próbki zawierają czas
// z zegara steady_now_ns(), czyli leżą na tej samej osi co rekordy generatora obciążenia.
class ResourceSampler
{
public:
    ResourceSampler(DockerSettings settings, std::chrono::milliseconds interval);
    ~ResourceSampler();

    ResourceSampler(const ResourceSampler&) = delete;
    ResourceSampler& operator=(const ResourceSampler&) = delete;

    // Sprawdza dostępność kontenera i uruchamia próbkowanie (pierwsza próbka natychmiast).
    void start();
    void stop();

    // Dwie ostatnie próbki (starsza, nowsza) do podglądu na żywo; bezpieczne w trakcie pracy.
    std::optional<std::pair<ResourceSample, ResourceSample>> latest_two() const;

    // Dostępne po stop().
    const std::vector<ResourceSample>& samples() const noexcept { return samples_; }
    std::uint64_t errors() const noexcept { return errors_; }
    std::uint64_t overruns() const noexcept { return overruns_; }
    // Czas procesora zużyty przez wątek próbkujący (do oceny narzutu); dostępne po stop().
    double cpu_seconds() const noexcept { return cpu_seconds_; }

private:
    void run(std::stop_token stop, DockerClient& client);

    DockerSettings settings_;
    double cpu_seconds_ = 0;
    mutable std::mutex latest_mutex_;
    std::optional<std::pair<ResourceSample, ResourceSample>> latest_;
    std::chrono::milliseconds interval_;
    std::vector<ResourceSample> samples_;
    std::atomic<std::uint64_t> errors_{0};
    std::atomic<std::uint64_t> overruns_{0};
    std::jthread thread_;
};

} // namespace profiler
