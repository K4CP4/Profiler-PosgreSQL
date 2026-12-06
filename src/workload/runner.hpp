#pragma once

#include <chrono>
#include <cstdint>
#include <filesystem>
#include <map>
#include <memory>
#include <string>

#include "config/config.hpp"
#include "catalog/database_def.hpp"
#include "workload/record.hpp"

namespace profiler
{

struct WorkloadSettings
{
    std::string conninfo; // połączenie z bazą badanej bazy (profiler_<id>)
    const DatabaseDef* def = nullptr;
    SchemaVariant variant = SchemaVariant::Nf3;
    Scenario scenario = Scenario::JoinRead;
    int threads = 1;
    int scale = 1;
    std::uint64_t seed = 0;
    std::chrono::milliseconds statement_timeout{30000};
};

// Generator obciążenia: `threads` wątków roboczych, każdy z własnym połączeniem, wykonuje w
// pętli zamkniętej (bez czasu namysłu) operacje scenariusza i zapisuje wynik każdej z nich.
//
// Cykl życia: start() (połączenia i przygotowanie zapytań, wątki czekają) -> release() (wszystkie
// wątki ruszają jednocześnie) -> stop() (zatrzymanie i dołączenie wątków). Granice faz pomiaru
// (warm-up, pomiar, cool-down) wyznacza wywołujący na wspólnej osi czasu steady_now_ns();
// rekordy zawierają czas startu każdej operacji, więc można je później przyciąć do okna pomiaru.
class WorkloadRunner
{
public:
    explicit WorkloadRunner(WorkloadSettings settings);
    ~WorkloadRunner();

    WorkloadRunner(const WorkloadRunner&) = delete;
    WorkloadRunner& operator=(const WorkloadRunner&) = delete;

    // Rzuca wyjątek, jeśli którykolwiek wątek nie zdołał się połączyć lub przygotować zapytań.
    void start();
    void release();
    void stop();

    // Moment zwolnienia wątków (steady_now_ns()).
    std::int64_t released_at_ns() const noexcept;

    // Liczba zakończonych operacji (wszystkie wątki); bezpieczne do odczytu w trakcie pracy.
    std::uint64_t completed_operations() const noexcept;

    // Liczba operacji zakończonych błędem (wszystkie wątki); bezpieczne do odczytu w trakcie pracy.
    std::uint64_t failed_operations() const noexcept;

    int threads() const noexcept;

    // Rekordy wątku; dostępne po stop().
    const RecordBuffer& records(int thread) const;

    // Łączny czas procesora wątków roboczych (od startu do końca pętli); dostępne po stop().
    double worker_cpu_seconds() const;

    // Pierwszy komunikat błędu każdej kategorii (ze wszystkich wątków); dostępne po stop().
    std::map<Outcome, std::string> first_errors() const;

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace profiler
