#include <filesystem>
#include <iostream>
#include <string_view>

#include <unistd.h>

#include "tui/app.hpp"
#include "util/log.hpp"
#include "version.hpp"

int main(int argc, char** argv)
{
    if (argc > 1)
    {
        std::cout << "profiler " << profiler::version() << " - profiler wydajności PostgreSQL\n"
                  << "Użycie: profiler (bez argumentów, w terminalu, z katalogu projektu)\n";
        return std::string_view(argv[1]) == "--version" || std::string_view(argv[1]) == "--help" ? 0 : 2;
    }

    if (isatty(STDIN_FILENO) == 0 || isatty(STDOUT_FILENO) == 0)
    {
        std::cerr << "profiler wymaga terminala interaktywnego (stdin i stdout muszą być "
                     "terminalem).\n";
        return 1;
    }
    if (!std::filesystem::exists("bazy") || !std::filesystem::exists("python"))
    {
        std::cerr
            << "Uruchom program z katalogu projektu (tam, gdzie są katalogi bazy/ i python/).\n";
        return 1;
    }

    try
    {
        return profiler::tui::run_tui(std::filesystem::current_path());
    }
    catch (const std::exception& error)
    {
        std::cerr << "Błąd: " << error.what() << '\n';
        return 1;
    }
}
