#pragma once

#include <atomic>
#include <functional>
#include <map>
#include <string>
#include <string_view>
#include <vector>

namespace profiler
{

struct ProcessOptions
{
    std::vector<std::string> argv;
    std::map<std::string, std::string> environment; // dodawane do środowiska procesu
    std::string working_directory;                  // puste = bieżący
    std::function<void(std::string_view)> on_line;  // każda linia stdout/stderr (bez '\n')
    const std::atomic<bool>* cancel = nullptr;      // gdy true: proces dostaje SIGTERM
};

struct ProcessResult
{
    int exit_code = -1;   // kod wyjścia lub 128 + numer sygnału
    bool started = false; // false, gdy nie udało się uruchomić programu
    bool cancelled = false;
};

// Uruchamia zewnętrzny program (docker, python), przekazuje jego wyjście linia po linii
// i czeka na zakończenie. Nie używa powłoki, więc argumenty nie wymagają cytowania.
ProcessResult run_process(const ProcessOptions& options);

} // namespace profiler
