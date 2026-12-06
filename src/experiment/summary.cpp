#include "experiment/summary.hpp"

#include <algorithm>
#include <cmath>
#include <numeric>

namespace profiler
{

LatencySummary summarize_latencies(std::vector<double>& latencies_ms)
{
    LatencySummary summary;
    summary.count = latencies_ms.size();
    if (latencies_ms.empty())
    {
        return summary;
    }

    summary.mean_ms = std::accumulate(latencies_ms.begin(), latencies_ms.end(), 0.0) /
                      static_cast<double>(latencies_ms.size());

    const auto percentile = [&](double p)
    {
        // Najbliższa ranga: element o numerze ceil(p/100 * n) (liczone od 1).
        const auto rank = static_cast<std::size_t>(
            std::max(1.0, std::ceil(p / 100.0 * static_cast<double>(latencies_ms.size()))));
        const auto nth = latencies_ms.begin() + static_cast<std::ptrdiff_t>(rank - 1);
        std::nth_element(latencies_ms.begin(), nth, latencies_ms.end());
        return *nth;
    };
    summary.p50_ms = percentile(50);
    summary.p95_ms = percentile(95);
    summary.p99_ms = percentile(99);
    return summary;
}

} // namespace profiler
