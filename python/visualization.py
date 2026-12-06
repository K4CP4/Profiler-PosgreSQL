"""Wykresy z przetworzonych wyników zapisywane jako PNG (matplotlib, bez okna: backend Agg).

Pliki w katalogu plots/:
  throughput_<scenariusz>_c<cpu>_m<ram>.png   przepustowość w funkcji liczby wątków
  latency_<scenariusz>_c<cpu>_m<ram>.png      opóźnienia p50, p95, p99 w funkcji liczby wątków
  resources_<scenariusz>_c<cpu>_m<ram>.png    CPU, pamięć i dysk kontenera w funkcji liczby wątków
  variants_t<wątki>_c<cpu>_m<ram>.png         porównanie wariantów 1NF/2NF/3NF
  timeline_<baza>_<wariant>_<scenariusz>_t<wątki>.png   oś czasu jednego przebiegu
"""

from __future__ import annotations

from pathlib import Path

import matplotlib

matplotlib.use("Agg")
import matplotlib.pyplot as plt  # noqa: E402
import pandas as pd  # noqa: E402

VARIANT_LABELS = {"nf1": "1NF", "nf2": "2NF", "nf3": "3NF"}
VARIANT_COLORS = {"nf1": "#2ca02c", "nf2": "#ff7f0e", "nf3": "#1f77b4"}
SCENARIO_LABELS = {
    "join_read": "odczyt z łączeniem tabel",
    "write_tx": "transakcja zapisu",
    "analytical": "zapytania analityczne",
}
PHASE_COLORS = {"warmup": "#f2f2f2", "measure": "#e8f4e8", "cooldown": "#f2f2f2"}
MAX_TIMELINES = 12  # powyżej tej liczby osi czasu pokazywany jest jeden scenariusz na bazę i wariant


def _setup_style() -> None:
    plt.rcParams.update({"figure.dpi": 110, "axes.grid": True, "grid.alpha": 0.3, "font.size": 9})


def _save(fig, path: Path) -> Path:
    fig.tight_layout()
    fig.savefig(path)
    plt.close(fig)
    return path


def _line_per_variant(ax, data: pd.DataFrame, column: str, title: str, ylabel: str) -> None:
    """Jedna linia na wariant (kolejność 1NF, 2NF, 3NF) z przedziałem ufności 95% z powtórzeń."""
    for variant, label in VARIANT_LABELS.items():
        group = data[data["schema_variant"] == variant].sort_values("threads")
        if group.empty:
            continue
        ci = group[f"{column}_ci95"]
        ax.errorbar(
            group["threads"], group[column], yerr=ci if ci.notna().any() else None,
            marker="o", capsize=3, label=label, color=VARIANT_COLORS[variant],
        )  # fmt: skip
    threads = sorted(data["threads"].unique())
    ax.set_title(title)
    ax.set_xlabel("liczba wątków")
    ax.set_ylabel(ylabel)
    ax.set_xscale("log", base=2)
    ax.set_xticks(threads, labels=[str(t) for t in threads])


def _subset(agg: pd.DataFrame, scenario: str, cpu: float, memory: int) -> pd.DataFrame:
    return agg[(agg["scenario"] == scenario) & (agg["cpu_limit"] == cpu) & (agg["memory_limit_mb"] == memory)]


def _suptitle(scenario: str, cpu: float, memory: int) -> str:
    return f"{SCENARIO_LABELS.get(scenario, scenario)} ({cpu:g} CPU, {memory} MB RAM)"


def plot_throughput_vs_threads(agg, scenario, cpu, memory, path: Path) -> Path:
    _setup_style()
    fig, ax = plt.subplots(figsize=(9, 3.2))
    _line_per_variant(ax, _subset(agg, scenario, cpu, memory), "throughput_ops", "Przepustowość", "operacji / s")
    ax.legend()
    fig.suptitle(_suptitle(scenario, cpu, memory))
    return _save(fig, path)


def plot_latency_vs_threads(agg, scenario, cpu, memory, path: Path) -> Path:
    """Mediana, p95 i p99 czasu odpowiedzi w funkcji liczby wątków."""
    _setup_style()
    data = _subset(agg, scenario, cpu, memory)
    fig, axes = plt.subplots(1, 3, figsize=(10, 3.2), sharex=True)
    for ax, (column, name) in zip(axes, [("p50_ms", "mediana"), ("p95_ms", "p95"), ("p99_ms", "p99")]):
        _line_per_variant(ax, data, column, f"Czas odpowiedzi - {name}", "ms")
    axes[0].legend()
    fig.suptitle(_suptitle(scenario, cpu, memory))
    return _save(fig, path)


def plot_resources_vs_threads(agg, scenario, cpu, memory, path: Path) -> Path:
    """Zużycie CPU, pamięci i dysku kontenera w funkcji liczby wątków."""
    _setup_style()
    data = _subset(agg, scenario, cpu, memory)
    fig, axes = plt.subplots(1, 4, figsize=(11, 3.1), sharex=True)
    _line_per_variant(axes[0], data, "cpu_cores_mean", "CPU", "rdzenie")
    axes[0].axhline(cpu, color="red", linestyle=":", label=f"limit {cpu:g}")
    _line_per_variant(axes[1], data, "memory_working_set_mb_mean", "Pamięć RAM (working set)", "MB")
    axes[1].axhline(memory, color="red", linestyle=":")
    _line_per_variant(axes[2], data, "io_read_mb_s_mean", "Dysk - odczyt", "MB/s")
    _line_per_variant(axes[3], data, "io_write_mb_s_mean", "Dysk - zapis", "MB/s")
    axes[0].legend()
    fig.suptitle(f"Zasoby kontenera - {_suptitle(scenario, cpu, memory)}")
    return _save(fig, path)


def plot_variant_comparison(agg, threads, cpu, memory, path: Path) -> Path:
    """Porównanie wariantów normalizacji dla wszystkich scenariuszy przy stałej liczbie wątków."""
    _setup_style()
    data = agg[(agg["threads"] == threads) & (agg["cpu_limit"] == cpu) & (agg["memory_limit_mb"] == memory)]
    scenarios = [s for s in SCENARIO_LABELS if s in set(data["scenario"])]
    variants = [v for v in VARIANT_LABELS if v in set(data["schema_variant"])]
    width = 0.8 / len(variants)

    fig, axes = plt.subplots(1, 2, figsize=(10, 3.8))
    for ax, (column, title, ylabel) in zip(
        axes, [("throughput_ops", "Przepustowość", "operacji / s"), ("p95_ms", "Czas odpowiedzi p95", "ms")]
    ):
        for i, variant in enumerate(variants):
            rows = [data[(data["scenario"] == s) & (data["schema_variant"] == variant)] for s in scenarios]
            ax.bar(
                [j + i * width for j in range(len(scenarios))],
                [r[column].iloc[0] if len(r) else 0 for r in rows],
                width, yerr=[r[f"{column}_ci95"].iloc[0] if len(r) else 0 for r in rows], capsize=3,
                label=VARIANT_LABELS[variant], color=VARIANT_COLORS[variant],
            )  # fmt: skip
        ax.set_xticks(
            [j + width * (len(variants) - 1) / 2 for j in range(len(scenarios))],
            [SCENARIO_LABELS[s].replace(" ", "\n", 1) for s in scenarios],
        )
        ax.set_title(title)
        ax.set_ylabel(ylabel)
        ax.set_yscale("log")
    axes[0].legend()
    fig.suptitle(f"Porównanie wariantów: {threads} wątków, {cpu:g} CPU, {memory} MB RAM")
    return _save(fig, path)


def plot_timeline(timeline: pd.DataFrame, title: str, path: Path) -> Path:
    """Przebieg w czasie: przepustowość, p95, CPU, pamięć i zapis na dysk na wspólnej osi czasu."""
    _setup_style()
    panels = [
        ("ops_per_s", "operacji / s"), ("p95_ms", "p95 [ms]"), ("cpu_cores", "CPU [rdzenie]"),
        ("memory_working_set_mb", "RAM [MB]"), ("io_write_mb_s", "zapis [MB/s]"),
    ]  # fmt: skip
    panels = [p for p in panels if timeline[p[0]].notna().any()]
    fig, axes = plt.subplots(len(panels), 1, figsize=(9, 5.5), sharex=True)
    for ax, (column, ylabel) in zip(axes, panels):
        ax.plot(timeline["t_s"], timeline[column])
        for phase, color in PHASE_COLORS.items():
            part = timeline[timeline["phase"] == phase]
            if not part.empty:
                ax.axvspan(part["t_s"].min(), part["t_s"].max(), color=color, zorder=0)
        ax.set_ylabel(ylabel, fontsize=8)
        ax.tick_params(labelsize=8)
    axes[-1].set_xlabel("czas od startu obciążenia [s] (zielone tło: okno pomiarowe)")
    fig.suptitle(title, fontsize=10)
    return _save(fig, path)


def select_timeline_runs(runs: pd.DataFrame) -> pd.DataFrame:
    """Po jednym przebiegu na bazę, wariant i scenariusz: najwięcej wątków, pierwsze powtórzenie."""
    runs = runs.sort_values(["threads", "repetition"], ascending=[False, True])
    runs = runs.groupby(["database", "schema_variant", "scenario"], sort=False).head(1)
    runs = runs.assign(rank=runs["scenario"].map(list(SCENARIO_LABELS).index)).sort_values(
        ["database", "schema_variant", "rank"]
    )
    if len(runs) > MAX_TIMELINES:
        runs = runs.groupby(["database", "schema_variant"], sort=False).head(1)
    return runs


def make_all_plots(processed_dir: Path, plots_dir: Path) -> list[Path]:
    """Generuje komplet wykresów dla wyników z katalogu processed."""
    agg = pd.read_csv(processed_dir / "aggregated.csv")
    plots_dir.mkdir(parents=True, exist_ok=True)
    created: list[Path] = []

    has_resources = "cpu_cores_mean" in agg.columns and agg["cpu_cores_mean"].notna().any()
    for (scenario, cpu, memory), _ in agg.groupby(["scenario", "cpu_limit", "memory_limit_mb"]):
        suffix = f"{scenario}_c{cpu:g}_m{memory}.png"
        created.append(plot_throughput_vs_threads(agg, scenario, cpu, memory, plots_dir / f"throughput_{suffix}"))
        created.append(plot_latency_vs_threads(agg, scenario, cpu, memory, plots_dir / f"latency_{suffix}"))
        if has_resources:
            created.append(plot_resources_vs_threads(agg, scenario, cpu, memory, plots_dir / f"resources_{suffix}"))

    for (cpu, memory), group in agg.groupby(["cpu_limit", "memory_limit_mb"]):
        threads = int(group["threads"].max())
        path = plots_dir / f"variants_t{threads}_c{cpu:g}_m{memory}.png"
        created.append(plot_variant_comparison(agg, threads, cpu, memory, path))

    runs = pd.read_csv(processed_dir / "runs.csv")
    timelines = pd.read_csv(processed_dir / "timelines.csv.gz")
    for _, run in select_timeline_runs(runs).iterrows():
        line = timelines[timelines["run_id"] == run["run_id"]]
        name = f"timeline_{run['database']}_{run['schema_variant']}_{run['scenario']}_t{int(run['threads'])}.png"
        title = (
            f"{run['database']}, {VARIANT_LABELS.get(run['schema_variant'], run['schema_variant'])}, "
            f"{SCENARIO_LABELS.get(run['scenario'], run['scenario'])}, {int(run['threads'])} wątków"
        )
        created.append(plot_timeline(line, title, plots_dir / name))
    return created
