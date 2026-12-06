#pragma once

#include <cstdint>
#include <random>
#include <string>
#include <utility>
#include <variant>
#include <vector>

#include <pqxx/pqxx>

#include "catalog/database_def.hpp"
#include "workload/session.hpp"

namespace profiler
{

// Rozkład operacji scenariusza: indeksy operacji bazy z wagami.
struct OperationMix
{
    std::vector<std::pair<std::size_t, int>> entries;

    static OperationMix for_scenario(const DatabaseDef& def, Scenario scenario);
    std::size_t pick(std::mt19937_64& rng) const;
};

using Value = std::variant<std::int64_t, double, std::string>;

// Jedno zapytanie operacji z już wylosowanymi parametrami.
struct BuiltStatement
{
    std::string query;
    pqxx::params params;
};

// Wykonuje operacje bazy w jednym wątku na jego własnej sesji. Parametry są losowane przed
// rozpoczęciem pomiaru czasu; mierzone jest tylko wykonanie zapytań.
class OperationExecutor
{
public:
    OperationExecutor(Session& session, const DatabaseDef& def, SchemaVariant variant, int scale,
                      int thread_index, std::uint64_t seed);

    Measurement execute(std::size_t operation);

    // Losuje parametry i buduje listę zapytań operacji (bez wykonywania).
    std::vector<BuiltStatement> build(std::size_t operation);

    std::mt19937_64& rng() noexcept { return rng_; }

private:
    Session& session_;
    const DatabaseDef& def_;
    SchemaVariant variant_;
    int scale_;
    std::mt19937_64 rng_;
    std::int64_t next_seq_;
};

// Usuwa wiersze utworzone przez operacje zapisu (zapytanie `cleanup` bazy) i odświeża statystyki
// tabel wariantu.
void cleanup_generated(const std::string& db_conninfo, const DatabaseDef& def, SchemaVariant variant);

} // namespace profiler
