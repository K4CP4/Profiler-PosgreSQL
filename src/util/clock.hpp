#pragma once

#include <chrono>
#include <cstdint>
#include <ctime>

namespace profiler
{

// Wszystkie pomiary czasu w profilerze używają jednego zegara monotonicznego (nanosekundy).
// Dzięki temu zapytania i próbki zasobów z Docker API leżą na tej samej osi czasu (NF03).
inline std::int64_t steady_now_ns() noexcept
{
    return std::chrono::duration_cast<std::chrono::nanoseconds>(
               std::chrono::steady_clock::now().time_since_epoch())
        .count();
}

// Czas procesora zużyty dotąd przez bieżący wątek (sekundy); służy do oceny narzutu własnego.
inline double thread_cpu_seconds() noexcept
{
    timespec ts{};
    clock_gettime(CLOCK_THREAD_CPUTIME_ID, &ts);
    return static_cast<double>(ts.tv_sec) + static_cast<double>(ts.tv_nsec) * 1e-9;
}

// Para (zegar monotoniczny, zegar ścienny) odczytana w tej samej chwili; pozwala zamienić
// czas monotoniczny na czas UNIX, np. do porównania ze znacznikami czasu Docker API.
struct ClockAnchor
{
    std::int64_t steady_ns = 0;
    std::int64_t unix_ns = 0;

    static ClockAnchor capture() noexcept
    {
        ClockAnchor anchor;
        anchor.steady_ns = steady_now_ns();
        anchor.unix_ns = std::chrono::duration_cast<std::chrono::nanoseconds>(
                             std::chrono::system_clock::now().time_since_epoch())
                             .count();
        return anchor;
    }

};

} // namespace profiler
