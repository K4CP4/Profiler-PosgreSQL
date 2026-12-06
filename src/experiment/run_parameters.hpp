#pragma once

#include <chrono>
#include <string>
#include <vector>

#include <nlohmann/json_fwd.hpp>

#include "config/config.hpp"

namespace profiler
{

// Jedna komórka macierzy eksperymentu (jedno uruchomienie pomiarowe).
struct RunParameters
{
    SchemaVariant schema_variant = SchemaVariant::Nf3;
    Scenario scenario = Scenario::JoinRead;
    int threads = 1;
    double cpu_limit = 1.0;
    int memory_limit_mb = 1024;
    int repetition = 1; // numerowane od 1
    std::string database = "sklep"; // identyfikator badanej bazy
};

// Iloczyn kartezjański macierzy z konfiguracji razy liczba powtórzeń. Kolejność pętli
// (od zewnętrznej): wariant schematu, limit CPU, limit RAM, scenariusz, liczba wątków,
// powtórzenie. Dzięki temu kosztowne zmiany (przeładowanie schematu, restart kontenera)
// zdarzają się jak najrzadziej.
std::vector<RunParameters> expand_matrix(const Config& config);

// Część identyfikatora zależna tylko od parametrów, np. sklep-nf3-point_read-t8-c1-m1024-r1.
std::string make_run_key(const RunParameters& parameters);

// Identyfikator uruchomienia: znacznik czasu UTC + parametry, np.
// 20261129T154255Z-sklep-nf3-point_read-t8-c1-m1024-r1
std::string make_run_id(const RunParameters& parameters,
                        std::chrono::system_clock::time_point started_at);

nlohmann::json to_json(const RunParameters& parameters);

} // namespace profiler
