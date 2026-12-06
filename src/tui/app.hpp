#pragma once

#include <ftxui/component/component.hpp>

#include "tui/context.hpp"

namespace profiler::tui
{

// Widoki aplikacji (każdy to osobny komponent; nawigacja przez AppContext::go).
ftxui::Component make_menu_view(AppContext& ctx);
ftxui::Component make_editor_view(AppContext& ctx);
ftxui::Component make_run_view(AppContext& ctx);
ftxui::Component make_results_view(AppContext& ctx);
ftxui::Component make_overhead_view(AppContext& ctx);

// Jednolinijkowy stan środowiska (Docker, kontener, PostgreSQL) używany w kilku widokach.
ftxui::Element environment_line(const EnvironmentStatus& env);

// Komponent główny: przełącza widoki zgodnie z `selected_view` (ustawianym przez ctx.go).
// Esc zawsze wraca do menu (z wyjątkiem trwającego pomiaru), także w widokach bez żadnego
// elementu aktywnego - FTXUI nie przekazuje takim widokom klawiszy.
ftxui::Component make_app(AppContext& ctx, int* selected_view);

// Uruchamia interfejs w terminalu aż do wyjścia; zwraca kod wyjścia procesu.
int run_tui(const std::filesystem::path& project_root);

} // namespace profiler::tui
