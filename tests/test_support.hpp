#pragma once

#include <cstdlib>
#include <optional>
#include <stdexcept>
#include <string>

#include "catalog/database_def.hpp"
#include "config/config.hpp"
#include "workload/dataset_loader.hpp"

// Parametry połączenia do testów integracyjnych: PGCONNINFO albo plik .env w katalogu projektu.
// Ustawia PGCONNINFO w środowisku procesu, żeby korzystały z niego także testowane moduły.
// Zwraca nullopt (test jest wtedy pomijany), gdy bazy nie da się skonfigurować.
inline std::optional<std::string> database_conninfo()
{
    if (const char* value = std::getenv("PGCONNINFO"); value != nullptr && *value != '\0')
    {
        return std::string(value);
    }
    try
    {
        const std::string conninfo =
            profiler::conninfo_from_env_file(std::string(PROFILER_SOURCE_DIR) + "/.env");
        setenv("PGCONNINFO", conninfo.c_str(), 1);
        return conninfo;
    }
    catch (const profiler::ConfigError&)
    {
        return std::nullopt;
    }
}

// Katalog badanych baz z katalogu bazy/ projektu.
inline const profiler::Catalog& test_catalog()
{
    static const profiler::Catalog catalog =
        profiler::load_catalog(std::string(PROFILER_SOURCE_DIR) + "/bazy");
    return catalog;
}

inline const profiler::DatabaseDef& test_database(const std::string& id)
{
    const profiler::DatabaseDef* def = test_catalog().find(id);
    if (def == nullptr)
    {
        throw std::runtime_error("brak bazy testowej '" + id + "'");
    }
    return *def;
}

// Połączenie z bazą PostgreSQL badanej bazy (profiler_<id>).
inline std::string test_db_conninfo(const std::string& server_conninfo, const profiler::DatabaseDef& def)
{
    return profiler::conninfo_for_database(server_conninfo, def.database_name());
}

// Ładuje wariant, jeśli w bazie nie ma go jeszcze z żądaną skalą i ziarnem.
inline void ensure_loaded(const std::string& server_conninfo, const profiler::DatabaseDef& def,
                          profiler::SchemaVariant variant, profiler::dataset::DatasetSpec spec)
{
    if (profiler::dataset::loaded_spec(server_conninfo, def, variant) == spec)
    {
        return;
    }
    profiler::dataset::LoadOptions options;
    options.conninfo = server_conninfo;
    options.def = &def;
    options.variant = variant;
    options.spec = spec;
    profiler::dataset::load_dataset(options);
}
