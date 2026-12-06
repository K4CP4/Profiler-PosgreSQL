#pragma once

#include <cstdint>
#include <memory>
#include <string>
#include <string_view>

#include <nlohmann/json_fwd.hpp>

#include "config/config.hpp"
#include "monitor/http.hpp"

namespace profiler
{

// Surowa próbka zasobów kontenera z Docker Engine API (GET /containers/{id}/stats).
// Liczniki są skumulowane (rosnące); wskaźniki (CPU %, MB/s) wylicza analiza z różnic
// między kolejnymi próbkami.
struct ResourceSample
{
    // Czas po stronie profilera (steady_now_ns()): tuż przed wysłaniem żądania i po
    // odebraniu pełnej odpowiedzi. Moment odczytu przez Docker leży pomiędzy nimi.
    std::int64_t request_ns = 0;
    std::int64_t response_ns = 0;
    // Pole "read" z odpowiedzi: czas odczytu liczników przez demona (UNIX, nanosekundy).
    std::int64_t docker_read_unix_ns = 0;

    std::int64_t cpu_total_ns = 0; // łączny czas procesora kontenera

    std::int64_t memory_usage_bytes = 0;
    std::int64_t memory_inactive_file_bytes = 0; // usage - inactive_file = "working set"

    std::int64_t blkio_read_bytes = 0;
    std::int64_t blkio_write_bytes = 0;
};

struct ContainerInfo
{
    std::string id;
    bool running = false;
    double cpus = 0;               // limit CPU (0 = brak limitu)
    std::int64_t memory_bytes = 0; // limit pamięci (0 = brak limitu)
};

// Czas RFC 3339 z ułamkiem sekundy ("2026-11-29T16:14:24.780729033Z") -> UNIX ns.
std::int64_t parse_rfc3339_ns(std::string_view text);

// Parsuje odpowiedź /stats. Brakujące pola (np. blkio przy innych wersjach cgroup) dają 0.
ResourceSample parse_stats(const nlohmann::json& stats);

// Klient Docker Engine API dla jednego kontenera.
class DockerClient
{
public:
    explicit DockerClient(const DockerSettings& settings);

    // Rzuca HttpError, gdy kontener nie istnieje lub demon jest niedostępny.
    ContainerInfo inspect();

    // Opis wersji demona, np. "Docker 29.9.2 (API 1.56)".
    std::string server_version();

    // Jedna próbka zasobów (one-shot, bez oczekiwania na drugi pomiar po stronie demona).
    ResourceSample sample();

    // Zmienia limity działającego kontenera (POST /containers/{id}/update). Pamięć swap jest
    // ustawiana równo z pamięcią, aby limit RAM był rzeczywistym limitem.
    void update_limits(double cpus, std::int64_t memory_bytes);

private:
    std::string container_;
    UnixHttpClient http_;
};

} // namespace profiler
