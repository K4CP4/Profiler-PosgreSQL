#pragma once

#include <string>
#include <string_view>

#include "config/config.hpp"

namespace profiler
{

// Gotowe profile badań z domyślnymi parametrami; użytkownik może zmienić każdy z nich.
enum class Preset
{
    Oltp, // krótkie transakcje: odczyty po kluczu, JOIN-y, zapisy
    Olap  // zapytania analityczne: agregacje po dużych zakresach danych
};

std::string_view preset_title(Preset preset) noexcept;
std::string_view preset_description(Preset preset) noexcept;
// Nazwa eksperymentu (i katalogu wyników): <profil>-<baza>, np. oltp-pilka.
std::string preset_experiment_name(Preset preset, const std::string& database);
Config make_preset(Preset preset, const std::string& database = "sklep");

} // namespace profiler
