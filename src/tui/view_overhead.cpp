#include <format>

#include "tui/app.hpp"
#include "tui/widgets.hpp"

namespace profiler::tui
{

Component make_overhead_view(AppContext& ctx)
{
    auto btn_start = Button(
        "  Start oceny narzutu  ",
        [&ctx]
        {
            const app::OverheadSettings settings;
            ctx.overhead_message =
                ctx.launch_with_database(app::make_overhead_plan(settings, ctx.root),
                                         settings.cpu_limit, settings.memory_limit_mb);
        },
        ButtonOption::Animated(Color::Green));
    auto btn_back =
        Button("  Wstecz  ", [&ctx] { ctx.go(View::Menu); }, ButtonOption::Animated(Color::Red));
    auto container = Container::Vertical({btn_start, btn_back});

    auto renderer = Renderer(
        container,
        [&ctx, btn_start, btn_back]
        {
            const app::OverheadSettings s;
            const std::size_t modes = app::overhead_modes().size();
            Elements mode_rows;
            for (const auto& m : app::overhead_modes())
            {
                mode_rows.push_back(text("• " + m.label));
            }
            const double run_seconds = s.warmup_seconds + s.duration_seconds + 2 + 8;
            const double total =
                static_cast<double>(modes) * s.repetitions * run_seconds +
                (s.with_pgbench ? (5 + (s.repetitions + 1) * s.duration_seconds) : 0) + 20;

            return vbox({
                       hbox({text(" Ocena narzutu profilera ") | bold, filler(),
                             environment_line(ctx.environment_snapshot())}),
                       paragraph("To samo obciążenie jest wykonywane przy każdym trybie "
                                 "monitoringu (powtórzenia przeplatane). "
                                 "Raport pokazuje różnicę przepustowości i opóźnień względem "
                                 "pomiaru bez monitoringu, "
                                 "zużycie CPU/RAM przez sam profiler oraz porównanie z pgbench.") |
                           dim,
                       window(text(" Tryby monitoringu "), vbox(std::move(mode_rows))),
                       window(text(" Obciążenie (stałe) "),
                              vbox({text(std::format(
                                        "odczyt z JOIN-ami, 3NF, {} wątków, {:g} CPU, {} MB RAM",
                                        s.threads, s.cpu_limit, s.memory_limit_mb)),
                                    text(std::format(
                                        "rozgrzewka {} s, pomiar {} s, {} powtórzeń każdego trybu",
                                        s.warmup_seconds, s.duration_seconds, s.repetitions))})),
                       text(std::format("Przebiegów: {}   Szacowany czas: {}",
                                        modes * static_cast<std::size_t>(s.repetitions),
                                        app::format_duration(total))) |
                           bold,
                       ctx.overhead_message.empty()
                           ? text("")
                           : paragraph(ctx.overhead_message) | color(Color::Red),
                       hbox({btn_start->Render(), btn_back->Render(), filler(),
                             hint("Tab/↑↓ przyciski   Esc wstecz")}),
                   }) |
                   border;
        });

    return CatchEvent(renderer,
                      [&ctx](const Event& event)
                      {
                          if (event == Event::Escape)
                          {
                              ctx.go(View::Menu);
                              return true;
                          }
                          return false;
                      });
}

} // namespace profiler::tui
