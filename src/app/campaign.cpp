#include "app/campaign.hpp"

#include <algorithm>
#include <format>

#include "util/log.hpp"
#include "util/process.hpp"

namespace profiler::app
{

namespace
{

constexpr std::size_t kLogLines = 400;

std::string level_prefix(log::Level level)
{
    switch (level)
    {
    case log::Level::Warning:
        return "[!] ";
    case log::Level::Error:
        return "[X] ";
    default:
        return "";
    }
}

} // namespace

CampaignController::CampaignController(Notify notify) : notify_(std::move(notify)) {}

CampaignController::~CampaignController()
{
    cancel();
    wait();
}

void CampaignController::changed()
{
    if (notify_)
    {
        notify_();
    }
}

void CampaignController::append_log(const std::string& line)
{
    {
        const std::lock_guard lock(mutex_);
        state_.log.push_back(line);
        while (state_.log.size() > kLogLines)
        {
            state_.log.pop_front();
        }
    }
    changed();
}

void CampaignController::start(CampaignPlan plan, CampaignOptions options)
{
    if (active_.exchange(true))
    {
        throw std::logic_error("Poprzedni plan jeszcze trwa");
    }
    wait();

    {
        const std::lock_guard lock(mutex_);
        state_ = {};
        state_.phase = CampaignPhase::Running;
        state_.title = plan.title;
        state_.report_path = plan.report_path;
        for (const CampaignJob& job : plan.jobs)
        {
            state_.total_runs += job.runs.size();
        }
        for (const PostStep& step : plan.post_steps)
        {
            state_.steps.push_back({step.title, "oczekuje"});
        }
        started_at_ = std::chrono::steady_clock::now();
        finished_at_ = {};
    }
    cancel_ = false;
    ExperimentRunner::reset_cancel();
    worker_ = std::thread([this, plan = std::move(plan), options]() mutable
                          { run(std::move(plan), options); });
    changed();
}

void CampaignController::cancel()
{
    cancel_ = true;
    if (active_)
    {
        ExperimentRunner::request_cancel();
    }
}

void CampaignController::wait()
{
    if (worker_.joinable())
    {
        worker_.join();
    }
}

bool CampaignController::active() const
{
    return active_.load();
}

CampaignSnapshot CampaignController::snapshot() const
{
    const std::lock_guard lock(mutex_);
    CampaignSnapshot copy = state_;
    const bool in_progress =
        state_.phase == CampaignPhase::Running || state_.phase == CampaignPhase::PostProcessing;
    if (state_.phase != CampaignPhase::Idle)
    {
        const bool finished_known = finished_at_ >= started_at_;
        const auto end =
            (in_progress || !finished_known) ? std::chrono::steady_clock::now() : finished_at_;
        copy.elapsed_s = std::chrono::duration<double>(end - started_at_).count();
    }
    if (in_progress)
    {
        const std::size_t done = state_.done_runs();
        if (done > 0 && state_.total_runs > done)
        {
            copy.eta_s = copy.elapsed_s / static_cast<double>(done) *
                         static_cast<double>(state_.total_runs - done);
        }
    }
    return copy;
}

void CampaignController::on_run_start(std::size_t, std::size_t, const RunParameters& parameters)
{
    {
        const std::lock_guard lock(mutex_);
        state_.current_key = make_run_key(parameters);
        state_.has_live = false;
        state_.stage = RunStage::PreparingData;
        state_.stage_detail.clear();
    }
    changed();
}

void CampaignController::on_stage(RunStage stage, const std::string& detail)
{
    {
        const std::lock_guard lock(mutex_);
        state_.stage = stage;
        state_.stage_detail = detail;
    }
    changed();
}

void CampaignController::on_live(const LiveStats& live)
{
    {
        const std::lock_guard lock(mutex_);
        state_.live = live;
        state_.has_live = true;
    }
    changed();
}

void CampaignController::on_run_finished(std::size_t, const RunParameters& parameters,
                                         const RunReport& report)
{
    {
        const std::lock_guard lock(mutex_);
        ++state_.completed;
        state_.has_live = false;
        state_.rows.push_back({make_run_key(parameters), "ok", report.throughput_ops,
                               report.window.p50_ms, report.window.p95_ms, report.window.p99_ms,
                               report.window_failed, ""});
    }
    changed();
}

void CampaignController::on_run_skipped(std::size_t, const RunParameters& parameters)
{
    {
        const std::lock_guard lock(mutex_);
        ++state_.skipped;
        state_.rows.push_back(
            {make_run_key(parameters), "pominięto", 0, 0, 0, 0, 0, "wyniki już istnieją"});
    }
    changed();
}

void CampaignController::on_run_failed(std::size_t, const RunParameters& parameters,
                                       const std::string& message)
{
    {
        const std::lock_guard lock(mutex_);
        ++state_.failed;
        state_.has_live = false;
        state_.rows.push_back({make_run_key(parameters), "błąd", 0, 0, 0, 0, 0, message});
    }
    changed();
}

void CampaignController::run(CampaignPlan plan, CampaignOptions options)
{
    log::set_sink([this](log::Level level, std::string_view message)
                  { append_log(level_prefix(level) + std::string(message)); });

    std::string error;
    bool measurements_ok = true;
    try
    {
        for (const PostStep& step : plan.pre_steps)
        {
            if (cancel_)
            {
                break;
            }
            append_log("== " + step.title);
            const ProcessResult result = run_process(
                {.argv = step.argv,
                 .environment = step.environment,
                 .on_line = [this](std::string_view line) { append_log(std::string(line)); },
                 .cancel = &cancel_});
            if (!cancel_ && (!result.started || result.exit_code != 0))
            {
                throw std::runtime_error(std::format("Krok '{}' nie powiódł się (kod {})",
                                                     step.title, result.exit_code));
            }
        }
        for (const CampaignJob& job : plan.jobs)
        {
            if (cancel_)
            {
                break;
            }
            if (!job.label.empty())
            {
                append_log("== " + job.label);
            }
            RunnerOptions runner_options;
            runner_options.config = job.config;
            runner_options.catalog = options.catalog;
            runner_options.settle_seconds = options.settle_seconds;
            runner_options.compress = options.compress;
            runner_options.resume = job.resume;
            runner_options.observer = this;

            ExperimentRunner runner(runner_options);
            const CampaignSummary summary = runner.run_all(job.runs);
            if (summary.failed > 0 && summary.completed == 0 && summary.skipped == 0)
            {
                measurements_ok = false;
                error = "Żaden przebieg nie zakończył się powodzeniem - sprawdź log (baza, Docker, "
                        "połączenie).";
                break;
            }
        }
    }
    catch (const std::exception& e)
    {
        measurements_ok = false;
        error = e.what();
        log::error("{}", e.what());
    }

    if (cancel_)
    {
        const std::lock_guard lock(mutex_);
        state_.phase = CampaignPhase::Cancelled;
    }
    else if (!measurements_ok)
    {
        const std::lock_guard lock(mutex_);
        state_.phase = CampaignPhase::Failed;
        state_.error = error;
    }
    else
    {
        {
            const std::lock_guard lock(mutex_);
            state_.phase = CampaignPhase::PostProcessing;
        }
        changed();
        run_post_steps(plan);
    }

    log::set_sink({});
    {
        const std::lock_guard lock(mutex_);
        finished_at_ = std::chrono::steady_clock::now();
    }
    active_ = false;
    changed();
}

void CampaignController::run_post_steps(const CampaignPlan& plan)
{
    bool ok = true;
    for (std::size_t i = 0; i < plan.post_steps.size() && ok && !cancel_; ++i)
    {
        const PostStep& step = plan.post_steps[i];
        {
            const std::lock_guard lock(mutex_);
            state_.steps[i].state = "w toku";
        }
        append_log("== " + step.title);
        changed();

        const ProcessResult result = run_process({.argv = step.argv,
                                                  .environment = step.environment,
                                                  .on_line = [&](std::string_view line)
                                                  { append_log(std::string(line)); },
                                                  .cancel = &cancel_});

        ok = result.started && result.exit_code == 0;
        {
            const std::lock_guard lock(mutex_);
            state_.steps[i].state = ok ? "gotowe" : "błąd";
            if (!result.started)
            {
                state_.error = "Nie udało się uruchomić: " + step.argv.front();
            }
            else if (!ok && !result.cancelled)
            {
                state_.error =
                    std::format("Krok '{}' zakończył się kodem {}", step.title, result.exit_code);
            }
        }
        changed();
    }

    const std::lock_guard lock(mutex_);
    state_.phase =
        cancel_ ? CampaignPhase::Cancelled : (ok ? CampaignPhase::Finished : CampaignPhase::Failed);
}

} // namespace profiler::app
