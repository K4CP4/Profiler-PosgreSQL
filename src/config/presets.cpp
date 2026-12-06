#include "config/presets.hpp"

namespace profiler
{

std::string_view preset_title(Preset preset) noexcept
{
    return preset == Preset::Oltp ? "OLTP" : "OLAP";
}

std::string_view preset_description(Preset preset) noexcept
{
    return preset == Preset::Oltp
               ? "Krótkie operacje transakcyjne: odczyty z łączeniem tabel i transakcje zapisu. "
                 "Porównuje 1NF, 2NF i 3NF wybranej bazy przy 1-16 wątkach i 1-2 CPU kontenera."
               : "Zapytania analityczne: agregacje po dużych zakresach danych. Porównuje 1NF, 2NF i 3NF "
                 "wybranej bazy przy 1-8 wątkach i 2-4 CPU kontenera, na większym zbiorze danych.";
}

std::string preset_experiment_name(Preset preset, const std::string& database)
{
    return std::string(preset == Preset::Oltp ? "oltp" : "olap") + "-" + database;
}

Config make_preset(Preset preset, const std::string& database)
{
    const bool oltp = preset == Preset::Oltp;
    const std::string name = preset_experiment_name(preset, database);

    Config config;
    config.experiment = {.name = name,
                         .repetitions = 3,
                         .warmup_seconds = oltp ? 15 : 10,
                         .duration_seconds = oltp ? 45 : 60,
                         .cooldown_seconds = 3,
                         .seed = 42};
    config.dataset.database = database;
    config.dataset.scale = oltp ? 10 : 20;

    config.matrix.schema_variant = {SchemaVariant::Nf1, SchemaVariant::Nf2, SchemaVariant::Nf3};
    if (oltp)
    {
        config.matrix.threads = {1, 4, 16};
        config.matrix.cpu_limit = {1.0, 2.0};
        config.matrix.memory_limit_mb = {1024};
        config.matrix.scenario = {Scenario::JoinRead, Scenario::WriteTx};
    }
    else
    {
        config.matrix.threads = {1, 2, 4, 8};
        config.matrix.cpu_limit = {2.0, 4.0};
        config.matrix.memory_limit_mb = {2048};
        config.matrix.scenario = {Scenario::Analytical};
    }

    config.docker.container_name = "profiler-db";
    config.monitoring.interval_ms = 1000;
    set_default_output(config);
    return config;
}

} // namespace profiler
