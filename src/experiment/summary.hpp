#pragma once

#include <cstdint>
#include <vector>

namespace profiler
{

struct LatencySummary
{
    std::size_t count = 0;
    double mean_ms = 0;
    double p50_ms = 0;
    double p95_ms = 0;
    double p99_ms = 0;
};

// Podsumowanie opóźnień (milisekundy) metodą najbliższej rangi. Wektor zostanie przestawiony.
LatencySummary summarize_latencies(std::vector<double>& latencies_ms);

} // namespace profiler
