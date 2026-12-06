#include <format>

#include "tui/app.hpp"
#include "tui/widgets.hpp"

namespace profiler::tui
{

Element environment_line(const EnvironmentStatus& env)
{
    if (!env.probed)
    {
        return text("Środowisko: sprawdzanie...") | dim;
    }
    const auto mark = [](bool ok, const std::string& label)
    { return text((ok ? "● " : "○ ") + label) | color(ok ? Color::Green : Color::Red); };
    return hbox({mark(env.docker_ok, "Docker"), text("   "),
                 mark(env.container_running, "kontener"), text("   "),
                 mark(env.database_ok, "PostgreSQL"),
                 env.database_ok ? (text("  " + env.database_text) | dim) : text("")});
}

namespace
{

// Lista dostępnych baz oraz błędy niepoprawnych definicji (taka baza jest pomijana).
Element catalog_info(const AppContext& ctx)
{
    std::string titles;
    for (const DatabaseDef& def : ctx.catalog->databases)
    {
        titles += (titles.empty() ? "" : ", ") + def.title;
    }
    Elements rows{text("Bazy do badania: " + (titles.empty() ? std::string("brak") : titles)) | dim};
    for (const std::string& error : ctx.catalog->errors)
    {
        rows.push_back(paragraph("Niepoprawna baza: " + error) | color(Color::Red));
    }
    return vbox(std::move(rows));
}

} // namespace

Component make_menu_view(AppContext& ctx)
{
    struct State
    {
        int selected = 0;
        std::vector<std::string> entries{"Pomiar OLTP", "Pomiar OLAP", "Ocena narzutu profilera",
                                         "Wyniki poprzednich pomiarów", "Wyjście"};
        std::vector<std::string> descriptions;
    };
    auto state = std::make_shared<State>();
    state->descriptions = {
        std::string(preset_description(Preset::Oltp)),
        std::string(preset_description(Preset::Olap)),
        "Mierzy, jak bardzo sam profiler wpływa na wyniki: to samo obciążenie bez monitoringu i z "
        "monitoringiem "
        "zasobów przez Docker API o różnej częstotliwości oraz porównanie z pgbench.",
        "Lista zebranych pomiarów z datą utworzenia; pozwala otworzyć raport PDF albo ponownie "
        "wykonać analizę i raport bez powtarzania pomiarów.",
        "Zamyka program.",
    };

    MenuOption option = MenuOption::Vertical();
    option.on_enter = [&ctx, state]
    {
        switch (state->selected)
        {
        case 0:
            ctx.open_editor(Preset::Oltp);
            break;
        case 1:
            ctx.open_editor(Preset::Olap);
            break;
        case 2:
            ctx.probe_environment();
            ctx.go(View::Overhead);
            break;
        case 3:
            ctx.go(View::Results);
            break;
        default:
            ctx.quit();
            break;
        }
    };
    auto menu = Menu(&state->entries, &state->selected, option);

    auto renderer = Renderer(
        menu,
        [&ctx, state, menu]
        {
            return vbox({
                       text(" Profiler wydajności PostgreSQL ") | bold | hcenter,
                       text("wielowątkowe profilowanie obciążeniowe w kontenerze Docker") | dim |
                           hcenter,
                       separator(),
                       hbox({
                           menu->Render() | size(WIDTH, GREATER_THAN, 34) | border,
                           paragraph(
                               state->descriptions[static_cast<std::size_t>(state->selected)]) |
                               flex | border,
                       }),
                       catalog_info(ctx),
                       environment_line(ctx.environment_snapshot()),
                       hint("↑↓ wybór   Enter zatwierdź   q wyjście"),
                   }) |
                   border;
        });
    return CatchEvent(renderer,
                      [&ctx](const Event& event)
                      {
                          if (event == Event::Character('q'))
                          {
                              ctx.quit();
                              return true;
                          }
                          return false;
                      });
}

} // namespace profiler::tui
