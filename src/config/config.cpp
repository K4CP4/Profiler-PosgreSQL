#include "config/config.hpp"

#include <array>
#include <cstdlib>
#include <fstream>
#include <map>
#include <utility>

#include <nlohmann/json.hpp>

namespace profiler
{

namespace
{

using nlohmann::json;

template <typename Enum, std::size_t N>
using NameTable = std::array<std::pair<Enum, std::string_view>, N>;

constexpr NameTable<SchemaVariant, 3> kSchemaVariants{{
    {SchemaVariant::Nf1, "nf1"},
    {SchemaVariant::Nf2, "nf2"},
    {SchemaVariant::Nf3, "nf3"},
}};

constexpr NameTable<Scenario, 3> kScenarios{{
    {Scenario::JoinRead, "join_read"},
    {Scenario::WriteTx, "write_tx"},
    {Scenario::Analytical, "analytical"},
}};

template <typename Enum, std::size_t N>
std::string_view name_of(const NameTable<Enum, N>& table, Enum value) noexcept
{
    for (const auto& [key, name] : table)
    {
        if (key == value)
        {
            return name;
        }
    }
    return "unknown";
}

template <typename Enum, std::size_t N>
Enum value_of(const NameTable<Enum, N>& table, std::string_view name, std::string_view kind)
{
    for (const auto& [key, candidate] : table)
    {
        if (candidate == name)
        {
            return key;
        }
    }
    throw ConfigError("Nieznana wartość '" + std::string(name) + "' (" + std::string(kind) + ")");
}

const json& section(const json& parent, const char* key)
{
    const auto it = parent.find(key);
    if (it == parent.end() || !it->is_object())
    {
        throw ConfigError(std::string("Brak sekcji '") + key + "'");
    }
    return *it;
}

template <typename T> T get(const json& object, const char* key, const std::string& path)
{
    const auto it = object.find(key);
    if (it == object.end())
    {
        throw ConfigError("Brak pola '" + path + "." + key + "'");
    }
    try
    {
        return it->get<T>();
    }
    catch (const json::exception&)
    {
        throw ConfigError("Nieprawidłowy typ pola '" + path + "." + key + "'");
    }
}

template <typename T>
T get_or(const json& object, const char* key, const std::string& path, T fallback)
{
    return object.contains(key) ? get<T>(object, key, path) : fallback;
}

void require_positive(double value, const std::string& field)
{
    if (!(value > 0))
    {
        throw ConfigError("Pole '" + field + "' musi być dodatnie");
    }
}

template <typename T>
std::vector<T> positive_list(const json& object, const char* key, const std::string& path)
{
    auto values = get<std::vector<T>>(object, key, path);
    if (values.empty())
    {
        throw ConfigError("Lista '" + path + "." + key + "' nie może być pusta");
    }
    for (const T value : values)
    {
        require_positive(static_cast<double>(value), path + "." + key);
    }
    return values;
}

template <typename Enum, std::size_t N>
std::vector<Enum> enum_list(const json& object, const char* key, const std::string& path,
                            const NameTable<Enum, N>& table, std::string_view kind)
{
    std::vector<Enum> result;
    for (const auto& name : get<std::vector<std::string>>(object, key, path))
    {
        result.push_back(value_of(table, name, kind));
    }
    if (result.empty())
    {
        throw ConfigError("Lista '" + path + "." + key + "' nie może być pusta");
    }
    return result;
}

template <typename Enum, std::size_t N>
json enum_names(const std::vector<Enum>& values, const NameTable<Enum, N>& table)
{
    json result = json::array();
    for (const Enum value : values)
    {
        result.push_back(name_of(table, value));
    }
    return result;
}

} // namespace

std::string_view to_string(SchemaVariant value) noexcept
{
    return name_of(kSchemaVariants, value);
}
std::string_view to_string(Scenario value) noexcept
{
    return name_of(kScenarios, value);
}

Config parse_config(const json& document)
{
    if (!document.is_object())
    {
        throw ConfigError("Konfiguracja musi być obiektem JSON");
    }

    Config config;

    const json& experiment = section(document, "experiment");
    config.experiment.name = get<std::string>(experiment, "name", "experiment");
    if (config.experiment.name.empty())
    {
        throw ConfigError("Pole 'experiment.name' nie może być puste");
    }
    config.experiment.repetitions = get<int>(experiment, "repetitions", "experiment");
    config.experiment.warmup_seconds = get<int>(experiment, "warmup_seconds", "experiment");
    config.experiment.duration_seconds = get<int>(experiment, "duration_seconds", "experiment");
    config.experiment.cooldown_seconds =
        get_or<int>(experiment, "cooldown_seconds", "experiment", 0);
    config.experiment.seed = get_or<std::uint64_t>(experiment, "seed", "experiment", 0);
    require_positive(config.experiment.repetitions, "experiment.repetitions");
    require_positive(config.experiment.duration_seconds, "experiment.duration_seconds");
    if (config.experiment.warmup_seconds < 0 || config.experiment.cooldown_seconds < 0)
    {
        throw ConfigError("Czasy warm-up i cool-down nie mogą być ujemne");
    }

    const json& database = section(document, "database");
    config.database.conninfo_env =
        get_or<std::string>(database, "conninfo_env", "database", config.database.conninfo_env);

    const json& dataset = section(document, "dataset");
    config.dataset.scale = get<int>(dataset, "scale", "dataset");
    config.dataset.database =
        get_or<std::string>(dataset, "database", "dataset", config.dataset.database);
    require_positive(config.dataset.scale, "dataset.scale");

    const json& matrix = section(document, "matrix");
    config.matrix.schema_variant =
        enum_list(matrix, "schema_variant", "matrix", kSchemaVariants, "wariant schematu");
    config.matrix.threads = positive_list<int>(matrix, "threads", "matrix");
    config.matrix.cpu_limit = positive_list<double>(matrix, "cpu_limit", "matrix");
    config.matrix.memory_limit_mb = positive_list<int>(matrix, "memory_limit_mb", "matrix");
    config.matrix.scenario =
        enum_list(matrix, "scenario", "matrix", kScenarios, "scenariusz");

    const json& docker = section(document, "docker");
    config.docker.socket_path =
        get_or<std::string>(docker, "socket_path", "docker", config.docker.socket_path);
    config.docker.container_name = get<std::string>(docker, "container_name", "docker");
    if (config.docker.container_name.empty())
    {
        throw ConfigError("Pole 'docker.container_name' nie może być puste");
    }

    const json& monitoring = section(document, "monitoring");
    config.monitoring.interval_ms = get<int>(monitoring, "interval_ms", "monitoring");
    if (config.monitoring.interval_ms < 10)
    {
        throw ConfigError("Pole 'monitoring.interval_ms' musi wynosić co najmniej 10");
    }
    config.monitoring.enabled = get_or<bool>(monitoring, "enabled", "monitoring", true);

    const json& output = section(document, "output");
    config.output.raw_dir = get_or<std::string>(output, "raw_dir", "output", config.output.raw_dir);
    config.output.results_dir =
        get_or<std::string>(output, "results_dir", "output", config.output.results_dir);

    return config;
}

json to_json(const Config& config)
{
    return json{
        {"experiment",
         {{"name", config.experiment.name},
          {"repetitions", config.experiment.repetitions},
          {"warmup_seconds", config.experiment.warmup_seconds},
          {"duration_seconds", config.experiment.duration_seconds},
          {"cooldown_seconds", config.experiment.cooldown_seconds},
          {"seed", config.experiment.seed}}},
        {"database", {{"conninfo_env", config.database.conninfo_env}}},
        {"dataset", {{"database", config.dataset.database}, {"scale", config.dataset.scale}}},
        {"matrix",
         {{"schema_variant", enum_names(config.matrix.schema_variant, kSchemaVariants)},
          {"threads", config.matrix.threads},
          {"cpu_limit", config.matrix.cpu_limit},
          {"memory_limit_mb", config.matrix.memory_limit_mb},
          {"scenario", enum_names(config.matrix.scenario, kScenarios)}}},
        {"docker",
         {{"socket_path", config.docker.socket_path},
          {"container_name", config.docker.container_name}}},
        {"monitoring",
         {{"interval_ms", config.monitoring.interval_ms},
          {"enabled", config.monitoring.enabled}}},
        {"output",
         {{"raw_dir", config.output.raw_dir.string()},
          {"results_dir", config.output.results_dir.string()}}},
    };
}

void set_default_output(Config& config)
{
    config.output.raw_dir = experiment_dir(config.experiment.name) / "raw";
    config.output.results_dir = experiment_dir(config.experiment.name) / "report";
}

std::string conninfo_for_database(const std::string& conninfo, const std::string& database)
{
    // Późniejsze wystąpienie słowa kluczowego w ciągu połączenia nadpisuje wcześniejsze.
    return conninfo + " dbname='" + database + "'";
}

std::string conninfo_from_env_file(const std::filesystem::path& path)
{
    std::ifstream file(path);
    if (!file)
    {
        throw ConfigError("Nie można otworzyć pliku " + path.string());
    }

    std::map<std::string, std::string> values;
    for (std::string line; std::getline(file, line);)
    {
        const auto start = line.find_first_not_of(" \t");
        const auto eq = line.find('=');
        if (start == std::string::npos || line[start] == '#' || eq == std::string::npos)
        {
            continue;
        }
        std::string key = line.substr(start, eq - start);
        std::string value = line.substr(eq + 1);
        while (!value.empty() && (value.back() == '\r' || value.back() == ' '))
        {
            value.pop_back();
        }
        if (value.size() >= 2 && (value.front() == '"' || value.front() == '\'') &&
            value.back() == value.front())
        {
            value = value.substr(1, value.size() - 2);
        }
        values[key] = value;
    }

    for (const char* required : {"POSTGRES_USER", "POSTGRES_PASSWORD", "POSTGRES_DB"})
    {
        if (!values.contains(required))
        {
            throw ConfigError(std::string("Brak ") + required + " w " + path.string());
        }
    }

    const auto env_or = [](const char* name, const char* fallback)
    {
        const char* value = std::getenv(name);
        return std::string(value != nullptr && *value != '\0' ? value : fallback);
    };
    // Wartości w cudzysłowach: apostrof i backslash wymagają zabezpieczenia w conninfo libpq.
    const auto quote = [](const std::string& text)
    {
        std::string out = "'";
        for (const char c : text)
        {
            if (c == '\'' || c == '\\')
            {
                out += '\\';
            }
            out += c;
        }
        return out + "'";
    };
    return "host=" + env_or("PGHOST", "127.0.0.1") + " port=" + env_or("PGPORT", "5432") +
           " dbname=" + quote(values["POSTGRES_DB"]) + " user=" + quote(values["POSTGRES_USER"]) +
           " password=" + quote(values["POSTGRES_PASSWORD"]);
}

std::string resolve_conninfo(const DatabaseSettings& settings)
{
    const char* value = std::getenv(settings.conninfo_env.c_str());
    if (value != nullptr && *value != '\0')
    {
        return value;
    }
    if (std::filesystem::exists(".env"))
    {
        return conninfo_from_env_file(".env");
    }
    throw ConfigError("Brak zmiennej środowiskowej " + settings.conninfo_env +
                      " oraz pliku .env z parametrami połączenia");
}

} // namespace profiler
