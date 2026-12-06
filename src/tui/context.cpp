#include "tui/context.hpp"

#include <format>

#include <pqxx/pqxx>

#include "monitor/docker.hpp"
#include "util/log.hpp"
#include "util/process.hpp"

namespace profiler::tui
{

AppContext::AppContext(std::filesystem::path project_root)
    : root(std::move(project_root)),
      catalog(std::make_shared<const Catalog>(load_catalog(root / "bazy"))),
      controller([this] { refresh(); })
{
}

AppContext::~AppContext()
{
    // Wątek w tle odwołuje się do kontekstu, więc kończymy go przed zniszczeniem składowych.
    if (probe_thread.joinable())
    {
        probe_thread.join();
    }
}

void AppContext::open_editor(Preset selected)
{
    preset = selected;
    const DatabaseDef* first = catalog->find("sklep");
    if (first == nullptr && !catalog->databases.empty())
    {
        first = &catalog->databases.front();
    }
    draft = app::ConfigDraft::from_config(make_preset(selected, first != nullptr ? first->id : "sklep"));
    editor_message.clear();
    probe_environment();
    go(View::Editor);
}

void AppContext::select_database(const std::string& id)
{
    draft.database_id = id;
    draft.name = preset_experiment_name(preset, id);
}

EnvironmentStatus AppContext::environment_snapshot() const
{
    const std::lock_guard lock(environment_mutex);
    return environment;
}

void AppContext::probe_environment()
{
    {
        const std::lock_guard lock(environment_mutex);
        if (environment.probing)
        {
            return;
        }
        environment.probing = true;
    }

    const std::lock_guard start_lock(probe_mutex);
    if (probe_thread.joinable())
    {
        probe_thread.join();
    }
    probe_thread = std::thread(
        [this]
        {
            EnvironmentStatus status;
            status.probed = true;

            const DockerSettings docker_settings = make_preset(Preset::Oltp).docker;
            try
            {
                DockerClient docker(docker_settings);
                status.docker_text = docker.server_version();
                status.docker_ok = true;
                const ContainerInfo info = docker.inspect();
                status.container_running = info.running;
            }
            catch (const std::exception& error)
            {
                status.docker_text = std::string("niedostępny: ") + error.what();
            }

            try
            {
                const std::string conninfo = resolve_conninfo({}) + " connect_timeout=3";
                pqxx::connection connection{conninfo};
                pqxx::nontransaction tx{connection};
                const auto version = tx.query_value<std::string>("SHOW server_version");
                status.database_ok = true;
                status.database_text = "PostgreSQL " + version;
            }
            catch (const std::exception& error)
            {
                status.database_text = std::string("brak połączenia: ") + error.what();
            }

            {
                const std::lock_guard lock(environment_mutex);
                environment = std::move(status);
            }
            refresh();
        });
}

app::CampaignOptions AppContext::campaign_options() const
{
    app::CampaignOptions options;
    options.catalog = catalog;
    return options;
}

std::string AppContext::open_document(const std::filesystem::path& path) const
{
    if (!std::filesystem::exists(path))
    {
        return "Plik nie istnieje: " + path.string();
    }
    std::string windows_path;
    const ProcessResult converted =
        run_process({.argv = {"wslpath", "-w", std::filesystem::absolute(path).string()},
                     .on_line = [&](std::string_view line) { windows_path = line; }});
    const std::vector<std::string> argv =
        converted.started && converted.exit_code == 0 && !windows_path.empty()
            ? std::vector<std::string>{"explorer.exe", windows_path}
            : std::vector<std::string>{"xdg-open", path.string()};
    if (!run_process({.argv = argv}).started)
    {
        return "Nie można otworzyć pliku (brak " + argv.front() + "): " + path.string();
    }
    return {};
}

void AppContext::launch(app::CampaignPlan plan)
{
    run_message.clear();
    controller.start(std::move(plan), campaign_options());
    go(View::Run);
}

} // namespace profiler::tui

namespace profiler::tui
{

std::string AppContext::launch_with_database(app::CampaignPlan plan, double cpus, int memory_mb)
{
    const EnvironmentStatus env = environment_snapshot();
    if (!env.probed || env.probing)
    {
        probe_environment();
        return "Sprawdzam środowisko - spróbuj ponownie za chwilę.";
    }
    if (!env.ready())
    {
        if (!env.docker_ok)
        {
            return "Docker jest niedostępny: " + env.docker_text;
        }
        if (!std::filesystem::exists(root / ".env"))
        {
            return "Brak pliku .env z danymi bazy (POSTGRES_USER, POSTGRES_PASSWORD, POSTGRES_DB) "
                   "w katalogu projektu.";
        }
        plan.pre_steps.insert(plan.pre_steps.begin(),
                              app::make_database_start_step(root, cpus, memory_mb));
    }
    launch(std::move(plan));
    return {};
}

} // namespace profiler::tui
