#include "app/plans.hpp"

#include <fstream>

#include "config/presets.hpp"

namespace profiler::app
{

namespace
{

std::string script(const std::filesystem::path& root, const char* name)
{
    return (root / "python" / name).string();
}

bool pgbench_supports(Scenario scenario)
{
    return scenario == Scenario::JoinRead;
}

} // namespace

std::string python_executable(const std::filesystem::path& root)
{
    const auto venv = root / ".venv" / "bin" / "python";
    return std::filesystem::exists(venv) ? venv.string() : "python3";
}

std::map<std::string, std::string> postgres_environment(const std::filesystem::path& env_file)
{
    std::map<std::string, std::string> env;
    std::ifstream file(env_file);
    for (std::string line; std::getline(file, line);)
    {
        const auto eq = line.find('=');
        if (eq == std::string::npos || line.starts_with('#'))
        {
            continue;
        }
        const std::string key = line.substr(0, eq);
        std::string value = line.substr(eq + 1);
        while (!value.empty() && (value.back() == '\r' || value.back() == ' '))
        {
            value.pop_back();
        }
        if (key == "POSTGRES_USER")
        {
            env["PGUSER"] = value;
        }
        else if (key == "POSTGRES_PASSWORD")
        {
            env["PGPASSWORD"] = value;
        }
        else if (key == "POSTGRES_DB")
        {
            env["PGDATABASE"] = value;
        }
    }
    env["PGHOST"] = "127.0.0.1";
    env["PGPORT"] = "5432";
    return env;
}

PostStep make_database_start_step(const std::filesystem::path& root, double cpus, int memory_mb)
{
    return {
        "Uruchamianie kontenera PostgreSQL",
        {"docker", "compose", "-f", (root / "docker-compose.yml").string(), "up", "-d", "--wait",
         "--force-recreate"},
        {{"CPU_LIMIT", std::format("{:g}", cpus)}, {"MEMORY_LIMIT", std::format("{}m", memory_mb)}}};
}

CampaignPlan make_standard_plan(const Config& config, bool resume,
                                const std::filesystem::path& root)
{
    const std::string python = python_executable(root);
    const std::string processed = processed_dir(config.output.raw_dir).string();
    const std::string raw = config.output.raw_dir.string();
    const std::string results = config.output.results_dir.string();

    CampaignPlan plan;
    plan.title = "Pomiary: " + config.experiment.name;
    plan.jobs.push_back({"", config, expand_matrix(config), resume});
    plan.post_steps = {
        {"Analiza wyników",
         {python, script(root, "analyze.py"), "--raw", raw, "--out", processed},
         {}},
        {"Raport PDF i wykresy",
         {python, script(root, "report.py"), "--processed", processed, "--raw", raw, "--out",
          results},
         {}},
    };
    plan.report_path = config.output.results_dir / "report.pdf";
    return plan;
}

CampaignPlan make_analysis_plan(const Config& config, const std::filesystem::path& root)
{
    CampaignPlan plan = make_standard_plan(config, true, root);
    plan.title = "Analiza: " + config.experiment.name;
    plan.jobs.clear();
    return plan;
}

CampaignPlan make_overhead_analysis_plan(const std::filesystem::path& root)
{
    const std::string python = python_executable(root);
    const std::string processed = (experiment_dir("narzut") / "processed").string();

    CampaignPlan plan;
    plan.title = "Analiza: ocena narzutu";
    plan.post_steps.push_back({"Analiza przebiegów",
                               {python, script(root, "analyze.py"), "--raw",
                                (experiment_dir("narzut") / "raw").string(), "--out", processed},
                               {}});
    std::vector<std::string> command{python,   script(root, "overhead.py"),
                                     "--runs", processed + "/runs.csv",
                                     "--out",  (experiment_dir("narzut") / "report").string()};
    if (std::filesystem::exists(processed + "/pgbench.csv"))
    {
        command.insert(command.end(), {"--pgbench", processed + "/pgbench.csv"});
    }
    plan.post_steps.push_back({"Raport narzutu (PDF)", std::move(command), {}});
    plan.report_path = experiment_dir("narzut") / "report" / "overhead.pdf";
    return plan;
}

const std::vector<OverheadMode>& overhead_modes()
{
    static const std::vector<OverheadMode> modes{
        {"none", "bez monitoringu", false, 1000},
        {"docker_1000ms", "Docker API co 1000 ms", true, 1000},
        {"docker_100ms", "Docker API co 100 ms", true, 100},
        {"docker_10ms", "Docker API co 10 ms", true, 10},
    };
    return modes;
}

CampaignPlan make_overhead_plan(const OverheadSettings& s, const std::filesystem::path& root)
{
    const auto& modes = overhead_modes();
    const std::string python = python_executable(root);

    CampaignPlan plan;
    plan.title = "Ocena narzutu profilera";

    for (int rep = 0; rep < s.repetitions; ++rep)
    {
        for (std::size_t i = 0; i < modes.size(); ++i)
        {
            // Rotacja kolejności trybów między powtórzeniami: dryf środowiska nie obciąża jednego
            // trybu.
            const OverheadMode& mode = modes[(i + static_cast<std::size_t>(rep)) % modes.size()];

            Config config = make_preset(Preset::Oltp, s.database);
            config.experiment.name = "overhead-" + mode.id;
            config.experiment.repetitions = 1;
            config.experiment.warmup_seconds = s.warmup_seconds;
            config.experiment.duration_seconds = s.duration_seconds;
            config.experiment.cooldown_seconds = 2;
            config.experiment.seed = s.seed;
            config.dataset.scale = s.scale;
            config.matrix.schema_variant = {s.variant};
            config.matrix.scenario = {s.scenario};
            config.matrix.threads = {s.threads};
            config.matrix.cpu_limit = {s.cpu_limit};
            config.matrix.memory_limit_mb = {s.memory_limit_mb};
            config.monitoring.interval_ms = mode.interval_ms;
            config.monitoring.enabled = mode.docker;
            config.output.raw_dir = experiment_dir("narzut") / "raw" / mode.id;

            RunParameters run{s.variant,   s.scenario,        s.threads,
                              s.cpu_limit, s.memory_limit_mb, rep + 1};
            plan.jobs.push_back(
                {std::format("Powtórzenie {}/{}: {}", rep + 1, s.repetitions, mode.label),
                 std::move(config),
                 {run},
                 true});
        }
    }

    const std::string processed = (experiment_dir("narzut") / "processed").string();
    plan.post_steps.push_back({"Analiza przebiegów",
                               {python, script(root, "analyze.py"), "--raw",
                                (experiment_dir("narzut") / "raw").string(), "--out", processed},
                               {}});

    const bool pgbench = s.with_pgbench && pgbench_supports(s.scenario);
    std::string pgbench_arg;
    if (pgbench)
    {
        plan.post_steps.push_back({"Porównanie z pgbench",
                                   {python,          script(root, "pgbench_baseline.py"),
                                    "--variant",     std::string(to_string(s.variant)),
                                    "--scenario",    std::string(to_string(s.scenario)),
                                    "--threads",     std::to_string(s.threads),
                                    "--duration",    std::to_string(s.duration_seconds),
                                    "--warmup",      "5",
                                    "--repetitions", std::to_string(s.repetitions),
                                    "--scale",       std::to_string(s.scale),
                                    "--bazy-dir",    (root / "bazy").string(), "--database", s.database,
                                    "--out",         processed + "/pgbench.csv",
                                    "--overwrite"},
                                   postgres_environment(root / ".env")});
        pgbench_arg = processed + "/pgbench.csv";
    }

    std::vector<std::string> overhead_cmd{python,   script(root, "overhead.py"),
                                          "--runs", processed + "/runs.csv",
                                          "--out",  (experiment_dir("narzut") / "report").string()};
    if (!pgbench_arg.empty())
    {
        overhead_cmd.insert(overhead_cmd.end(), {"--pgbench", pgbench_arg});
    }
    plan.post_steps.push_back({"Raport narzutu (PDF)", std::move(overhead_cmd), {}});
    plan.report_path = experiment_dir("narzut") / "report" / "overhead.pdf";
    return plan;
}

} // namespace profiler::app
