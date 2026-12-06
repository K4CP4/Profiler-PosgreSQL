#pragma once

#include <atomic>
#include <deque>
#include <filesystem>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include "config/config.hpp"
#include "experiment/observer.hpp"
#include "experiment/run_parameters.hpp"
#include "experiment/runner.hpp"

namespace profiler::app
{

// Zewnętrzny krok po pomiarach (analiza i raport w Pythonie).
struct PostStep
{
    std::string title;
    std::vector<std::string> argv;
    std::map<std::string, std::string> environment;
};

// Zestaw przebiegów wykonywanych jednym orkiestratorem (jedna konfiguracja monitoringu i katalog).
struct CampaignJob
{
    std::string label;
    Config config;
    std::vector<RunParameters> runs;
    bool resume = true;
};

struct CampaignPlan
{
    std::string title;
    std::vector<PostStep> pre_steps; // np. uruchomienie kontenera bazy; błąd przerywa plan
    std::vector<CampaignJob> jobs;
    std::vector<PostStep> post_steps;
    std::filesystem::path report_path; // pokazywana po zakończeniu
};

struct RunRow
{
    std::string key;
    std::string status; // "ok", "pominięto", "błąd"
    double throughput_ops = 0;
    double p50_ms = 0;
    double p95_ms = 0;
    double p99_ms = 0;
    std::uint64_t failed = 0;
    std::string detail;
};

struct StepStatus
{
    std::string title;
    std::string state; // "oczekuje", "w toku", "gotowe", "błąd"
};

enum class CampaignPhase
{
    Idle,
    Running,
    PostProcessing,
    Finished,
    Failed,
    Cancelled
};

struct CampaignSnapshot
{
    CampaignPhase phase = CampaignPhase::Idle;
    std::string title;
    std::size_t total_runs = 0;
    int completed = 0;
    int skipped = 0;
    int failed = 0;
    std::string current_key;
    RunStage stage = RunStage::PreparingData;
    std::string stage_detail;
    bool has_live = false;
    LiveStats live;
    std::vector<RunRow> rows;
    std::deque<std::string> log;
    std::vector<StepStatus> steps;
    std::string error;
    double elapsed_s = 0;
    double eta_s = -1; // < 0: nieznany
    std::filesystem::path report_path;

    std::size_t done_runs() const { return static_cast<std::size_t>(completed + skipped + failed); }
};

struct CampaignOptions
{
    std::shared_ptr<const Catalog> catalog;
    int settle_seconds = 3;
    bool compress = true;
};

// Wykonuje plan w osobnym wątku: kolejne zadania orkiestratora, a po nich kroki analizy w Pythonie.
// Udostępnia spójną migawkę stanu dla interfejsu i powiadamia o zmianach (z dowolnego wątku).
class CampaignController : public RunObserver
{
public:
    using Notify = std::function<void()>;

    explicit CampaignController(Notify notify = {});
    ~CampaignController() override;

    CampaignController(const CampaignController&) = delete;
    CampaignController& operator=(const CampaignController&) = delete;

    // Rzuca std::logic_error, gdy poprzedni plan jeszcze trwa.
    void start(CampaignPlan plan, CampaignOptions options = {});
    // Prosi o przerwanie (bieżący przebieg nie jest zapisywany); nie blokuje.
    void cancel();
    // Czeka na zakończenie wątku roboczego.
    void wait();

    bool active() const;
    CampaignSnapshot snapshot() const;

    // RunObserver
    void on_campaign_start(const std::vector<RunParameters>&) override {}
    void on_run_start(std::size_t index, std::size_t total,
                      const RunParameters& parameters) override;
    void on_stage(RunStage stage, const std::string& detail) override;
    void on_live(const LiveStats& live) override;
    void on_run_finished(std::size_t index, const RunParameters& parameters,
                         const RunReport& report) override;
    void on_run_skipped(std::size_t index, const RunParameters& parameters) override;
    void on_run_failed(std::size_t index, const RunParameters& parameters,
                       const std::string& message) override;

private:
    void run(CampaignPlan plan, CampaignOptions options);
    void run_post_steps(const CampaignPlan& plan);
    void append_log(const std::string& line);
    void changed();

    Notify notify_;
    mutable std::mutex mutex_;
    CampaignSnapshot state_;
    std::chrono::steady_clock::time_point started_at_;
    std::chrono::steady_clock::time_point finished_at_;
    std::thread worker_;
    std::atomic<bool> cancel_{false};
    std::atomic<bool> active_{false};
};

} // namespace profiler::app
