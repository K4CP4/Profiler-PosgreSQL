#pragma once

#include <array>
#include <filesystem>
#include <optional>
#include <string>
#include <vector>

#include "config/config.hpp"

namespace profiler::app
{

// Wartości pól edytora konfiguracji w postaci tekstu (tak, jak widzi je użytkownik) i ich
// zamiana na Config z czytelnymi komunikatami o błędach. Nie zależy od biblioteki interfejsu.
struct ConfigDraft
{
    std::string name;
    std::string repetitions;
    std::string warmup_seconds;
    std::string duration_seconds;
    std::string cooldown_seconds;
    std::string seed;
    std::string scale;
    std::string database_id; // identyfikator badanej bazy (katalog bazy/<id>)

    std::array<bool, 3> variants{};  // nf1, nf2, nf3
    std::array<bool, 3> scenarios{}; // join_read, write_tx, analytical
    std::string threads;             // lista, np. "1, 4, 16"
    std::string cpu_limits;          // lista, np. "1, 2"
    std::string memory_limits_mb;    // lista, np. "1024"

    bool monitor = true;
    std::string interval_ms;
    bool resume = true; // pomiń przebiegi, które mają już wyniki

    // Pola poza edytorem, zachowywane przy zamianie tam i z powrotem.
    DockerSettings docker;
    DatabaseSettings database;

    static ConfigDraft from_config(const Config& config);

    struct Result
    {
        std::optional<Config> config;
        std::vector<std::string> errors; // puste, gdy config ma wartość
    };
    Result to_config() const;
};

// Podsumowanie planu: liczba przebiegów, rozbicie macierzy i szacowany czas.
struct PlanPreview
{
    std::size_t runs = 0;
    double estimated_seconds = 0;
    std::string breakdown; // "3 wariantów × 3 wątków × ... = 216"
    std::string duration_text;
};
PlanPreview preview_plan(const Config& config);

// Czas w postaci "2 h 05 min" / "14 min" / "45 s".
std::string format_duration(double seconds);

// Listy liczb rozdzielone przecinkami, średnikami lub spacjami; kropka jako separator
// dziesiętny. Rzucają ConfigError z komunikatem zawierającym nazwę pola.
std::vector<int> parse_int_list(const std::string& text, const std::string& field);
std::vector<double> parse_double_list(const std::string& text, const std::string& field);

} // namespace profiler::app
