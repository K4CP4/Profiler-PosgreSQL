#include <algorithm>
#include <format>

#include "tui/app.hpp"
#include "tui/widgets.hpp"

namespace profiler::tui
{

namespace
{

const std::vector<std::string> kVariantLabels{"1NF", "2NF", "3NF"};

} // namespace

Component make_editor_view(AppContext& ctx)
{
    auto& d = ctx.draft;

    // Edytor jest tworzony przy starcie aplikacji, a profil (OLTP/OLAP) wybiera się później z menu,
    // więc zawartość pól zależy od szkicu w kontekście aplikacji.
    auto database_labels = std::make_shared<std::vector<std::string>>();
    auto database_ids = std::make_shared<std::vector<std::string>>();
    for (const DatabaseDef& def : ctx.catalog->databases)
    {
        database_labels->push_back(def.title);
        database_ids->push_back(def.id);
    }
    if (database_labels->empty())
    {
        database_labels->push_back("(brak poprawnych baz w katalogu bazy/)");
        database_ids->push_back("");
    }
    auto database_index = std::make_shared<int>(0);
    auto database_focus = std::make_shared<int>(0);
    RadioboxOption radio_option = RadioboxOption::Simple();
    radio_option.focused_entry = database_focus.get();
    // Strzałki przesuwają zaznaczenie, więc wybór bazy podąża za nimi (bez dodatkowego Enter).
    radio_option.on_change = [&ctx, database_ids, database_index, database_focus]
    {
        *database_index = *database_focus;
        ctx.select_database((*database_ids)[static_cast<std::size_t>(*database_index)]);
    };
    auto database_radio = Radiobox(*database_labels, database_index.get(), radio_option);

    auto in_reps = line_input(&d.repetitions, "3");
    auto in_threads = line_input(&d.threads, "1, 4, 16");
    auto in_cpu = line_input(&d.cpu_limits, "1, 2");
    auto in_memory = line_input(&d.memory_limits_mb, "1024");

    std::vector<Component> variant_boxes;
    for (std::size_t i = 0; i < d.variants.size(); ++i)
    {
        variant_boxes.push_back(Checkbox(kVariantLabels[i], &d.variants[i]));
    }

    const auto start = [&ctx]
    {
        auto result = ctx.draft.to_config();
        if (!result.config)
        {
            ctx.editor_message = "Popraw konfigurację: " + result.errors.front();
            return;
        }
        const Config& config = *result.config;
        ctx.editor_message = ctx.launch_with_database(
            app::make_standard_plan(config, true, ctx.root), config.matrix.cpu_limit.front(),
            config.matrix.memory_limit_mb.front());
    };

    auto btn_start = Button("  Start pomiaru  ", start, ButtonOption::Animated(Color::Green));
    auto btn_back =
        Button("  Wstecz  ", [&ctx] { ctx.go(View::Menu); }, ButtonOption::Animated(Color::Red));

    Components order{database_radio};
    order.insert(order.end(), variant_boxes.begin(), variant_boxes.end());
    order.insert(order.end(), {in_threads, in_cpu, in_memory, in_reps, btn_start, btn_back});
    auto form = Container::Vertical(order);

    auto renderer = Renderer(
        form,
        [=, &ctx]
        {
            // Po otwarciu edytora (lub wczytaniu innej konfiguracji) wybór bazy musi odpowiadać szkicowi.
            const auto selected = std::ranges::find(*database_ids, ctx.draft.database_id);
            if (selected != database_ids->end())
            {
                *database_index = static_cast<int>(selected - database_ids->begin());
                *database_focus = *database_index;
            }

            auto result = ctx.draft.to_config();
            Element plan;
            if (result.config)
            {
                const auto preview = app::preview_plan(*result.config);
                plan = vbox({text("Przebiegów: " + std::to_string(preview.runs)) | bold,
                             paragraph(preview.breakdown) | dim,
                             text("Szacowany czas: " + preview.duration_text) | bold});
            }
            else
            {
                Elements errors{text("Do poprawy:") | bold | color(Color::Red)};
                for (const std::string& e : result.errors)
                {
                    errors.push_back(paragraph("• " + e) | color(Color::Red));
                }
                plan = vbox(std::move(errors));
            }

            Elements variants;
            for (const auto& box : variant_boxes)
            {
                variants.push_back(box->Render());
            }

            const DatabaseDef* def = ctx.catalog->find(ctx.draft.database_id);
            const Config fixed = make_preset(ctx.preset, ctx.draft.database_id);
            auto fixed_info = vbox({
                hint(std::format("Stałe dla profilu: rozgrzewka {} s, pomiar {} s, skala danych {},",
                                 fixed.experiment.warmup_seconds, fixed.experiment.duration_seconds,
                                 fixed.dataset.scale)),
                hint("monitoring CPU/RAM/dysk co 1 s, zapis surowych danych i analiza po pomiarze."),
            });

            return vbox({
                       hbox({text(" Pomiar " + std::string(preset_title(ctx.preset)) + " ") | bold,
                             filler(), environment_line(ctx.environment_snapshot())}),
                       window(text(" Badana baza danych "),
                              vbox({database_radio->Render(),
                                    def != nullptr ? paragraph(def->description) | dim : text("")})),
                       hbox({window(text(" Stopień normalizacji "), vbox(std::move(variants))) | flex,
                             vbox({window(text(" Współbieżność i zasoby kontenera "),
                                          vbox({field_row("Wątki", in_threads, 20, 14),
                                                field_row("Limity CPU", in_cpu, 20, 14),
                                                field_row("Limity RAM [MB]", in_memory, 20, 14),
                                                hint("listy: 1, 4, 16 (kropka = ułamek)")})),
                                   window(text(" Powtarzanie "),
                                          field_row("Powtórzenia", in_reps, 20, 14)),
                                   fixed_info}) |
                                 flex}),
                       window(text(" Plan "), plan),
                       ctx.editor_message.empty()
                           ? text("")
                           : paragraph(ctx.editor_message) | color(Color::Red),
                       hbox({btn_start->Render(), btn_back->Render(), filler(),
                             hint("Tab pola   ↑↓ wybór   Spacja zaznacz   Esc wstecz")}),
                   }) |
                   border;
        });

    return CatchEvent(renderer,
                      [&ctx, form, database_radio, database_ids, database_index, database_focus,
                       first_box = variant_boxes.front(), btn_back](const Event& event)
                      {
                          if (event == Event::Escape)
                          {
                              ctx.go(View::Menu);
                              return true;
                          }
                          // Tab w grupie wyboru bazy przełączałby opcje w kółko; w formularzu ma
                          // przechodzić do następnego pola (opcje wybiera się strzałkami).
                          if (database_radio->Focused())
                          {
                              // Strzałki zmieniają wybraną bazę od razu (wewnętrzne zaznaczenie
                              // przełącznika zaczyna się od pierwszej pozycji, nie od wybranej).
                              if (event == Event::ArrowUp || event == Event::ArrowDown)
                              {
                                  const int last = static_cast<int>(database_ids->size()) - 1;
                                  const int next = std::clamp(
                                      *database_index + (event == Event::ArrowUp ? -1 : 1), 0, last);
                                  *database_index = *database_focus = next;
                                  ctx.select_database((*database_ids)[static_cast<std::size_t>(next)]);
                                  return true;
                              }
                              if (event == Event::Tab)
                              {
                                  form->SetActiveChild(first_box);
                                  return true;
                              }
                              if (event == Event::TabReverse)
                              {
                                  form->SetActiveChild(btn_back);
                                  return true;
                              }
                          }
                          return false;
                      });
}

} // namespace profiler::tui
