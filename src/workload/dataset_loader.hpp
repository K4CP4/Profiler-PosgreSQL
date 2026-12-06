#pragma once

#include <cstdint>
#include <map>
#include <optional>
#include <string>

#include "catalog/database_def.hpp"

namespace profiler::dataset
{

// Skala i ziarno zbioru danych. Ta sama para daje identyczną zawartość logiczną w każdym wariancie.
struct DatasetSpec
{
    int scale = 1;
    std::uint64_t seed = 0;

    bool operator==(const DatasetSpec&) const = default;
};

struct LoadOptions
{
    std::string conninfo; // połączenie z serwerem (baza z pliku .env); baza badana jest wybierana automatycznie
    const DatabaseDef* def = nullptr;
    SchemaVariant variant = SchemaVariant::Nf3;
    DatasetSpec spec;
};

struct LoadReport
{
    std::map<std::string, std::int64_t> row_counts; // tabela -> liczba wierszy
    double load_seconds = 0;
    double index_seconds = 0;
};

// Tworzy bazę `profiler_<id>` badanej bazy w serwerze, jeśli jeszcze nie istnieje.
void ensure_database(const std::string& conninfo, const DatabaseDef& def);

// Tworzy (jeśli trzeba) osobną bazę PostgreSQL badanej bazy, buduje w niej wariant od zera:
//   1. schemat 3NF + generator danych (dane.sql) - zawsze, jako źródło prawdy,
//   2. dla 1NF/2NF: schemat, zapełnienie z 3NF (populate.sql) i usunięcie pomocniczego 3NF,
//   3. indeksy wariantu i VACUUM ANALYZE.
// Dane powstają w całości po stronie serwera (generate_series), więc wszystkie warianty mają tę
// samą zawartość logiczną.
LoadReport load_dataset(const LoadOptions& options);

// Skala i ziarno, z którymi załadowano wariant (znacznik w komentarzu schematu); nullopt, gdy
// baza lub schemat nie istnieje albo nie został załadowany przez profiler.
std::optional<DatasetSpec> loaded_spec(const std::string& conninfo, const DatabaseDef& def,
                                       SchemaVariant variant);

// Liczba wierszy w każdej tabeli schematu wariantu (połączenie z bazą badanej bazy).
std::map<std::string, std::int64_t> count_rows(const std::string& db_conninfo, SchemaVariant variant);

// VACUUM (ANALYZE) wszystkich tabel schematu wariantu.
void analyze_schema(const std::string& db_conninfo, SchemaVariant variant);

} // namespace profiler::dataset
