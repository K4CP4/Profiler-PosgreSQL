"""Wskaźniki wydajności wyliczane z surowych danych pomiarowych.

Czasy w tabelach są w sekundach od chwili zwolnienia wątków obciążenia (release_ns), więc
zapytania i próbki Docker API leżą na jednej osi czasu. Wskaźniki liczone są w oknie pomiarowym
(po rozgrzewce, przed schłodzeniem): czas zapytań, przepustowość, błędy, CPU, pamięć, I/O dysku
kontenera oraz narzut własny profilera.
"""

from __future__ import annotations

import numpy as np
import pandas as pd

from loading import Run

MB = 1024 * 1024
NS = 1e9

# Wartości krytyczne rozkładu t-Studenta (dwustronnie, 95%) dla df = 1..30.
_T_95 = [
    12.706, 4.303, 3.182, 2.776, 2.571, 2.447, 2.365, 2.306, 2.262, 2.228,
    2.201, 2.179, 2.160, 2.145, 2.131, 2.120, 2.110, 2.101, 2.093, 2.086,
    2.080, 2.074, 2.069, 2.064, 2.060, 2.056, 2.052, 2.048, 2.045, 2.042,
]  # fmt: skip

PARAMETER_KEYS = ["database", "schema_variant", "scenario", "threads", "cpu_limit", "memory_limit_mb"]


def t_critical_95(n: int) -> float:
    """Wartość krytyczna t dla przedziału ufności 95% średniej z n próbek."""
    if n < 2:
        return float("nan")
    return _T_95[n - 2] if n - 1 <= len(_T_95) else 1.96


def window_queries(run: Run) -> pd.DataFrame:
    """Operacje, które rozpoczęły się w oknie pomiarowym (bez rozgrzewki i schłodzenia)."""
    q = run.queries
    return q[(q["start_s"] >= run.measure_start_s) & (q["start_s"] < run.measure_end_s)]


def query_summary(run: Run) -> dict[str, float]:
    """Przepustowość, błędy i opóźnienia (tylko udane operacje) w oknie pomiarowym."""
    window = window_queries(run)
    ok = window[window["outcome"] == "ok"]
    latency = ok["latency_ms"].to_numpy()
    if len(latency):
        p50, p95, p99 = np.percentile(latency, [50, 95, 99], method="inverted_cdf")
    else:
        p50 = p95 = p99 = float("nan")
    return {
        "operations": len(window),
        "errors": len(window) - len(ok),
        "error_rate": (len(window) - len(ok)) / len(window) if len(window) else 0.0,
        "throughput_ops": len(ok) / run.measure_seconds,
        "mean_ms": float(latency.mean()) if len(latency) else float("nan"),
        "p50_ms": float(p50),
        "p95_ms": float(p95),
        "p99_ms": float(p99),
    }


def resource_rates(run: Run) -> pd.DataFrame:
    """Zasoby kontenera z różnic kolejnych liczników Docker API.

    Każdy wiersz opisuje przedział między dwiema próbkami; t_s to jego środek.
    """
    r = run.resources.sort_values("docker_read_unix_ns").reset_index(drop=True)
    if len(r) < 2:
        return pd.DataFrame()

    dt = r["docker_read_unix_ns"].diff() / NS
    working_set = (r["memory_usage_bytes"] - r["memory_inactive_file_bytes"]) / MB
    rates = pd.DataFrame(
        {
            "t_s": (r["t_s"] + r["t_s"].shift()) / 2,
            "cpu_cores": r["cpu_total_ns"].diff() / NS / dt,
            "memory_working_set_mb": (working_set + working_set.shift()) / 2,
            "io_read_mb_s": r["blkio_read_bytes"].diff() / MB / dt,
            "io_write_mb_s": r["blkio_write_bytes"].diff() / MB / dt,
        }
    ).iloc[1:]
    limit_cpus = run.metadata["container"].get("cpus") or float("nan")  # 0 = brak limitu
    rates["cpu_pct_of_limit"] = rates["cpu_cores"] / limit_cpus * 100
    return rates.reset_index(drop=True)


def resource_summary(run: Run) -> dict[str, float]:
    """Średnie zasobów kontenera w oknie pomiarowym (pusty słownik, gdy brak próbek)."""
    rates = resource_rates(run)
    if rates.empty:
        return {}
    window = rates[(rates["t_s"] >= run.measure_start_s) & (rates["t_s"] < run.measure_end_s)]
    if window.empty:
        return {}
    columns = ["cpu_cores", "cpu_pct_of_limit", "memory_working_set_mb", "io_read_mb_s", "io_write_mb_s"]
    return {f"{column}_mean": float(window[column].mean()) for column in columns}


def timeline(run: Run, bin_s: float = 1.0) -> pd.DataFrame:
    """Oś czasu przebiegu: przepustowość i p95 w przedziałach oraz zasoby w tych samych chwilach."""
    q = run.queries[run.queries["start_s"] >= 0]
    ok = q[q["outcome"] == "ok"]
    bins = np.floor(ok["start_s"] / bin_s) * bin_s
    frame = (
        ok.groupby(bins)["latency_ms"]
        .agg(ops_per_s=lambda x: len(x) / bin_s, p95_ms=lambda x: x.quantile(0.95))
        .rename_axis("t_s")
        .reset_index()
    )
    frame["t_s"] += bin_s / 2

    resource_columns = ["cpu_cores", "memory_working_set_mb", "io_write_mb_s"]
    rates = resource_rates(run)
    if rates.empty:
        frame[resource_columns] = np.nan
    else:
        interval_s = run.metadata["config"]["monitoring"]["interval_ms"] / 1000.0
        frame = pd.merge_asof(
            frame, rates[["t_s", *resource_columns]], on="t_s", direction="nearest", tolerance=max(bin_s, interval_s)
        )
    frame["phase"] = np.select(
        [frame["t_s"] < run.measure_start_s, frame["t_s"] < run.measure_end_s],
        ["warmup", "measure"],
        default="cooldown",
    )
    return frame


def profiler_usage_summary(run: Run) -> dict[str, float]:
    """Narzut własny profilera: procesor i pamięć zużyte przez program w trakcie przebiegu."""
    usage = run.metadata["profiler_usage"]
    wall = usage["wall_s"]
    operations = run.metadata["workload"]["operations_total"]
    process_cpu = usage["process_user_cpu_s"] + usage["process_system_cpu_s"]
    return {
        "profiler_cpu_cores": process_cpu / wall,
        "profiler_workload_cpu_cores": usage["workload_threads_cpu_s"] / wall,
        "profiler_docker_sampler_cpu_pct": usage["docker_sampler_cpu_s"] / wall * 100,
        "profiler_max_rss_mb": usage["max_rss_kb"] / 1024,
        "profiler_cpu_us_per_op": usage["workload_threads_cpu_s"] / operations * 1e6 if operations else float("nan"),
    }


def summarize_run(run: Run) -> dict:
    """Jeden płaski wiersz: parametry przebiegu, tryb monitoringu i wszystkie wskaźniki."""
    monitoring = run.metadata["config"]["monitoring"]
    return {
        "run_id": run.run_id,
        "experiment": run.metadata["experiment"],
        **run.parameters,
        "monitor_docker": bool(monitoring["enabled"]),
        "monitor_interval_ms": monitoring["interval_ms"],
        **query_summary(run),
        **resource_summary(run),
        **profiler_usage_summary(run),
    }


def aggregate_repetitions(runs: pd.DataFrame) -> pd.DataFrame:
    metrics = [
        c
        for c in runs.select_dtypes("number").columns
        if c not in PARAMETER_KEYS and c not in ("repetition", "monitor_interval_ms")
    ]
    grouped = runs.groupby(PARAMETER_KEYS)
    mean = grouped[metrics].mean()
    std = grouped[metrics].std().add_suffix("_std")
    n = grouped.size().rename("repetitions")
    out = pd.concat([mean, std, n], axis=1).reset_index()
    crit = out["repetitions"].map(t_critical_95)
    ci = pd.DataFrame({f"{m}_ci95": crit * out[f"{m}_std"] / np.sqrt(out["repetitions"]) for m in metrics})
    return pd.concat([out, ci], axis=1)
