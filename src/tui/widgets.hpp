#pragma once

#include <algorithm>
#include <format>
#include <functional>
#include <memory>
#include <string>
#include <vector>

#include <ftxui/component/component.hpp>
#include <ftxui/component/event.hpp>
#include <ftxui/dom/elements.hpp>

namespace profiler::tui
{

using namespace ftxui;

// Jednoliniowe pole tekstowe (Enter nie wstawia nowej linii).
inline Component line_input(std::string* value, const std::string& placeholder)
{
    InputOption option;
    option.multiline = false;
    return Input(value, placeholder, option);
}

// Wiersz formularza: etykieta o stałej szerokości i pole.
inline Element field_row(const std::string& label, const Component& input, int label_width = 22,
                         int input_width = 26)
{
    return hbox({text(label) | size(WIDTH, EQUAL, label_width),
                 input->Render() | size(WIDTH, EQUAL, input_width)});
}

inline Element hint(const std::string& value)
{
    return text(value) | dim;
}

inline std::string format_rate(double ops)
{
    if (ops >= 10000)
    {
        return std::format("{:.1f} tys. op/s", ops / 1000.0);
    }
    return std::format("{:.0f} op/s", ops);
}

inline std::string format_time(double seconds)
{
    const auto total = static_cast<long long>(seconds);
    if (total < 3600)
    {
        return std::format("{}:{:02}", total / 60, total % 60);
    }
    return std::format("{}:{:02}:{:02}", total / 3600, (total / 60) % 60, total % 60);
}

} // namespace profiler::tui
