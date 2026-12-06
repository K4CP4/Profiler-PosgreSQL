#pragma once

#include <filesystem>
#include <map>
#include <string>
#include <vector>

#include "app/campaign.hpp"

namespace profiler::app
{

// Interpreter Pythona projektu: .venv/bin/python w katalogu głównym, a gdy go nie ma, python3.
std::string python_executable(const std::filesystem::path& root);

// Zmienne PGHOST/PGPORT/PGUSER/PGPASSWORD/PGDATABASE z pliku .env (dla narzędzi zewnętrznych).
std::map<std::string, std::string> postgres_environment(const std::filesystem::path& env_file);

// Standardowa kampania: przebiegi z macierzy, a po nich analiza i raport PDF w Pythonie.
CampaignPlan make_standard_plan(const Config& config, bool resume,
                                const std::filesystem::path& root);

// Krok uruchamiający kontener PostgreSQL z limitami z pierwszego przebiegu planu (docker compose).
PostStep make_database_start_step(const std::filesystem::path& root, double cpus, int memory_mb);

// Ponowna analiza już zebranych danych (bez pomiarów): analiza i raport PDF.
CampaignPlan make_analysis_plan(const Config& config, const std::filesystem::path& root);
CampaignPlan make_overhead_analysis_plan(const std::filesystem::path& root);

// Tryby monitoringu porównywane w ocenie narzutu.
struct OverheadMode
{
    std::string id; // nazwa katalogu wyników
    std::string label;
    bool docker = false; // czy próbkowane są zasoby kontenera
    int interval_ms = 1000;
};
const std::vector<OverheadMode>& overhead_modes();

// Parametry oceny narzutu są stałe; struktura służy testom i planowaniu.
struct OverheadSettings
{
    std::string database = "sklep";
    SchemaVariant variant = SchemaVariant::Nf3;
    Scenario scenario = Scenario::JoinRead;
    int threads = 8;
    double cpu_limit = 2.0;
    int memory_limit_mb = 1024;
    int duration_seconds = 30;
    int warmup_seconds = 10;
    int repetitions = 5;
    int scale = 10;
    std::uint64_t seed = 42;
    bool with_pgbench = true;
};

// Ocena narzutu: to samo obciążenie w każdym trybie monitoringu (powtórzenia przeplatane
// rotacją trybów), opcjonalnie porównanie z pgbench, a na końcu raport narzutu.
CampaignPlan make_overhead_plan(const OverheadSettings& settings,
                                const std::filesystem::path& root);

} // namespace profiler::app
