#pragma once

#include <cstdint>
#include <filesystem>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

#include <nlohmann/json_fwd.hpp>

namespace profiler
{

class ConfigError : public std::runtime_error
{
public:
    using std::runtime_error::runtime_error;
};

enum class SchemaVariant
{
    Nf1, // tabela płaska
    Nf2, // częściowa normalizacja
    Nf3  // pełna normalizacja
};

// Rodzaj wykonywanych operacji: krótkie odczyty z łączeniem tabel i transakcje zapisu (profil OLTP)
// albo zapytania agregujące (profil OLAP).
enum class Scenario
{
    JoinRead,
    WriteTx,
    Analytical
};

std::string_view to_string(SchemaVariant value) noexcept;
std::string_view to_string(Scenario value) noexcept;


struct ExperimentSettings
{
    std::string name;
    int repetitions = 1;
    int warmup_seconds = 0;
    int duration_seconds = 0;
    int cooldown_seconds = 0;
    std::uint64_t seed = 0;
};

struct DatabaseSettings
{
    std::string conninfo_env = "PGCONNINFO";
};

struct DatasetSettings
{
    std::string database = "sklep"; // identyfikator badanej bazy (katalog w bazy/)
    int scale = 1;
};

struct MatrixSettings
{
    std::vector<SchemaVariant> schema_variant;
    std::vector<int> threads;
    std::vector<double> cpu_limit;
    std::vector<int> memory_limit_mb;
    std::vector<Scenario> scenario;
};

struct DockerSettings
{
    std::string socket_path = "/var/run/docker.sock";
    std::string container_name;
};

struct MonitoringSettings
{
    int interval_ms = 1000;
    bool enabled = true; // false: bez próbkowania zasobów kontenera (tryb odniesienia w ocenie narzutu)
};

struct OutputSettings
{
    std::filesystem::path raw_dir = "wyniki/eksperyment/raw";
    std::filesystem::path results_dir = "wyniki/eksperyment/report";
};

struct Config
{
    ExperimentSettings experiment;
    DatabaseSettings database;
    DatasetSettings dataset;
    MatrixSettings matrix;
    DockerSettings docker;
    MonitoringSettings monitoring;
    OutputSettings output;
};

// Parsuje i waliduje konfigurację; rzuca ConfigError z opisem pierwszego znalezionego błędu.
Config parse_config(const nlohmann::json& document);

nlohmann::json to_json(const Config& config);

// Układ wyników jednego eksperymentu: wyniki/<nazwa>/{raw,processed,report}.
inline std::filesystem::path experiment_dir(const std::string& name)
{
    return std::filesystem::path("wyniki") / name;
}
inline std::filesystem::path processed_dir(const std::filesystem::path& raw_dir)
{
    return raw_dir.parent_path() / "processed";
}
void set_default_output(Config& config);

// Buduje parametry połączenia z pliku .env (POSTGRES_USER, POSTGRES_PASSWORD, POSTGRES_DB;
// host i port: 127.0.0.1:5432 lub PGHOST/PGPORT). Rzuca ConfigError, gdy pliku lub zmiennych brak.
std::string conninfo_from_env_file(const std::filesystem::path& path);

// Parametry połączenia z wybraną bazą PostgreSQL (nadpisuje dbname z `conninfo`).
std::string conninfo_for_database(const std::string& conninfo, const std::string& database);

// Zwraca wartość zmiennej środowiskowej wskazanej w konfiguracji, a gdy jej nie ma, buduje
// parametry z pliku .env w bieżącym katalogu; rzuca ConfigError, gdy nie ma żadnego źródła.
std::string resolve_conninfo(const DatabaseSettings& settings);

} // namespace profiler
