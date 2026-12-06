#pragma once

#include <filesystem>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <thread>

#include "app/campaign.hpp"
#include "app/draft.hpp"
#include "app/plans.hpp"
#include "config/presets.hpp"

namespace profiler::tui
{

enum class View
{
    Menu,
    Editor,
    Run,
    Results,
    Overhead
};

// Stan środowiska: Docker, kontener bazy i połączenie z PostgreSQL.
struct EnvironmentStatus
{
    bool probed = false;
    bool probing = false;
    bool docker_ok = false;
    bool container_running = false;
    bool database_ok = false;
    std::string docker_text;
    std::string database_text;

    bool ready() const { return docker_ok && container_running && database_ok; }
};

// Wspólny stan aplikacji; widoki trzymają do niego referencję, a odświeżanie i nawigacja to
// wstrzykiwane funkcje, więc komponenty da się testować bez terminala.
struct AppContext
{
    explicit AppContext(std::filesystem::path project_root);
    ~AppContext();
    AppContext(const AppContext&) = delete;
    AppContext& operator=(const AppContext&) = delete;

    std::function<void()> refresh = [] {};
    std::function<void()> quit = [] {};
    std::function<void(View)> go = [](View) {};

    std::filesystem::path root;
    std::shared_ptr<const Catalog> catalog; // badane bazy (katalog bazy/)
    app::CampaignController controller;

    // Edytor parametrów wybranego scenariusza
    Preset preset = Preset::Oltp;
    app::ConfigDraft draft;
    std::string editor_message;

    std::string overhead_message;
    std::string run_message; // komunikat na ekranie przebiegu (np. błąd otwarcia raportu)

    mutable std::mutex environment_mutex;
    EnvironmentStatus environment;
    std::mutex probe_mutex;
    std::thread probe_thread;

    // Otwiera edytor z domyślnymi parametrami profilu dla pierwszej dostępnej bazy.
    void open_editor(Preset preset);
    // Zmienia badaną bazę w edytorze (aktualizuje nazwę eksperymentu).
    void select_database(const std::string& id);

    // Odświeża EnvironmentStatus w tle.
    void probe_environment();
    EnvironmentStatus environment_snapshot() const;

    // Uruchamia plan i przechodzi do widoku przebiegu.
    void launch(app::CampaignPlan plan);

    // To samo, ale gdy baza nie działa, plan zaczyna się od uruchomienia kontenera z limitami
    // `cpus`/`memory_mb`. Zwraca komunikat błędu (pusty = uruchomiono).
    std::string launch_with_database(app::CampaignPlan plan, double cpus, int memory_mb);

    // Otwiera plik (np. raport PDF) w domyślnym programie systemu Windows (WSL) lub Linuksa.
    // Zwraca komunikat błędu (pusty = otwarto).
    std::string open_document(const std::filesystem::path& path) const;

    app::CampaignOptions campaign_options() const;
};

} // namespace profiler::tui
