#pragma once

#include <atomic>
#include <filesystem>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

#include "catalog/database_def.hpp"
#include "config/config.hpp"
#include "experiment/observer.hpp"
#include "experiment/run_parameters.hpp"
#include "experiment/run_writer.hpp"
#include "monitor/docker.hpp"

namespace profiler
{

class RunCancelled : public std::runtime_error
{
public:
    RunCancelled() : std::runtime_error("Przerwano przez użytkownika") {}
};

struct RunnerOptions
{
    Config config;
    std::shared_ptr<const Catalog> catalog; // dostępne bazy (bazy/)
    bool reuse_data =
        true; // pomiń ładowanie, jeśli w bazie są już dane o tej samej skali i ziarnie
    bool resume = true;     // pomiń przebiegi, które już mają zapisane wyniki
    bool compress = true;   // CSV kompresowane gzipem
    int settle_seconds = 3; // pauza po przygotowaniu środowiska, przed każdym przebiegiem
    RunObserver* observer = nullptr; // opcjonalny odbiornik zdarzeń (np. interfejs)
};

// Orkiestrator eksperymentu: przygotowuje środowisko (dane, limity kontenera), uruchamia
// generator obciążenia i próbkowanie zasobów na wspólnej osi czasu i zapisuje wyniki.
class ExperimentRunner
{
public:
    explicit ExperimentRunner(RunnerOptions options);
    ~ExperimentRunner();

    // Wykonuje przebiegi po kolei. Błąd pojedynczego przebiegu jest logowany, a kampania trwa
    // dalej; trzy błędy z rzędu przerywają ją (zwykle oznacza to awarię środowiska).
    CampaignSummary run_all(const std::vector<RunParameters>& runs);

    RunReport run_one(const RunParameters& parameters);

    // Ustawia flagę przerwania (bezpieczne do wywołania z obsługi sygnału).
    static void request_cancel() noexcept;
    static bool cancelled() noexcept;
    static void reset_cancel() noexcept;

private:
    void prepare_environment(const RunParameters& parameters);
    void notify_stage(RunStage stage, const std::string& detail) const;

    RunnerOptions options_;
    std::string conninfo_;    // serwer (baza z pliku .env)
    std::string db_conninfo_; // baza badanej bazy (profiler_<id>)
    const DatabaseDef* def_ = nullptr;
    std::unique_ptr<DockerClient> docker_;
    std::optional<SchemaVariant> loaded_variant_;
    std::optional<std::pair<double, int>> applied_limits_;
    std::size_t run_index_ = 0;
    std::size_t run_total_ = 0;
};

} // namespace profiler
