#include <algorithm>
#include <ctime>
#include <format>
#include <fstream>

#include <nlohmann/json.hpp>

#include "tui/app.hpp"
#include "tui/widgets.hpp"

namespace profiler::tui
{

namespace
{

namespace fs = std::filesystem;

struct ResultEntry
{
    std::string label;
    fs::path raw_dir;
    fs::path report;
    bool overhead = false;
    std::size_t runs = 0;
    std::string created; // data i godzina (czas lokalny) pierwszego przebiegu
};

// Nazwa katalogu przebiegu zaczyna się od znacznika czasu UTC, np. 20261129T234639Z-...
std::string local_time_from_run_name(const std::string& name)
{
    std::tm utc{};
    if (strptime(name.c_str(), "%Y%m%dT%H%M%SZ", &utc) == nullptr)
    {
        return "?";
    }
    const std::time_t moment = timegm(&utc);
    std::tm local{};
    localtime_r(&moment, &local);
    char text[32];
    std::strftime(text, sizeof text, "%Y-%m-%d %H:%M", &local);
    return text;
}

std::vector<ResultEntry> discover(const fs::path& root)
{
    std::vector<ResultEntry> entries;
    std::error_code ec;
    for (const auto& dir : fs::directory_iterator(root / "wyniki", ec))
    {
        ResultEntry e;
        e.label = dir.path().filename().string();
        e.raw_dir = dir.path() / "raw";
        e.overhead = e.label == "narzut";
        e.report = dir.path() / "report" / (e.overhead ? "overhead.pdf" : "report.pdf");

        std::string first_run;
        for (const auto& entry : fs::recursive_directory_iterator(e.raw_dir, ec))
        {
            if (entry.is_regular_file() && entry.path().filename() == "metadata.json")
            {
                const std::string name = entry.path().parent_path().filename().string();
                first_run = first_run.empty() ? name : std::min(first_run, name);
                ++e.runs;
            }
        }
        e.created = local_time_from_run_name(first_run);
        if (dir.is_directory() && e.runs > 0)
        {
            entries.push_back(std::move(e));
        }
    }
    std::ranges::sort(entries, {}, &ResultEntry::label);
    return entries;
}

// Konfiguracja zapisana w pierwszym przebiegu eksperymentu.
std::optional<Config> stored_config(const fs::path& raw_dir)
{
    std::error_code ec;
    for (const auto& entry : fs::recursive_directory_iterator(raw_dir, ec))
    {
        if (entry.is_regular_file() && entry.path().filename() == "metadata.json")
        {
            std::ifstream file(entry.path());
            try
            {
                return parse_config(nlohmann::json::parse(file).at("config"));
            }
            catch (const std::exception&)
            {
                return std::nullopt;
            }
        }
    }
    return std::nullopt;
}

} // namespace

Component make_results_view(AppContext& ctx)
{
    struct State
    {
        std::vector<ResultEntry> entries;
        std::vector<std::string> labels;
        int selected = 0;
        bool loaded = false;
        std::string message;
    };
    auto st = std::make_shared<State>();

    const auto reload = [&ctx, st]
    {
        st->entries = discover(ctx.root);
        st->labels.clear();
        for (const auto& e : st->entries)
        {
            st->labels.push_back(std::format("{}  ({} przebiegów)", e.label, e.runs));
        }
        st->selected =
            std::clamp(st->selected, 0, std::max(0, static_cast<int>(st->entries.size()) - 1));
    };
    const auto selected_entry = [st]() -> const ResultEntry*
    {
        return st->entries.empty() ? nullptr
                                   : &st->entries[static_cast<std::size_t>(st->selected)];
    };

    const auto open_report = [&ctx, st, selected_entry]
    {
        const ResultEntry* e = selected_entry();
        if (e == nullptr)
        {
            return;
        }
        st->message = fs::exists(e->report)
                          ? ctx.open_document(e->report)
                          : "Raportu PDF jeszcze nie ma. Użyj przycisku „Analizuj ponownie”.";
    };
    const auto reanalyze = [&ctx, st, selected_entry]
    {
        const ResultEntry* e = selected_entry();
        if (e == nullptr)
        {
            return;
        }
        if (e->overhead)
        {
            ctx.launch(app::make_overhead_analysis_plan(ctx.root));
            return;
        }
        auto config = stored_config(e->raw_dir);
        if (!config)
        {
            st->message = "Nie można odczytać konfiguracji z metadata.json tego eksperymentu.";
            return;
        }
        config->experiment.name = e->label;
        set_default_output(*config);
        st->message.clear();
        ctx.launch(app::make_analysis_plan(*config, ctx.root));
    };

    MenuOption option = MenuOption::Vertical();
    option.on_enter = open_report;
    auto menu = Menu(&st->labels, &st->selected, option);
    auto btn_open = Button("  Otwórz raport (PDF)  ", open_report, ButtonOption::Animated(Color::Green));
    auto btn_analyze = Button("  Analizuj ponownie  ", reanalyze, ButtonOption::Animated(Color::Blue));
    auto btn_back = Button(
        "  Wstecz  ",
        [&ctx, st]
        {
            st->loaded = false;
            ctx.go(View::Menu);
        },
        ButtonOption::Animated(Color::Red));
    auto container = Container::Vertical({menu, Container::Horizontal({btn_open, btn_analyze, btn_back})});

    auto renderer = Renderer(
        container,
        [&ctx, st, menu, btn_open, btn_analyze, btn_back, reload, selected_entry]
        {
            if (!st->loaded)
            {
                reload();
                st->loaded = true;
            }
            Element detail = text("Brak zebranych wyników. Uruchom pomiar z menu głównego.") | dim;
            if (const ResultEntry* e = selected_entry())
            {
                detail = vbox({text(e->label) | bold, text("Utworzono: " + e->created),
                               text("Surowe dane: " + e->raw_dir.string()),
                               text(std::format("Przebiegów: {}", e->runs)),
                               text(fs::exists(e->report) ? "Raport: " + e->report.string()
                                                          : "Raportu PDF jeszcze nie ma"),
                               separator(),
                               paragraph("Otwórz raport: pokazuje gotowy raport PDF w domyślnej "
                                         "przeglądarce. Analizuj ponownie: tworzy tabele, wykresy i "
                                         "raport od nowa z zebranych danych, bez powtarzania pomiarów.")});
            }
            return vbox({
                       text(" Wyniki poprzednich pomiarów ") | bold,
                       hbox({(st->entries.empty() ? text("(pusto)") | dim : menu->Render()) |
                                 size(WIDTH, GREATER_THAN, 36) | border,
                             detail | flex | border}) |
                           flex,
                       st->message.empty() ? text("") : paragraph(st->message) | color(Color::Red),
                       hbox({btn_open->Render(), btn_analyze->Render(), btn_back->Render(), filler(),
                             hint("↑↓ wybór   Enter otwórz raport   Tab przyciski   Esc wstecz")}),
                   }) |
                   border;
        });

    return CatchEvent(renderer,
                      [&ctx, st](const Event& event)
                      {
                          if (event == Event::Escape)
                          {
                              st->loaded = false;
                              ctx.go(View::Menu);
                              return true;
                          }
                          return false;
                      });
}

} // namespace profiler::tui
