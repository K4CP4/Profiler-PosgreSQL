#include "app/draft.hpp"

#include <algorithm>
#include <cctype>
#include <charconv>
#include <cmath>
#include <format>
#include <fstream>
#include <sstream>

#include <nlohmann/json.hpp>

#include "experiment/run_parameters.hpp"

namespace profiler::app
{

namespace
{

constexpr std::array<SchemaVariant, 3> kVariants{SchemaVariant::Nf1, SchemaVariant::Nf2,
                                                 SchemaVariant::Nf3};
constexpr std::array<Scenario, 3> kScenarios{Scenario::JoinRead, Scenario::WriteTx,
                                             Scenario::Analytical};

std::vector<std::string> tokens(const std::string& text)
{
    std::vector<std::string> out;
    std::string current;
    for (const char c : text)
    {
        if (c == ',' || c == ';' || std::isspace(static_cast<unsigned char>(c)))
        {
            if (!current.empty())
            {
                out.push_back(std::move(current));
                current.clear();
            }
        }
        else
        {
            current += c;
        }
    }
    if (!current.empty())
    {
        out.push_back(std::move(current));
    }
    return out;
}

template <typename T> T parse_number(const std::string& text, const std::string& field)
{
    T value{};
    const auto [ptr, ec] = std::from_chars(text.data(), text.data() + text.size(), value);
    if (ec != std::errc{} || ptr != text.data() + text.size())
    {
        throw ConfigError(field + ": '" + text + "' nie jest poprawną liczbą");
    }
    return value;
}

std::string join_ints(const std::vector<int>& values)
{
    std::string out;
    for (const int v : values)
    {
        out += (out.empty() ? "" : ", ") + std::to_string(v);
    }
    return out;
}

std::string join_doubles(const std::vector<double>& values)
{
    std::string out;
    for (const double v : values)
    {
        out += (out.empty() ? "" : ", ") + std::format("{:g}", v);
    }
    return out;
}

template <typename T>
void collect(std::vector<std::string>& errors, const std::string& field, T&& parse, auto& target)
{
    try
    {
        target = parse();
    }
    catch (const ConfigError& error)
    {
        errors.emplace_back(error.what());
    }
    (void)field;
}

} // namespace

std::vector<int> parse_int_list(const std::string& text, const std::string& field)
{
    std::vector<int> values;
    for (const std::string& token : tokens(text))
    {
        const int value = parse_number<int>(token, field);
        if (value <= 0)
        {
            throw ConfigError(field + ": wartości muszą być dodatnie (podano " + token + ")");
        }
        values.push_back(value);
    }
    if (values.empty())
    {
        throw ConfigError(field + ": podaj co najmniej jedną wartość");
    }
    return values;
}

std::vector<double> parse_double_list(const std::string& text, const std::string& field)
{
    std::vector<double> values;
    for (const std::string& token : tokens(text))
    {
        const double value = parse_number<double>(token, field);
        if (!(value > 0))
        {
            throw ConfigError(field + ": wartości muszą być dodatnie (podano " + token + ")");
        }
        values.push_back(value);
    }
    if (values.empty())
    {
        throw ConfigError(field + ": podaj co najmniej jedną wartość");
    }
    return values;
}

ConfigDraft ConfigDraft::from_config(const Config& config)
{
    ConfigDraft draft;
    draft.name = config.experiment.name;
    draft.repetitions = std::to_string(config.experiment.repetitions);
    draft.warmup_seconds = std::to_string(config.experiment.warmup_seconds);
    draft.duration_seconds = std::to_string(config.experiment.duration_seconds);
    draft.cooldown_seconds = std::to_string(config.experiment.cooldown_seconds);
    draft.seed = std::to_string(config.experiment.seed);
    draft.scale = std::to_string(config.dataset.scale);
    draft.database_id = config.dataset.database;

    for (std::size_t i = 0; i < kVariants.size(); ++i)
    {
        draft.variants[i] = std::ranges::find(config.matrix.schema_variant, kVariants[i]) !=
                            config.matrix.schema_variant.end();
    }
    for (std::size_t i = 0; i < kScenarios.size(); ++i)
    {
        draft.scenarios[i] = std::ranges::find(config.matrix.scenario, kScenarios[i]) !=
                             config.matrix.scenario.end();
    }
    draft.threads = join_ints(config.matrix.threads);
    draft.cpu_limits = join_doubles(config.matrix.cpu_limit);
    draft.memory_limits_mb = join_ints(config.matrix.memory_limit_mb);

    draft.monitor = config.monitoring.enabled;
    draft.interval_ms = std::to_string(config.monitoring.interval_ms);
    draft.docker = config.docker;
    draft.database = config.database;
    return draft;
}

ConfigDraft::Result ConfigDraft::to_config() const
{
    Result result;
    auto& errors = result.errors;
    Config config;

    const auto integer = [&](const std::string& text, const std::string& field, int minimum)
    {
        try
        {
            const int value = parse_number<int>(text, field);
            if (value < minimum)
            {
                throw ConfigError(field + ": wartość musi wynosić co najmniej " +
                                  std::to_string(minimum));
            }
            return value;
        }
        catch (const ConfigError& error)
        {
            errors.emplace_back(error.what());
            return minimum;
        }
    };

    if (name.empty() ||
        !std::ranges::all_of(
            name, [](char c)
            { return std::isalnum(static_cast<unsigned char>(c)) || c == '_' || c == '-'; }))
    {
        errors.emplace_back("Nazwa: tylko litery, cyfry, '_' i '-' (służy do nazwy katalogów)");
    }
    config.experiment.name = name;
    config.experiment.repetitions = integer(repetitions, "Powtórzenia", 1);
    config.experiment.warmup_seconds = integer(warmup_seconds, "Rozgrzewka [s]", 0);
    config.experiment.duration_seconds = integer(duration_seconds, "Czas pomiaru [s]", 1);
    config.experiment.cooldown_seconds = integer(cooldown_seconds, "Wygaszanie [s]", 0);
    config.experiment.seed = static_cast<std::uint64_t>(integer(seed, "Ziarno", 0));
    config.dataset.scale = integer(scale, "Skala danych", 1);
    config.dataset.database = database_id;
    config.monitoring.interval_ms = integer(interval_ms, "Interwał próbkowania [ms]", 10);

    for (std::size_t i = 0; i < kVariants.size(); ++i)
    {
        if (variants[i])
        {
            config.matrix.schema_variant.push_back(kVariants[i]);
        }
    }
    if (config.matrix.schema_variant.empty())
    {
        errors.emplace_back("Warianty schematu: zaznacz co najmniej jeden");
    }
    for (std::size_t i = 0; i < kScenarios.size(); ++i)
    {
        if (scenarios[i])
        {
            config.matrix.scenario.push_back(kScenarios[i]);
        }
    }
    if (config.matrix.scenario.empty())
    {
        errors.emplace_back("Scenariusze: zaznacz co najmniej jeden");
    }

    collect(
        errors, "Wątki", [&] { return parse_int_list(threads, "Wątki"); }, config.matrix.threads);
    collect(
        errors, "CPU", [&] { return parse_double_list(cpu_limits, "Limity CPU"); },
        config.matrix.cpu_limit);
    collect(
        errors, "RAM", [&] { return parse_int_list(memory_limits_mb, "Limity RAM [MB]"); },
        config.matrix.memory_limit_mb);

    config.docker = docker;
    config.database = database;
    config.monitoring.enabled = monitor;
    set_default_output(config);

    if (!errors.empty())
    {
        return result;
    }
    try
    {
        // Ta sama walidacja, której używa wczytywanie konfiguracji z pliku.
        result.config = parse_config(to_json(config));
    }
    catch (const ConfigError& error)
    {
        errors.emplace_back(error.what());
    }
    return result;
}

std::string format_duration(double seconds)
{
    const auto total = static_cast<long long>(std::llround(seconds));
    if (total < 60)
    {
        return std::format("{} s", total);
    }
    if (total < 3600)
    {
        return std::format("{} min", (total + 30) / 60);
    }
    const long long minutes = (total + 30) / 60;
    return std::format("{} h {:02} min", minutes / 60, minutes % 60);
}

PlanPreview preview_plan(const Config& config)
{
    PlanPreview plan;
    const auto runs = expand_matrix(config);
    plan.runs = runs.size();

    const auto& m = config.matrix;
    plan.breakdown = std::format(
        "{} wariantów × {} CPU × {} RAM × {} scenariuszy × {} wątków × {} powtórzeń = {}",
        m.schema_variant.size(), m.cpu_limit.size(), m.memory_limit_mb.size(), m.scenario.size(),
        m.threads.size(), config.experiment.repetitions, runs.size());

    // Przebieg = rozgrzewka + pomiar + wygaszanie + przygotowanie (czyszczenie, połączenia, zapis);
    // dodatkowo ładowanie danych przy każdej zmianie wariantu.
    constexpr double kPerRunOverhead = 3 /*settle*/ + 5;
    const double per_run = config.experiment.warmup_seconds + config.experiment.duration_seconds +
                           config.experiment.cooldown_seconds + kPerRunOverhead;
    const double load =
        static_cast<double>(m.schema_variant.size()) * (2.0 + 1.5 * config.dataset.scale);
    plan.estimated_seconds = static_cast<double>(runs.size()) * per_run + load;
    plan.duration_text = format_duration(plan.estimated_seconds);
    return plan;
}

} // namespace profiler::app
