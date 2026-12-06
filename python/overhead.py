"""Ocena narzutu własnego profilera; wynik to raport PDF <out>/overhead.pdf.

Dwie oceny:
  1. Wpływ monitoringu: to samo obciążenie bez monitoringu i z próbkowaniem Docker API co 1000,
     100 i 10 ms. Różnica przepustowości i opóźnień względem trybu bez monitoringu
     (z przedziałem ufności 95% różnicy średnich, przybliżenie Welcha-Satterthwaite'a).
  2. Wydajność generatora: to samo zapytanie wykonane przez profiler i przez pgbench (opcjonalnie).
Dodatkowo raport podaje procesor i pamięć zużywane przez sam profiler.

Użycie:
    python overhead.py --runs wyniki/narzut/processed/runs.csv [--pgbench .../pgbench.csv] [--out wyniki/narzut/report]
"""

from __future__ import annotations

import argparse
import math
from pathlib import Path

import matplotlib

matplotlib.use("Agg")
import matplotlib.pyplot as plt  # noqa: E402
import numpy as np  # noqa: E402
import pandas as pd  # noqa: E402

from metrics_stats import PARAMETER_KEYS as KEYS  # noqa: E402
from metrics_stats import t_critical_95  # noqa: E402
from pdf_utils import Pdf  # noqa: E402
from visualization import SCENARIO_LABELS, VARIANT_LABELS  # noqa: E402

BASELINE = "bez monitoringu"
METRICS = [
    "throughput_ops", "p50_ms", "p95_ms", "p99_ms", "cpu_cores_mean", "monitor_interval_ms",
    "profiler_cpu_cores", "profiler_docker_sampler_cpu_pct", "profiler_max_rss_mb", "profiler_cpu_us_per_op",
]  # fmt: skip
TABLE_HEADER = [
    "tryb monitoringu", "powt.", "op/s", "Δ op/s [%]", "p95 [ms]", "Δ p95 [%]",
    "CPU profilera\n[rdzenie]", "CPU Docker\n[% rdzenia]", "RSS\n[MB]",
]  # fmt: skip
TABLE_WIDTHS = [0.2, 0.05, 0.08, 0.14, 0.09, 0.14, 0.1, 0.1, 0.07]
PGBENCH_HEADER = [
    "wariant", "scenariusz", "wątki", "profiler\n[op/s]", "pgbench\n[op/s]", "stosunek", "p95 profiler\n[ms]", "p95 pgbench\n[ms]",
]  # fmt: skip
PGBENCH_WIDTHS = [0.07, 0.2, 0.06, 0.13, 0.13, 0.09, 0.15, 0.15]


def monitoring_label(docker: bool, interval_ms: float) -> str:
    return f"Docker, co {int(interval_ms)} ms" if docker else BASELINE


def add_monitoring_label(runs: pd.DataFrame) -> pd.DataFrame:
    labels = [monitoring_label(bool(d), i) for d, i in zip(runs["monitor_docker"], runs["monitor_interval_ms"])]
    return runs.assign(monitoring=labels)


def welch_difference(mean_a, std_a, n_a, mean_b, std_b, n_b) -> tuple[float, float]:
    """Różnica średnich (a - b) i połowa 95% przedziału ufności (przybliżenie Welcha-Satterthwaite'a)."""
    if min(n_a, n_b) < 2:
        return mean_a - mean_b, float("nan")
    var_a, var_b = std_a**2 / n_a, std_b**2 / n_b
    se = math.sqrt(var_a + var_b)
    if se == 0:
        return mean_a - mean_b, 0.0
    df = (var_a + var_b) ** 2 / (var_a**2 / (n_a - 1) + var_b**2 / (n_b - 1))
    return mean_a - mean_b, t_critical_95(int(df) + 1) * se


def is_significant(delta: float, ci: float) -> bool:
    return bool(pd.notna(delta) and pd.notna(ci) and abs(delta) > ci)


def overhead_table(runs: pd.DataFrame) -> pd.DataFrame:
    """Wskaźniki każdego trybu monitoringu i jego różnica względem przebiegów bez monitoringu."""
    runs = add_monitoring_label(runs)
    present = [m for m in METRICS if m in runs.columns]
    grouped = runs.groupby([*KEYS, "monitoring"])
    stats = pd.concat(
        [grouped[present].mean(), grouped[present].std().add_suffix("_std"), grouped.size().rename("repetitions")],
        axis=1,
    ).reset_index()  # fmt: skip
    # kolejność trybów: odniesienie, potem od najrzadszego do najczęstszego próbkowania
    stats["mode_order"] = np.where(stats["monitoring"] == BASELINE, np.inf, stats["monitor_interval_ms"])
    stats = stats.sort_values([*KEYS, "mode_order"], ascending=[True] * len(KEYS) + [False])

    rows = []
    for _, group in stats.groupby(KEYS, sort=False):
        base = group[group["monitoring"] == BASELINE]
        for _, row in group.iterrows():
            out = row.to_dict()
            for metric in ("throughput_ops", "p95_ms"):
                if base.empty or row["monitoring"] == BASELINE:
                    out[f"{metric}_delta_pct"] = out[f"{metric}_delta_ci95_pct"] = float("nan")
                    continue
                b = base.iloc[0]
                diff, half = welch_difference(
                    row[metric], row[f"{metric}_std"], row["repetitions"],
                    b[metric], b[f"{metric}_std"], b["repetitions"],
                )  # fmt: skip
                out[f"{metric}_delta_pct"] = diff / b[metric] * 100
                out[f"{metric}_delta_ci95_pct"] = half / b[metric] * 100
            rows.append(out)
    return pd.DataFrame(rows)


def pgbench_comparison(runs: pd.DataFrame, pgbench: pd.DataFrame) -> pd.DataFrame:
    """Wyniki profilera i pgbench dla tych samych parametrów oraz ich stosunek.

    Z przebiegów profilera brane są te bez monitoringu (jeśli są), aby porównywać samo
    generowanie obciążenia.
    """
    runs = add_monitoring_label(runs)
    if (runs["monitoring"] == BASELINE).any():
        runs = runs[runs["monitoring"] == BASELINE]
    metrics = ["throughput_ops", "p50_ms", "p95_ms", "p99_ms"]
    ours = runs.groupby(KEYS)[metrics].mean().add_prefix("profiler_")
    theirs = pgbench.groupby(KEYS)[metrics].mean().add_prefix("pgbench_")
    joined = ours.join(theirs, how="inner").reset_index()
    joined["throughput_ratio"] = joined["profiler_throughput_ops"] / joined["pgbench_throughput_ops"]
    return joined


def plot_monitoring_overhead(group: pd.DataFrame, path: Path) -> Path:
    data = group[group["monitoring"] != BASELINE]
    fig, axes = plt.subplots(1, 3, figsize=(12, 3.2))
    panels = [
        ("throughput_ops_delta_pct", "throughput_ops_delta_ci95_pct", "Zmiana przepustowości [%]"),
        ("p95_ms_delta_pct", "p95_ms_delta_ci95_pct", "Zmiana czasu odpowiedzi p95 [%]"),
        ("profiler_docker_sampler_cpu_pct", None, "CPU próbkowania Docker [% rdzenia]"),
    ]
    for ax, (column, ci, title) in zip(axes, panels):
        ax.barh(data["monitoring"], data[column], xerr=data[ci] if ci else None, capsize=3)
        ax.axvline(0, color="black", linewidth=0.8)
        ax.set_title(title, fontsize=9)
        ax.grid(alpha=0.3)
    axes[1].set_yticklabels([])
    axes[2].set_yticklabels([])
    fig.tight_layout()
    fig.savefig(path, dpi=110)
    plt.close(fig)
    return path


def plot_pgbench(comp: pd.DataFrame, path: Path) -> Path:
    fig, axes = plt.subplots(1, 2, figsize=(10, 3.4))
    for ax, metric, title, unit in [
        (axes[0], "throughput_ops", "Przepustowość", "operacji / s"),
        (axes[1], "p95_ms", "Czas odpowiedzi p95", "ms"),
    ]:
        for label, prefix in (("profiler", "profiler_"), ("pgbench", "pgbench_")):
            data = comp.sort_values("threads")
            ax.plot(data["threads"], data[f"{prefix}{metric}"], marker="o", label=label)
        ax.set_title(title)
        ax.set_xlabel("liczba wątków / klientów")
        ax.set_ylabel(unit)
        ax.grid(alpha=0.3)
    axes[0].legend()
    fig.tight_layout()
    fig.savefig(path, dpi=110)
    plt.close(fig)
    return path


def _fmt(value, digits=2) -> str:
    return "-" if pd.isna(value) else f"{value:.{digits}f}"


def _delta(row, metric: str) -> str:
    delta, ci = row[f"{metric}_delta_pct"], row[f"{metric}_delta_ci95_pct"]
    if pd.isna(delta):
        return "-"
    return f"{delta:+.1f} ± {_fmt(ci, 1)}{' *' if is_significant(delta, ci) else ''}"


def _heading(prefix: str, database, variant, scenario, threads, cpu, memory) -> str:
    return (
        f"{prefix}{database}, {VARIANT_LABELS.get(variant, variant)}, {SCENARIO_LABELS.get(scenario, scenario)}, "
        f"{int(threads)} wątków, {cpu:g} CPU, {memory} MB RAM"
    )


INTRO = [
    "Raport ocenia, jak bardzo sam profiler zakłóca mierzone obciążenie.",
    "",
    "Pojęcia:",
    "- Tryb odniesienia: przebieg bez monitoringu (próbkowanie Docker API wyłączone); profiler tylko "
    "generuje obciążenie i mierzy czasy zapytań.",
    "- Pozostałe tryby: próbkowanie zasobów kontenera przez Docker API co 1000, 100 i 10 ms.",
    "- Δ względem trybu bez monitoringu: względna zmiana średniej przepustowości (op/s) lub czasu odpowiedzi p95 "
    "w procentach, wraz z połową przedziału ufności 95% różnicy średnich (po „±”).",
    "- Gwiazdka (*): różnica istotna statystycznie, czyli moduł Δ jest większy od połowy przedziału ufności; "
    "przedział liczony przybliżeniem Welcha-Satterthwaite'a (test t dla dwóch grup o różnych wariancjach).",
    "- CPU profilera: czas procesora zużyty przez cały proces profilera (user + system) podzielony przez czas "
    "przebiegu, w rdzeniach (1,0 = jeden w pełni zajęty rdzeń).",
    "- CPU Docker: czas procesora wątku próbkującego Docker API, w procentach jednego rdzenia; RSS: największa "
    "ilość pamięci RAM zajmowana przez proces profilera.",
    "",
    "Porównanie z pgbench (jeśli wykonano): ta sama operacja uruchomiona standardowym narzędziem pgbench. "
    "Stosunek = przepustowość profilera / przepustowość pgbench; stosunek większy od 1 oznacza, że profiler "
    "był szybszy, mniejszy od 1, że wolniejszy. Podstawą porównania jest przepustowość; percentyle opóźnień "
    "obu narzędzi mają charakter pomocniczy, ponieważ pgbench mierzy czas w pętli zdarzeń programu w C, "
    "a profiler czas wywołania biblioteki libpqxx wraz z odebraniem wyniku.",
]


def build_report(runs_csv: Path, pgbench_csv: Path | None, out_dir: Path) -> Path:
    runs = pd.read_csv(runs_csv)
    table = overhead_table(runs)
    plots = out_dir / "plots"
    plots.mkdir(parents=True, exist_ok=True)

    with Pdf(out_dir / "overhead.pdf", "Ocena narzutu profilera") as pdf:
        pdf.text_page("Ocena narzutu profilera", INTRO)

        for key, group in table.groupby(KEYS, sort=False):
            rows = [
                [
                    r["monitoring"], str(int(r["repetitions"])), _fmt(r["throughput_ops"], 0),
                    _delta(r, "throughput_ops"), _fmt(r["p95_ms"], 3), _delta(r, "p95_ms"),
                    _fmt(r.get("profiler_cpu_cores")), _fmt(r.get("profiler_docker_sampler_cpu_pct"), 3),
                    _fmt(r.get("profiler_max_rss_mb"), 1),
                ]
                for _, r in group.iterrows()
            ]  # fmt: skip
            images = []
            if (group["monitoring"] == BASELINE).any() and (group["monitoring"] != BASELINE).any():
                name = "monitoring_{}_{}_{}_t{}_c{:g}_m{}.png".format(*key[:3], int(key[3]), *key[4:])
                images.append(plot_monitoring_overhead(group, plots / name))
            pdf.table_page(_heading("", *key), TABLE_HEADER, rows, TABLE_WIDTHS, images)

        if pgbench_csv is not None and pgbench_csv.exists():
            comp = pgbench_comparison(runs, pd.read_csv(pgbench_csv))
            if not comp.empty:
                comp = comp.sort_values(KEYS)
                rows = [
                    [
                        VARIANT_LABELS.get(r["schema_variant"], r["schema_variant"]),
                        SCENARIO_LABELS.get(r["scenario"], r["scenario"]), str(int(r["threads"])),
                        _fmt(r["profiler_throughput_ops"], 0), _fmt(r["pgbench_throughput_ops"], 0),
                        _fmt(r["throughput_ratio"]), _fmt(r["profiler_p95_ms"], 3), _fmt(r["pgbench_p95_ms"], 3),
                    ]
                    for _, r in comp.iterrows()
                ]  # fmt: skip
                image = plot_pgbench(comp, plots / "pgbench_comparison.png")
                pdf.table_page("Porównanie z pgbench", PGBENCH_HEADER, rows, PGBENCH_WIDTHS, [image])
    return out_dir / "overhead.pdf"


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--runs", type=Path, default=Path("wyniki/narzut/processed/runs.csv"))
    parser.add_argument("--pgbench", type=Path, default=Path("wyniki/narzut/processed/pgbench.csv"))
    parser.add_argument("--out", type=Path, default=Path("wyniki/narzut/report"))
    args = parser.parse_args()
    print(f"Raport: {build_report(args.runs, args.pgbench, args.out)}")


if __name__ == "__main__":
    main()
