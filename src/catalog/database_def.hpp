#pragma once

#include <array>
#include <cstdint>
#include <filesystem>
#include <map>
#include <set>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

#include "config/config.hpp"

namespace profiler
{

class CatalogError : public std::runtime_error
{
public:
    using std::runtime_error::runtime_error;
};

// Identyfikatory wierszy tworzonych przez obciążenie zaczynają się od tej wartości, dzięki czemu
// zapytanie `cleanup` bazy może je usunąć bez ruszania danych bazowych.
constexpr std::int64_t kGeneratedBase = 1'000'000'000;
constexpr std::int64_t kGeneratedPerThread = 100'000'000;

enum class GenKind
{
    Int,    // liczba całkowita z przedziału [min, max]
    Float,  // liczba zmiennoprzecinkowa z przedziału [min, max]
    Text,   // tekst z liczby całkowitej według formatu, np. "Category-%02d"
    Choice, // jedna z wartości listy
    Date,   // losowy dzień od `from` (początek przedziału) w ciągu `days` dni
    Seq     // unikalny, rosnący identyfikator (od kGeneratedBase, osobny zakres dla każdego wątku)
};

// Granica przedziału: liczba albo nazwa rozmiaru z sekcji "sizes" (liczba wierszy).
struct Bound
{
    bool is_size = false;
    std::int64_t value = 0;
    std::string size;
};

// Opis losowo generowanego parametru operacji.
struct GenSpec
{
    GenKind kind = GenKind::Int;
    Bound min;
    Bound max;
    double float_min = 0;
    double float_max = 0;
    std::string format;
    std::vector<std::string> values;
    std::string from;
    int days = 0;
    bool is_list = false; // zmienna-lista: `count` elementów, opcjonalnie posortowanych rosnąco
    int count_min = 1;
    int count_max = 1;
    bool sorted = false;
};

// Argument kroku: odwołanie do zmiennej ("$nazwa", "$index") albo generator wartości.
struct Arg
{
    bool is_ref = false;
    std::string ref;
    GenSpec gen;
};

struct Step
{
    std::string query; // nazwa zapytania z queries.sql; pusta dla pętli
    std::vector<Arg> args;
    std::string foreach_list; // zmienna-lista, po której iterować
    std::string item_name;    // nazwa zmiennej elementu pętli
    std::vector<Step> body;
};

struct Operation
{
    std::string name;
    bool write = false; // wykonywana w jednej transakcji z zatwierdzeniem
    std::map<std::string, GenSpec> vars;
    std::array<std::vector<Step>, 3> steps; // wg SchemaVariant (Nf1, Nf2, Nf3)
};

// Rozmiar tabeli: stała albo liczba na jednostkę skali ("1000*scale").
struct SizeFormula
{
    std::int64_t base = 0;
    bool scaled = false;
};

// Pełna definicja badanej bazy: opis, rozmiary, operacje i scenariusze (baza.json) oraz zapytania
// każdego wariantu normalizacji (<wariant>/queries.sql). Pozostałe skrypty (schematy, dane,
// indeksy) są czytane przy ładowaniu danych.
struct DatabaseDef
{
    std::string id;
    std::string title;
    std::string description;
    std::filesystem::path dir;
    std::map<std::string, SizeFormula> sizes;
    std::vector<Operation> operations;
    std::array<std::vector<std::pair<std::size_t, int>>, 3> mixes; // wg Scenario: (operacja, waga)
    std::array<std::map<std::string, std::string>, 3> queries;     // wg SchemaVariant

    // Nazwa bazy w PostgreSQL (każda badana baza ma własną, oddzielną bazę).
    std::string database_name() const { return "profiler_" + id; }

    std::int64_t size(const std::string& name, int scale) const;

    // Podstawienia do skryptów SQL: {scale}, {seed}, {generated_base} i każdy rozmiar.
    std::map<std::string, std::string> tokens(int scale, std::uint64_t seed) const;

    std::filesystem::path variant_dir(SchemaVariant variant) const;
    std::string read_sql(SchemaVariant variant, const std::string& file) const; // "schema.sql" itd.
    std::string read_data_script() const;                                       // dane.sql

    const std::vector<std::pair<std::size_t, int>>& mix(Scenario scenario) const;
    std::set<std::string> queries_used(SchemaVariant variant, Scenario scenario) const;
};

struct Catalog
{
    std::vector<DatabaseDef> databases;
    std::vector<std::string> errors; // niepoprawne definicje (baza jest pomijana)

    const DatabaseDef* find(const std::string& id) const;
};

// Zapytania w formacie "-- name: <nazwa>" (nazwa -> tekst SQL bez komentarzy).
std::map<std::string, std::string> parse_queries(const std::string& content);

// Podstawia {nazwa} z `tokens`; nieznane nawiasy klamrowe (np. literały JSON) zostają bez zmian.
std::string substitute_tokens(std::string sql, const std::map<std::string, std::string>& tokens);

// Wczytuje i waliduje jedną bazę (katalog z baza.json); rzuca CatalogError z opisem problemu.
DatabaseDef load_database(const std::filesystem::path& dir);

// Wczytuje wszystkie bazy z katalogu (podkatalogi bez prefiksu '_' i '.'); błędne trafiają do `errors`.
Catalog load_catalog(const std::filesystem::path& root);

} // namespace profiler
