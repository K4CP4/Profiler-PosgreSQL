"""Raport PDF z wyników: tabele wskaźników, wykresy, porównanie wariantów i osie czasu.

Użycie: python report.py --processed wyniki/<e>/processed --raw wyniki/<e>/raw --out wyniki/<e>/report
Tworzy <out>/report.pdf oraz <out>/plots/*.png (wykresy wstawione do raportu).
"""

from __future__ import annotations

import argparse
from datetime import datetime
from pathlib import Path

import pandas as pd

from loading import discover_runs, load_run
from pdf_utils import Pdf
from visualization import SCENARIO_LABELS, VARIANT_LABELS, make_all_plots

TITLE = "Raport z pomiarów profilera PostgreSQL"
TABLE_HEADER = [
    "wariant", "wątki", "powt.", "op/s", "p50\n[ms]", "p95\n[ms]", "p99\n[ms]",
    "błędy\n[%]", "CPU\n[rdzenie]", "RAM\n[MB]", "I/O odczyt\n[MB/s]", "I/O zapis\n[MB/s]",
]  # fmt: skip
TABLE_WIDTHS = [0.07, 0.06, 0.06, 0.12, 0.11, 0.11, 0.11, 0.07, 0.08, 0.07, 0.09, 0.09]


def _fmt(value, digits: int = 2) -> str:
    return "-" if pd.isna(value) else f"{value:.{digits}f}"


def _pm(row: pd.Series, column: str, digits: int = 2) -> str:
    """Średnia ± połowa przedziału ufności 95% (przy jednym powtórzeniu sama średnia)."""
    mean, ci = row[column], row[f"{column}_ci95"]
    if pd.isna(mean):
        return "-"
    return f"{mean:.{digits}f} ± {ci:.{digits}f}" if pd.notna(ci) else f"{mean:.{digits}f}"


def scenario_rows(agg: pd.DataFrame, scenario: str, cpu: float, memory: int) -> list[list[str]]:
    """Wiersze tabeli wskaźników: warianty w kolejności 1NF, 2NF, 3NF, w każdym rosnąca liczba wątków."""
    data = agg[(agg["scenario"] == scenario) & (agg["cpu_limit"] == cpu) & (agg["memory_limit_mb"] == memory)]
    data = data.assign(order=data["schema_variant"].map(list(VARIANT_LABELS).index)).sort_values(["order", "threads"])
    return [
        [
            VARIANT_LABELS[row["schema_variant"]], str(int(row["threads"])), str(int(row["repetitions"])),
            _pm(row, "throughput_ops", 0), _pm(row, "p50_ms"), _pm(row, "p95_ms"), _pm(row, "p99_ms"),
            _fmt(row["error_rate"] * 100), _fmt(row.get("cpu_cores_mean")),
            _fmt(row.get("memory_working_set_mb_mean"), 0),
            _fmt(row.get("io_read_mb_s_mean")), _fmt(row.get("io_write_mb_s_mean")),
        ]
        for _, row in data.iterrows()
    ]  # fmt: skip


def _listed(values) -> str:
    return ", ".join(f"{v:g}" if isinstance(v, float) else str(v) for v in sorted(values))


def first_page_lines(runs: pd.DataFrame, agg: pd.DataFrame, raw_dir: Path) -> list[str]:
    variants = [VARIANT_LABELS[v] for v in VARIANT_LABELS if v in set(runs["schema_variant"])]
    scenarios = [SCENARIO_LABELS[s] for s in SCENARIO_LABELS if s in set(runs["scenario"])]
    lines = [
        f"Baza: {_listed(runs['database'].unique())}",
        f"Liczba przebiegów: {len(runs)} (kombinacji parametrów: {len(agg)})",
        f"Warianty schematu: {', '.join(variants)}",
        f"Scenariusze: {', '.join(scenarios)}",
        f"Liczby wątków: {_listed(runs['threads'].unique())}",
        f"Limity CPU: {_listed(runs['cpu_limit'].unique())} rdzeni; limity RAM: {_listed(runs['memory_limit_mb'].unique())} MB",
        f"Data wygenerowania raportu: {datetime.now():%Y-%m-%d %H:%M}",
    ]

    paths = discover_runs(raw_dir)
    if paths:
        meta = load_run(paths[0]).metadata
        env = meta.get("environment", {})
        lines += [
            "",
            "Środowisko pomiarów:",
            f"- procesor: {env.get('cpu_model', '?')} ({env.get('logical_cpus', '?')} wątków logicznych)",
            f"- jądro: {env.get('kernel', '?')}",
            f"- {meta.get('docker_version', '?')}",
            f"- {meta.get('postgres_version', '?').split(' on ')[0]}",
            f"- profiler: {env.get('profiler_version', '?')} ({env.get('profiler_git', '?')}), {env.get('build_type', '?')}",
        ]

    lines += [
        "",
        "Jak czytać tabele:",
        "- Każdy wiersz to jedna kombinacja parametrów (wariant schematu, liczba wątków) w danym scenariuszu "
        "i przy danych limitach zasobów; wskaźniki liczone są w oknie pomiarowym, bez rozgrzewki i schłodzenia.",
        "- Wartości z „±” to średnia ± połowa przedziału ufności 95% z powtórzeń przebiegu "
        "(rozkład t-Studenta); przy jednym powtórzeniu podana jest sama średnia.",
        "- op/s: przepustowość (udane operacje na sekundę); p50, p95, p99: percentyle czasu odpowiedzi udanych operacji.",
        "- błędy [%]: odsetek operacji zakończonych błędem; CPU, RAM, I/O: średnie zużycie zasobów kontenera "
        "bazy danych (RAM = pamięć bez nieaktywnego cache plików, I/O = odczyt i zapis dysku).",
    ]
    return lines


def build_report(processed: Path, out_dir: Path, raw_dir: Path) -> Path:
    agg = pd.read_csv(processed / "aggregated.csv")
    runs = pd.read_csv(processed / "runs.csv")
    plots = {p.name: p for p in make_all_plots(processed, out_dir / "plots")}

    path = out_dir / "report.pdf"
    with Pdf(path, TITLE) as pdf:
        pdf.text_page(TITLE, first_page_lines(runs, agg, raw_dir))

        for scenario in (s for s in SCENARIO_LABELS if s in set(agg["scenario"])):
            for (cpu, memory), _ in agg[agg["scenario"] == scenario].groupby(["cpu_limit", "memory_limit_mb"]):
                suffix = f"{scenario}_c{cpu:g}_m{memory}.png"
                images = [plots[f"{kind}_{suffix}"] for kind in ("throughput", "latency", "resources") if f"{kind}_{suffix}" in plots]
                heading = f"{SCENARIO_LABELS[scenario].capitalize()}: {cpu:g} CPU, {memory} MB RAM"
                pdf.table_page(heading, TABLE_HEADER, scenario_rows(agg, scenario, cpu, memory), TABLE_WIDTHS, images)

        variants = [p for name, p in plots.items() if name.startswith("variants_")]
        if variants:
            pdf.image_page("Porównanie wariantów 1NF, 2NF i 3NF", variants)

        timelines = [p for name, p in plots.items() if name.startswith("timeline_")]
        for start in range(0, len(timelines), 2):
            pdf.image_page("Przebieg w czasie (przepustowość i zasoby)", timelines[start : start + 2])
    return path


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--processed", type=Path, required=True)
    parser.add_argument("--raw", type=Path, required=True, help="surowe dane (do opisu środowiska)")
    parser.add_argument("--out", type=Path, required=True)
    args = parser.parse_args()

    print(f"Raport: {build_report(args.processed, args.out, args.raw)}")


if __name__ == "__main__":
    main()
