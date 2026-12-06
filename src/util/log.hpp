#pragma once

#include <format>
#include <functional>
#include <string>
#include <string_view>

namespace profiler::log
{

enum class Level
{
    Debug,
    Info,
    Warning,
    Error
};

void set_level(Level level) noexcept;
Level level() noexcept;

// Przekierowuje logi do funkcji (np. panelu w interfejsie) zamiast na stderr; pusta funkcja
// przywraca stderr. Funkcja jest wywoływana pod blokadą, więc nie może logować.
using Sink = std::function<void(Level, std::string_view)>;
void set_sink(Sink sink);

// Bezpieczne wątkowo; jedna linia na wywołanie, wypisywana na stderr.
void write(Level level, std::string_view message);

template <typename... Args> void debug(std::format_string<Args...> format, Args&&... args)
{
    if (level() <= Level::Debug)
    {
        write(Level::Debug, std::format(format, std::forward<Args>(args)...));
    }
}

template <typename... Args> void info(std::format_string<Args...> format, Args&&... args)
{
    if (level() <= Level::Info)
    {
        write(Level::Info, std::format(format, std::forward<Args>(args)...));
    }
}

template <typename... Args> void warning(std::format_string<Args...> format, Args&&... args)
{
    if (level() <= Level::Warning)
    {
        write(Level::Warning, std::format(format, std::forward<Args>(args)...));
    }
}

template <typename... Args> void error(std::format_string<Args...> format, Args&&... args)
{
    write(Level::Error, std::format(format, std::forward<Args>(args)...));
}

} // namespace profiler::log
