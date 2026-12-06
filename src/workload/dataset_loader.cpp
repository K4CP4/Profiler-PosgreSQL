#include "workload/dataset_loader.hpp"

#include <chrono>
#include <cstdio>
#include <format>

#include <pqxx/pqxx>

#include "util/log.hpp"

namespace profiler::dataset
{

namespace
{

double seconds_since(std::chrono::steady_clock::time_point start)
{
    return std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
}

std::vector<std::string> tables_of(pqxx::connection& connection, SchemaVariant variant)
{
    pqxx::nontransaction tx{connection};
    std::vector<std::string> tables;
    for (const auto& row : tx.exec("SELECT tablename FROM pg_tables WHERE schemaname = " +
                                   connection.quote(to_string(variant)) + " ORDER BY tablename"))
    {
        tables.push_back(row[0].as<std::string>());
    }
    return tables;
}

bool database_exists(pqxx::connection& connection, const std::string& name)
{
    pqxx::nontransaction tx{connection};
    return tx.exec("SELECT 1 FROM pg_database WHERE datname = " + connection.quote(name)).size() == 1;
}

} // namespace

void ensure_database(const std::string& conninfo, const DatabaseDef& def)
{
    pqxx::connection connection{conninfo};
    if (!database_exists(connection, def.database_name()))
    {
        pqxx::nontransaction tx{connection};
        (void)tx.exec("CREATE DATABASE " + connection.quote_name(def.database_name()));
        log::info("Utworzono bazę PostgreSQL '{}'", def.database_name());
    }
}

LoadReport load_dataset(const LoadOptions& options)
{
    const DatabaseDef& def = *options.def;
    const std::string variant_name{to_string(options.variant)};
    LoadReport report;

    ensure_database(options.conninfo, def);
    const std::string conninfo = conninfo_for_database(options.conninfo, def.database_name());
    const auto tokens = def.tokens(options.spec.scale, options.spec.seed);

    pqxx::connection connection{conninfo};
    pqxx::nontransaction tx{connection};
    const auto run = [&](const std::string& sql) { (void)tx.exec(substitute_tokens(sql, tokens)); };

    log::info("Budowanie bazy '{}', wariant {} (skala {})", def.id, variant_name, options.spec.scale);
    const auto load_start = std::chrono::steady_clock::now();

    for (const SchemaVariant variant : {SchemaVariant::Nf1, SchemaVariant::Nf2, SchemaVariant::Nf3})
    {
        run("DROP SCHEMA IF EXISTS " + std::string(to_string(variant)) + " CASCADE");
    }

    run(def.read_sql(SchemaVariant::Nf3, "schema.sql"));
    run(std::format("SELECT setseed({:.6f})", static_cast<double>(options.spec.seed % 9973) / 9973.0));
    run(def.read_data_script());

    if (options.variant != SchemaVariant::Nf3)
    {
        run(def.read_sql(options.variant, "schema.sql"));
        run(def.read_sql(options.variant, "populate.sql"));
        run("DROP SCHEMA nf3 CASCADE");
    }
    report.load_seconds = seconds_since(load_start);
    log::info("Dane załadowane w {:.1f} s", report.load_seconds);

    const auto index_start = std::chrono::steady_clock::now();
    run(def.read_sql(options.variant, "indexes.sql"));
    analyze_schema(conninfo, options.variant);
    report.index_seconds = seconds_since(index_start);
    log::info("Indeksy i statystyki gotowe w {:.1f} s", report.index_seconds);

    // Znacznik pozwala później rozpoznać, czy dane w bazie pasują do żądanej skali i ziarna.
    (void)tx.exec("COMMENT ON SCHEMA " + connection.quote_name(variant_name) + " IS " +
                  connection.quote(std::format("profiler scale={} seed={}", options.spec.scale,
                                               options.spec.seed)));

    report.row_counts = count_rows(conninfo, options.variant);
    return report;
}

std::optional<DatasetSpec> loaded_spec(const std::string& conninfo, const DatabaseDef& def,
                                       SchemaVariant variant)
{
    try
    {
        pqxx::connection server{conninfo};
        if (!database_exists(server, def.database_name()))
        {
            return std::nullopt;
        }
        pqxx::connection connection{conninfo_for_database(conninfo, def.database_name())};
        pqxx::nontransaction tx{connection};
        const auto row = tx.exec("SELECT obj_description(oid, 'pg_namespace') FROM pg_namespace "
                                 "WHERE nspname = " +
                                 connection.quote(to_string(variant)))
                             .opt_row();
        if (!row || row->front().is_null())
        {
            return std::nullopt;
        }
        DatasetSpec spec;
        unsigned long long seed = 0;
        if (std::sscanf(row->front().c_str(), "profiler scale=%d seed=%llu", &spec.scale, &seed) != 2)
        {
            return std::nullopt;
        }
        spec.seed = seed;
        return spec;
    }
    catch (const std::exception&)
    {
        return std::nullopt;
    }
}

std::map<std::string, std::int64_t> count_rows(const std::string& db_conninfo, SchemaVariant variant)
{
    pqxx::connection connection{db_conninfo};
    std::map<std::string, std::int64_t> counts;
    const std::string schema{to_string(variant)};
    for (const std::string& table : tables_of(connection, variant))
    {
        pqxx::nontransaction tx{connection};
        counts[table] = tx.query_value<std::int64_t>("SELECT count(*) FROM " +
                                                     connection.quote_table({schema, table}));
    }
    return counts;
}

void analyze_schema(const std::string& db_conninfo, SchemaVariant variant)
{
    pqxx::connection connection{db_conninfo};
    const std::string schema{to_string(variant)};
    for (const std::string& table : tables_of(connection, variant))
    {
        pqxx::nontransaction tx{connection};
        (void)tx.exec("VACUUM (ANALYZE) " + connection.quote_table({schema, table}));
    }
}

} // namespace profiler::dataset
