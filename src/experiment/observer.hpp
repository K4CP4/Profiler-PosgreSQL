#pragma once

#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

#include "experiment/run_parameters.hpp"
#include "experiment/summary.hpp"

namespace profiler
{

enum class RunStage
{
    PreparingData, // ładowanie lub weryfikacja danych wariantu
    SettingLimits, // zmiana limitów kontenera
    Settling,      // czyszczenie, CHECKPOINT, pauza
    Connecting,    // połączenia wątków obciążenia
    Running,       // obciążenie i próbkowanie
    Saving         // zapis wyników
};

// Chwilowy stan trwającego przebiegu (odświeżany kilka razy na sekundę).
struct LiveStats
{
    std::string phase; // "warm-up", "pomiar", "cool-down"
    double elapsed_s = 0;
    double total_s = 0;
    double ops_per_s = 0; // z ostatniego przedziału
    std::uint64_t operations = 0;
    std::uint64_t failed = 0;
    double cpu_cores = -1; // < 0: brak danych (próbkowanie wyłączone lub za wcześnie)
    double memory_mb = -1;
    double io_read_mb_s = -1;
    double io_write_mb_s = -1;
};

struct RunReport
{
    std::filesystem::path directory;
    std::uint64_t operations = 0; // wszystkie operacje przebiegu
    LatencySummary window;        // tylko okno pomiarowe, tylko operacje udane
    std::uint64_t window_failed = 0;
    double throughput_ops = 0; // udane operacje okna na sekundę
};

struct CampaignSummary
{
    int completed = 0;
    int skipped = 0;
    int failed = 0;
    bool cancelled = false;
};

// Odbiornik zdarzeń orkiestratora (np. interfejs użytkownika). Metody są wywoływane z wątku
// orkiestratora i nie powinny blokować.
class RunObserver
{
public:
    virtual ~RunObserver() = default;

    virtual void on_campaign_start(const std::vector<RunParameters>&) {}
    virtual void on_run_start(std::size_t /*index*/, std::size_t /*total*/, const RunParameters&) {}
    virtual void on_stage(RunStage, const std::string& /*detail*/) {}
    virtual void on_live(const LiveStats&) {}
    virtual void on_run_finished(std::size_t /*index*/, const RunParameters&, const RunReport&) {}
    virtual void on_run_skipped(std::size_t /*index*/, const RunParameters&) {}
    virtual void on_run_failed(std::size_t /*index*/, const RunParameters&,
                               const std::string& /*message*/)
    {
    }
    virtual void on_campaign_end(const CampaignSummary&) {}
};

} // namespace profiler
