#pragma once

#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

#include <nlohmann/json.hpp>

#include "experiment/run_parameters.hpp"
#include "monitor/docker.hpp"
#include "monitor/sampler.hpp"
#include "util/clock.hpp"
#include "workload/dataset_loader.hpp"
#include "workload/runner.hpp"

namespace profiler
{

// Granice faz na osi czasu steady_now_ns() (nanosekundy zegara monotonicznego).
struct PhaseBounds
{
    std::int64_t release_ns = 0;     // start wszystkich wątków (początek warm-up)
    std::int64_t warmup_end_ns = 0;  // początek okna pomiarowego
    std::int64_t measure_end_ns = 0; // koniec okna pomiarowego (początek cool-down)
    std::int64_t end_ns = 0;         // koniec cool-down
};

// Zużycie zasobów przez sam profiler w trakcie przebiegu (narzut własny).
struct ProfilerUsage
{
    double wall_seconds = 0;       // od release do końca przebiegu
    double process_user_cpu_s = 0; // getrusage(RUSAGE_SELF), przyrost w przebiegu
    double process_system_cpu_s = 0;
    double workload_threads_cpu_s = 0; // wątki robocze (generator obciążenia)
    double docker_sampler_cpu_s = 0;   // wątek próbkujący Docker API
    std::int64_t max_rss_kb = 0;       // szczytowa pamięć rezydentna procesu
};

struct RunMetadata
{
    std::string run_id;
    std::string experiment;
    RunParameters parameters;
    dataset::DatasetSpec dataset;
    struct DatabaseInfo
    {
        std::string id;
        std::string title;
    } database;
    std::vector<std::string> operation_names; // nazwy operacji wg indeksów w rekordach
    std::string started_at_utc;
    std::string finished_at_utc;
    ClockAnchor anchor;
    PhaseBounds phases;
    int monitoring_interval_ms = 0;
    ContainerInfo container;
    std::string postgres_version;
    std::string docker_version;
    nlohmann::json environment;
    nlohmann::json config;
    std::uint64_t docker_errors = 0;
    std::uint64_t docker_overruns = 0;
    ProfilerUsage profiler_usage;
};

struct RunData
{
    const RunMetadata& metadata;
    const WorkloadRunner& workload;
    const std::vector<ResourceSample>& resources;
};

struct WrittenRun
{
    std::filesystem::path directory;
    std::uint64_t operations = 0;
};

// Zapisuje wyniki jednego przebiegu do `raw_dir/<run_id>/`:
//   metadata.json   - parametry, konfiguracja, granice faz, środowisko, podsumowanie
//   queries.csv(.gz)   - jeden wiersz na operację (wątek, operacja, start, czas, liczba wierszy, wynik)
//   resources.csv(.gz) - próbki zasobów kontenera z Docker API
// Wszystkie czasy *_ns w plikach CSV są liczone od PhaseBounds::release_ns. Zapis idzie do
// katalogu tymczasowego, który jest zmieniany na docelowy dopiero po zapisaniu wszystkiego, więc
// niedokończony przebieg nie wygląda na kompletny.
WrittenRun write_run(const std::filesystem::path& raw_dir, const RunData& data, bool gzip = true);

// Czy w `raw_dir` istnieje ukończony przebieg o podanych parametrach (dowolny znacznik czasu).
bool run_exists(const std::filesystem::path& raw_dir, const RunParameters& parameters);

} // namespace profiler
