#include "util/log.hpp"

#include <atomic>
#include <chrono>
#include <cstdio>
#include <ctime>
#include <mutex>

namespace profiler::log
{

namespace
{

std::atomic<Level> g_level{Level::Info};
std::mutex g_write_mutex;
Sink g_sink;

const char* label(Level level) noexcept
{
    switch (level)
    {
    case Level::Debug:
        return "DEBUG";
    case Level::Info:
        return "INFO ";
    case Level::Warning:
        return "WARN ";
    case Level::Error:
        return "ERROR";
    }
    return "?";
}

} // namespace

void set_level(Level level) noexcept
{
    g_level.store(level, std::memory_order_relaxed);
}

Level level() noexcept
{
    return g_level.load(std::memory_order_relaxed);
}

void set_sink(Sink sink)
{
    const std::lock_guard lock(g_write_mutex);
    g_sink = std::move(sink);
}

void write(Level level, std::string_view message)
{
    const auto now = std::chrono::system_clock::now();
    const std::time_t seconds = std::chrono::system_clock::to_time_t(now);
    const auto millis =
        std::chrono::duration_cast<std::chrono::milliseconds>(now.time_since_epoch()).count() %
        1000;

    std::tm local{};
    localtime_r(&seconds, &local);
    char stamp[24];
    std::strftime(stamp, sizeof stamp, "%H:%M:%S", &local);

    const std::lock_guard lock(g_write_mutex);
    if (g_sink)
    {
        g_sink(level, message);
        return;
    }
    std::fprintf(stderr, "%s.%03d [%s] %.*s\n", stamp, static_cast<int>(millis), label(level),
                 static_cast<int>(message.size()), message.data());
}

} // namespace profiler::log
