#include <format>

#include "tui/app.hpp"
#include "tui/widgets.hpp"

namespace profiler::tui
{

namespace
{

std::string stage_text(const app::CampaignSnapshot& s)
{
    switch (s.stage)
    {
    case RunStage::PreparingData:
        return "przygotowanie danych " + s.stage_detail;
    case RunStage::SettingLimits:
        return "ustawianie limitów kontenera: " + s.stage_detail;
    case RunStage::Settling:
        return "przygotowanie środowiska (czyszczenie, checkpoint)";
    case RunStage::Connecting:
        return "łączenie " + s.stage_detail;
    case RunStage::Running:
        return "obciążenie";
    case RunStage::Saving:
        return "zapis wyników";
    }
    return "";
}

Element gauge_row(const std::string& label, float fraction, const std::string& value, Color tint)
{
    return hbox({text(label) | size(WIDTH, EQUAL, 14),
                 gauge(std::clamp(fraction, 0.0F, 1.0F)) | color(tint) | flex,
                 text(" " + value) | size(WIDTH, EQUAL, 28)});
}

Element live_panel(const app::CampaignSnapshot& s)
{
    if (s.current_key.empty())
    {
        return text("Oczekiwanie na pierwszy przebieg...") | dim;
    }
    Elements rows{text(s.current_key) | bold};
    if (!s.has_live)
    {
        rows.push_back(text("Etap: " + stage_text(s)));
        return vbox(std::move(rows));
    }

    const LiveStats& l = s.live;
    rows.push_back(
        gauge_row(l.phase, static_cast<float>(l.elapsed_s / std::max(l.total_s, 1.0)),
                  std::format("{} / {}", format_time(l.elapsed_s), format_time(l.total_s)),
                  l.phase == "pomiar" ? Color::Green : Color::Yellow));
    rows.push_back(
        hbox({text("Przepustowość: " + format_rate(l.ops_per_s)) | bold | size(WIDTH, EQUAL, 34),
              text(std::format("operacje: {}   błędy: {}", l.operations, l.failed)) |
                  color(l.failed > 0 ? Color::Red : Color())}));
    if (l.cpu_cores >= 0)
    {
        // Limit CPU z klucza przebiegu: ...-c<cpu>-m<ram>-r<n>
        double limit = 1.0;
        if (const auto pos = s.current_key.find("-c"); pos != std::string::npos)
        {
            limit = std::strtod(s.current_key.c_str() + pos + 2, nullptr);
        }
        rows.push_back(
            gauge_row("CPU kontenera", static_cast<float>(l.cpu_cores / std::max(limit, 0.1)),
                      std::format("{:.2f} z {:g} rdzeni", l.cpu_cores, limit),
                      l.cpu_cores / std::max(limit, 0.1) > 0.9 ? Color::Red : Color::Cyan));
        rows.push_back(text(std::format(
            "Pamięć (working set): {:.0f} MB   dysk: odczyt {:.1f} MB/s, zapis {:.1f} MB/s",
            l.memory_mb, std::max(l.io_read_mb_s, 0.0), std::max(l.io_write_mb_s, 0.0))));
    }
    return vbox(std::move(rows));
}

Element rows_panel(const app::CampaignSnapshot& s)
{
    Elements rows;
    rows.push_back(
        hbox({text("przebieg") | flex, text("op/s") | size(WIDTH, EQUAL, 9),
              text("p50") | size(WIDTH, EQUAL, 8), text("p95") | size(WIDTH, EQUAL, 8),
              text("p99") | size(WIDTH, EQUAL, 8), text("błędy") | size(WIDTH, EQUAL, 7)}) |
        bold);
    const std::size_t shown = 6;
    const std::size_t from = s.rows.size() > shown ? s.rows.size() - shown : 0;
    for (std::size_t i = from; i < s.rows.size(); ++i)
    {
        const auto& r = s.rows[i];
        const Color tint =
            r.status == "ok" ? Color() : (r.status == "błąd" ? Color::Red : Color::GrayDark);
        if (r.status == "ok")
        {
            rows.push_back(
                hbox({text(r.key) | flex,
                      text(std::format("{:.0f}", r.throughput_ops)) | size(WIDTH, EQUAL, 9),
                      text(std::format("{:.2f}", r.p50_ms)) | size(WIDTH, EQUAL, 8),
                      text(std::format("{:.2f}", r.p95_ms)) | size(WIDTH, EQUAL, 8),
                      text(std::format("{:.2f}", r.p99_ms)) | size(WIDTH, EQUAL, 8),
                      text(std::to_string(r.failed)) | size(WIDTH, EQUAL, 7)}));
        }
        else
        {
            rows.push_back(
                hbox({text(r.key) | flex,
                      text(r.status + (r.detail.empty() ? "" : ": " + r.detail)) | color(tint)}));
        }
    }
    if (s.rows.empty())
    {
        rows.push_back(text("(brak ukończonych przebiegów)") | dim);
    }
    return vbox(std::move(rows));
}

Element steps_panel(const app::CampaignSnapshot& s)
{
    if (s.steps.empty())
    {
        return text("");
    }
    Elements rows;
    for (const auto& step : s.steps)
    {
        const std::string mark = step.state == "gotowe"   ? "✔"
                                 : step.state == "błąd"   ? "✘"
                                 : step.state == "w toku" ? "…"
                                                          : "·";
        const Color tint = step.state == "gotowe"   ? Color::Green
                           : step.state == "błąd"   ? Color::Red
                           : step.state == "w toku" ? Color::Yellow
                                                    : Color::GrayDark;
        rows.push_back(text(mark + " " + step.title) | color(tint));
    }
    return window(text(" Po pomiarach: analiza w Pythonie "), vbox(std::move(rows)));
}

} // namespace

Component make_run_view(AppContext& ctx)
{
    auto confirm = std::make_shared<bool>(false);
    auto btn_open = Button(
        "  Otwórz raport (PDF)  ",
        [&ctx] { ctx.run_message = ctx.open_document(ctx.controller.snapshot().report_path); },
        ButtonOption::Animated(Color::Green));
    auto btn_back =
        Button("  Wróć do menu  ", [&ctx] { ctx.go(View::Menu); }, ButtonOption::Animated(Color::Red));
    // Przyciski działają dopiero po zakończeniu kampanii (w trakcie pomiaru Enter niczego nie robi).
    auto buttons = Container::Horizontal(
        {Maybe(btn_open,
               [&ctx]
               {
                   const auto s = ctx.controller.snapshot();
                   return s.phase == app::CampaignPhase::Finished && !s.report_path.empty();
               }),
         Maybe(btn_back, [&ctx] { return !ctx.controller.active(); })});

    auto renderer = Renderer(
        buttons,
        [&ctx, confirm, btn_open, btn_back]
        {
            const app::CampaignSnapshot s = ctx.controller.snapshot();
            const bool running = s.phase == app::CampaignPhase::Running ||
                                 s.phase == app::CampaignPhase::PostProcessing;
            const bool done = s.phase == app::CampaignPhase::Finished;

            std::string status;
            Color tint = Color();
            switch (s.phase)
            {
            case app::CampaignPhase::Idle:
                status = "bezczynny";
                break;
            case app::CampaignPhase::Running:
                status = "pomiary";
                tint = Color::Yellow;
                break;
            case app::CampaignPhase::PostProcessing:
                status = "analiza wyników";
                tint = Color::Yellow;
                break;
            case app::CampaignPhase::Finished:
                status = "zakończono";
                tint = Color::Green;
                break;
            case app::CampaignPhase::Failed:
                status = "BŁĄD";
                tint = Color::Red;
                break;
            case app::CampaignPhase::Cancelled:
                status = "przerwano";
                tint = Color::Red;
                break;
            }

            const float progress = s.total_runs > 0 ? static_cast<float>(s.done_runs()) /
                                                          static_cast<float>(s.total_runs)
                                                    : (done ? 1.0F : 0.0F);
            Elements header{
                hbox({text(" " + s.title + " ") | bold, filler(),
                      text(status) | bold | color(tint)}),
                hbox({gauge(progress) | flex,
                      text(std::format(" {}/{} przebiegów", s.done_runs(), s.total_runs))}),
                text(std::format("ukończone: {}   pominięte: {}   błędy: {}   czas: {}{}",
                                 s.completed, s.skipped, s.failed, format_time(s.elapsed_s),
                                 s.eta_s >= 0 ? "   pozostało ok. " + format_time(s.eta_s) : "")) |
                    dim,
            };

            Elements body;
            if (s.phase == app::CampaignPhase::Running)
            {
                body.push_back(window(text(" Bieżący przebieg "), live_panel(s)));
            }
            body.push_back(window(text(" Ostatnie przebiegi "), rows_panel(s)));
            body.push_back(steps_panel(s));

            Elements log_rows;
            const std::size_t shown = running ? 8 : 6;
            const std::size_t from = s.log.size() > shown ? s.log.size() - shown : 0;
            for (std::size_t i = from; i < s.log.size(); ++i)
            {
                log_rows.push_back(text(s.log[i]) | dim);
            }
            body.push_back(window(text(" Log "), vbox(std::move(log_rows)) | size(HEIGHT, GREATER_THAN, 3)));
            if (!s.error.empty())
            {
                body.push_back(paragraph("Błąd: " + s.error) | color(Color::Red) | bold);
            }

            if (!ctx.run_message.empty())
            {
                body.push_back(paragraph(ctx.run_message) | color(Color::Red));
            }
            Element footer =
                running ? (*confirm ? text("Przerwać pomiar? [t] tak   [n] nie") | bold |
                                          color(Color::Yellow)
                                    : hint("Esc przerwij pomiar"))
                        : hbox({done && !s.report_path.empty() ? btn_open->Render() : text(""),
                                btn_back->Render(), filler(),
                                hint("Tab przyciski   Enter wybierz   Esc menu")});

            Elements all = std::move(header);
            all.push_back(separator());
            for (auto& element : body)
            {
                all.push_back(std::move(element));
            }
            all.push_back(footer);
            return vbox(std::move(all)) | border;
        });

    return CatchEvent(renderer,
                      [&ctx, confirm](const Event& event)
                      {
                          const bool active = ctx.controller.active();
                          if (active)
                          {
                              if (*confirm)
                              {
                                  if (event == Event::Character('t') ||
                                      event == Event::Character('y'))
                                  {
                                      ctx.controller.cancel();
                                      *confirm = false;
                                  }
                                  else if (event == Event::Character('n') || event == Event::Escape)
                                  {
                                      *confirm = false;
                                  }
                                  return true;
                              }
                              if (event == Event::Escape)
                              {
                                  *confirm = true;
                                  return true;
                              }
                              return false;
                          }
                          if (event == Event::Escape)
                          {
                              ctx.go(View::Menu);
                              return true;
                          }
                          return false;
                      });
}

} // namespace profiler::tui
