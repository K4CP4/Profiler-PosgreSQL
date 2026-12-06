#include "tui/app.hpp"

#include <ftxui/component/screen_interactive.hpp>

namespace profiler::tui
{

using namespace ftxui;

Component make_app(AppContext& ctx, int* selected_view)
{
    auto run_view = make_run_view(ctx);
    auto tabs = Container::Tab(
        {
            make_menu_view(ctx),
            make_editor_view(ctx),
            run_view,
            make_results_view(ctx),
            make_overhead_view(ctx),
        },
        selected_view);

    // Zakładki przekazują klawisze tylko widokowi, który ma element aktywny (pole, przycisk,
    // lista). Pusty widok (np. brak wyników) nie ma żadnego, więc Esc musi być obsłużony tutaj.
    return CatchEvent(tabs,
                      [&ctx, selected_view, tabs, run_view](const Event& event)
                      {
                          if (tabs->OnEvent(event))
                          {
                              return true;
                          }
                          // W trakcie pomiaru widok przebiegu nie ma aktywnego elementu, więc Esc
                          // (przerwanie pomiaru) trzeba mu przekazać bezpośrednio.
                          if (*selected_view == static_cast<int>(View::Run) &&
                              run_view->OnEvent(event))
                          {
                              return true;
                          }
                          if (event == Event::Escape &&
                              *selected_view != static_cast<int>(View::Menu) &&
                              !ctx.controller.active())
                          {
                              ctx.go(View::Menu);
                              return true;
                          }
                          return false;
                      });
}

int run_tui(const std::filesystem::path& project_root)
{
    auto screen = ScreenInteractive::Fullscreen();
    AppContext ctx(project_root);
    int selected_view = static_cast<int>(View::Menu);

    ctx.refresh = [&screen] { screen.PostEvent(Event::Custom); };
    ctx.quit = screen.ExitLoopClosure();
    ctx.go = [&selected_view, &screen](View view)
    {
        selected_view = static_cast<int>(view);
        screen.PostEvent(Event::Custom);
    };

    ctx.probe_environment();
    screen.Loop(make_app(ctx, &selected_view));
    return 0;
}

} // namespace profiler::tui
