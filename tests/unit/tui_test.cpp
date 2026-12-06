#include <gtest/gtest.h>

#include <array>
#include <filesystem>
#include <fstream>

#include <ftxui/component/event.hpp>
#include <ftxui/dom/elements.hpp>
#include <ftxui/screen/screen.hpp>

#include "tui/app.hpp"

using namespace profiler;
using namespace profiler::tui;
namespace fs = std::filesystem;

namespace
{

// Renderuje komponent do wirtualnego ekranu (bez terminala) i zwraca tekst.
std::string render(const ftxui::Component& component, int width = 140, int height = 50)
{
    auto screen =
        ftxui::Screen::Create(ftxui::Dimension::Fixed(width), ftxui::Dimension::Fixed(height));
    ftxui::Render(screen, component->Render());
    return screen.ToString();
}

bool contains(const std::string& haystack, const std::string& needle)
{
    return haystack.find(needle) != std::string::npos;
}

struct Harness
{
    Harness() : root(fs::temp_directory_path() / "profiler_tui_test")
    {
        fs::remove_all(root);
        fs::create_directories(root);
        fs::create_directory_symlink(fs::path(PROFILER_SOURCE_DIR) / "bazy", root / "bazy");
        ctx = std::make_unique<AppContext>(root);
        ctx->go = [this](View v) { view = v; };
    }
    ~Harness() { fs::remove_all(root); }

    fs::path root;
    std::unique_ptr<AppContext> ctx;
    View view = View::Menu;
};

} // namespace

TEST(Tui, MenuListsAllActionsAndOpensPresetEditor)
{
    Harness h;
    auto menu = make_menu_view(*h.ctx);

    const auto text = render(menu);
    for (const char* entry : {"Pomiar OLTP", "Pomiar OLAP", "Ocena narzutu profilera",
                              "Wyniki poprzednich pomiarów", "Wyjście"})
    {
        EXPECT_TRUE(contains(text, entry)) << entry;
    }

    menu->OnEvent(ftxui::Event::ArrowDown); // OLAP
    EXPECT_TRUE(contains(render(menu), "agregacje"));
    menu->OnEvent(ftxui::Event::Return);

    EXPECT_EQ(h.view, View::Editor);
    EXPECT_EQ(h.ctx->preset, Preset::Olap);
    EXPECT_EQ(h.ctx->draft.name, "olap-sklep");
}

TEST(Tui, QuitKeyAndExitEntryCloseTheApplication)
{
    Harness h;
    bool quit = false;
    h.ctx->quit = [&] { quit = true; };
    auto menu = make_menu_view(*h.ctx);

    EXPECT_TRUE(menu->OnEvent(ftxui::Event::Character('q')));
    EXPECT_TRUE(quit);
}

TEST(Tui, EditorShowsPlanForPresetAndUpdatesWhenParametersChange)
{
    Harness h;
    h.ctx->open_editor(Preset::Oltp);
    auto editor = make_editor_view(*h.ctx);

    auto text = render(editor);
    EXPECT_TRUE(contains(text, "Pomiar OLTP"));
    EXPECT_TRUE(contains(text, "Przebiegów: 108"));
    EXPECT_TRUE(contains(text, "Stopień normalizacji"));
    EXPECT_TRUE(contains(text, "1NF"));
    EXPECT_TRUE(contains(text, "Start pomiaru"));

    h.ctx->draft.threads = "1, 2, 4, 8";
    h.ctx->draft.repetitions = "1";
    text = render(editor);
    EXPECT_TRUE(contains(text, "Przebiegów: 48")); // 3 war × 2 CPU × 2 scen × 4 wątki × 1 powt

    h.ctx->draft.threads = "abc";
    text = render(editor);
    EXPECT_TRUE(contains(text, "Do poprawy"));
    EXPECT_TRUE(contains(text, "Wątki"));
}

TEST(Tui, EditorFieldsReceiveTypedCharacters)
{
    Harness h;
    h.ctx->open_editor(Preset::Oltp);
    auto editor = make_editor_view(*h.ctx);
    render(editor);

    // Pierwsze pola to wybór bazy i pola wyboru; do pola tekstowego dochodzimy Tabem (baza + 3
    // warianty).
    for (int i = 0; i < 4; ++i)
    {
        editor->OnEvent(ftxui::Event::Tab);
    }
    editor->OnEvent(ftxui::Event::Character('9'));

    EXPECT_NE(h.ctx->draft.threads.find('9'), std::string::npos);
}

TEST(Tui, EditorOffersOnlyParametersRequiredByTheThesis)
{
    Harness h;
    h.ctx->open_editor(Preset::Oltp);
    const auto text = render(make_editor_view(*h.ctx));

    for (const char* shown :
         {"Badana baza danych", "Stopień normalizacji", "Wątki", "Limity CPU", "Limity RAM", "Powtórzenia"})
    {
        EXPECT_TRUE(contains(text, shown)) << shown;
    }
    for (const char* hidden :
         {"Ziarno", "Wygaszanie", "Skala danych", "Interwał", "Zapisz profil", "Nazwa", "Rodzaj operacji"})
    {
        EXPECT_FALSE(contains(text, hidden)) << hidden;
    }

    // Rodzaj operacji wynika z profilu: OLTP to odczyty z łączeniem tabel i zapis, OLAP zapytania agregujące.
    EXPECT_EQ(h.ctx->draft.scenarios, (std::array<bool, 3>{true, true, false}));
    h.ctx->open_editor(Preset::Olap);
    EXPECT_EQ(h.ctx->draft.scenarios, (std::array<bool, 3>{false, false, true}));
}

TEST(Tui, TabReachesButtonsAndEnterInFieldDoesNotInsertNewline)
{
    Harness h;
    h.ctx->open_editor(Preset::Oltp);
    h.ctx->draft.threads = "x"; // nieprawidłowe: Start nie uruchomi pomiaru
    auto editor = make_editor_view(*h.ctx);
    render(editor);

    for (int i = 0; i < 8; ++i) // wybór bazy, 3 pola wyboru, 4 pola tekstowe, potem przycisk Start
    {
        editor->OnEvent(ftxui::Event::Tab);
    }
    editor->OnEvent(ftxui::Event::Return);
    EXPECT_EQ(h.ctx->draft.threads, "x"); // Enter w polu nie wstawia znaków

    for (int i = 0; i < 0; ++i) // przycisk Start jest już aktywny
    {
        editor->OnEvent(ftxui::Event::Tab);
    }
    editor->OnEvent(ftxui::Event::Return); // przycisk Start

    EXPECT_NE(h.ctx->editor_message.find("Popraw konfigurację"), std::string::npos);
    EXPECT_FALSE(h.ctx->controller.active());
}

TEST(Tui, EscapeInEditorReturnsToMenu)
{
    Harness h;
    h.ctx->open_editor(Preset::Olap);
    h.view = View::Editor;
    auto editor = make_editor_view(*h.ctx);

    editor->OnEvent(ftxui::Event::Escape);

    EXPECT_EQ(h.view, View::Menu);
}

TEST(Tui, OverheadViewShowsModesAndPlan)
{
    Harness h;
    auto view = make_overhead_view(*h.ctx);

    const auto text = render(view);

    EXPECT_TRUE(contains(text, "Ocena narzutu profilera"));
    EXPECT_TRUE(contains(text, "bez monitoringu"));
    EXPECT_TRUE(contains(text, "Docker API co 10 ms"));
    EXPECT_TRUE(contains(text, "Przebiegów: 20")); // 4 tryby × 5 powtórzeń
    EXPECT_TRUE(contains(text, "Start oceny narzutu"));
}

TEST(Tui, ResultsViewRendersWhenEmpty)
{
    Harness h;

    EXPECT_TRUE(contains(render(make_results_view(*h.ctx)), "Brak zebranych wyników"));
}

TEST(Tui, ResultsViewListsCollectedExperiments)
{
    Harness h;
    const auto run = h.root / "wyniki" / "oltp" / "raw" / "run1";
    fs::create_directories(run);
    std::ofstream(run / "metadata.json") << "{}";

    const auto text = render(make_results_view(*h.ctx));

    EXPECT_TRUE(contains(text, "oltp  (1 przebiegów)"));
    EXPECT_TRUE(contains(text, "Utworzono:"));
    EXPECT_TRUE(contains(text, "Otwórz raport"));
    EXPECT_TRUE(contains(text, "Raportu PDF jeszcze nie ma"));
}

TEST(Tui, RunViewShowsIdleStateAndReturnsToMenu)
{
    Harness h;
    auto view = make_run_view(*h.ctx);

    EXPECT_TRUE(contains(render(view), "bezczynny"));
    view->OnEvent(ftxui::Event::Return);

    EXPECT_EQ(h.view, View::Menu);
}

TEST(Tui, AppSwitchesViewsThroughSelectedIndex)
{
    Harness h;
    int selected = static_cast<int>(View::Menu);
    auto app = make_app(*h.ctx, &selected);

    EXPECT_TRUE(contains(render(app), "Pomiar OLTP"));
    selected = static_cast<int>(View::Overhead);
    EXPECT_TRUE(contains(render(app), "Tryby monitoringu"));
    selected = static_cast<int>(View::Results);
    EXPECT_TRUE(contains(render(app), "Wyniki poprzednich pomiarów"));
}

// Regresja: w pustym widoku nie ma elementu aktywnego, a FTXUI nie przekazuje wtedy klawiszy,
// więc Esc musi działać na poziomie całej aplikacji.
TEST(Tui, EscapeReturnsToMenuFromEveryViewEvenWhenItHasNothingToFocus)
{
    Harness h;
    int selected = static_cast<int>(View::Menu);
    h.ctx->go = [&](View v) { selected = static_cast<int>(v); };
    auto app = make_app(*h.ctx, &selected);

    for (const View view : {View::Results, View::Overhead, View::Editor, View::Run})
    {
        selected = static_cast<int>(view);
        render(app);

        EXPECT_TRUE(app->OnEvent(ftxui::Event::Escape)) << static_cast<int>(view);
        EXPECT_EQ(selected, static_cast<int>(View::Menu)) << static_cast<int>(view);
    }
}

TEST(Tui, EscapeIsIgnoredInMenuAndTabLeavesResultsButtonReachable)
{
    Harness h;
    int selected = static_cast<int>(View::Menu);
    h.ctx->go = [&](View v) { selected = static_cast<int>(v); };
    auto app = make_app(*h.ctx, &selected);

    EXPECT_FALSE(app->OnEvent(ftxui::Event::Escape));
    EXPECT_EQ(selected, static_cast<int>(View::Menu));

    selected = static_cast<int>(View::Results);
    render(app);
    EXPECT_TRUE(contains(render(app), "Wstecz"));
}

TEST(Tui, EditorListsEveryDatabaseAndSwitchingUpdatesTheExperimentName)
{
    Harness h;
    h.ctx->open_editor(Preset::Oltp);
    auto editor = make_editor_view(*h.ctx);

    const auto text = render(editor);
    for (const char* title : {"Sklep internetowy", "Piłka nożna", "Telemetria IoT", "Badana baza danych"})
    {
        EXPECT_TRUE(contains(text, title)) << title;
    }
    EXPECT_EQ(h.ctx->draft.database_id, "sklep");

    h.ctx->select_database("pilka");
    EXPECT_EQ(h.ctx->draft.name, "oltp-pilka");
    const auto config = h.ctx->draft.to_config();
    ASSERT_TRUE(config.config.has_value());
    EXPECT_EQ(config.config->dataset.database, "pilka");
    EXPECT_TRUE(contains(render(editor), "Transfermarkt"));
}

TEST(Tui, ArrowKeysInDatabaseListSelectTheDatabase)
{
    Harness h;
    h.ctx->open_editor(Preset::Oltp);
    auto editor = make_editor_view(*h.ctx);
    render(editor);
    ASSERT_EQ(h.ctx->draft.database_id, "sklep");

    editor->OnEvent(ftxui::Event::ArrowUp);
    render(editor);
    EXPECT_EQ(h.ctx->draft.database_id, "pilka");
    EXPECT_EQ(h.ctx->draft.name, "oltp-pilka");

    editor->OnEvent(ftxui::Event::ArrowUp);
    render(editor);
    EXPECT_EQ(h.ctx->draft.database_id, "iot");
}

TEST(Tui, MenuDescriptionsDoNotMentionAnySpecificDatabase)
{
    for (const Preset preset : {Preset::Oltp, Preset::Olap})
    {
        const std::string description{preset_description(preset)};
        for (const char* specific : {"zamówień", "klient", "kategori", "sklep"})
        {
            EXPECT_FALSE(contains(description, specific)) << specific;
        }
    }
}
