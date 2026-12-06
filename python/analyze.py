"""Przetwarzanie surowych wyników: wskaźniki każdego przebiegu i agregacja powtórzeń.

Użycie: python analyze.py --raw wyniki/<eksperyment>/raw --out wyniki/<eksperyment>/processed
Wyniki (w katalogu --out):
  runs.csv          jeden wiersz na przebieg (wskaźniki w oknie pomiarowym)
  aggregated.csv    średnia, odchylenie i CI95 po powtórzeniach dla każdej kombinacji parametrów
  timelines.csv.gz  przepustowość, p95 i zasoby w kolejnych sekundach przebiegów
"""

from __future__ import annotations

import argparse
import sys
from pathlib import Path

import pandas as pd

from loading import discover_runs, load_run
from metrics_stats import aggregate_repetitions, summarize_run, timeline


def analyze(raw_dir: Path, out_dir: Path) -> dict[str, pd.DataFrame]:
    paths = discover_runs(raw_dir)
    if not paths:
        raise SystemExit(f"Brak przebiegów w {raw_dir}")

    runs, timelines = [], []
    for index, path in enumerate(paths, start=1):
        print(f"[{index}/{len(paths)}] {path.name}", file=sys.stderr)
        run = load_run(path)
        runs.append(summarize_run(run))
        timelines.append(timeline(run).assign(run_id=run.run_id))

    runs_df = pd.DataFrame(runs)
    result = {
        "runs": runs_df,
        "aggregated": aggregate_repetitions(runs_df),
        "timelines": pd.concat(timelines, ignore_index=True),
    }

    out_dir.mkdir(parents=True, exist_ok=True)
    result["runs"].to_csv(out_dir / "runs.csv", index=False)
    result["aggregated"].to_csv(out_dir / "aggregated.csv", index=False)
    result["timelines"].to_csv(out_dir / "timelines.csv.gz", index=False)
    return result


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--raw", type=Path, required=True, help="katalog z przebiegami")
    parser.add_argument("--out", type=Path, required=True, help="katalog wyników")
    args = parser.parse_args()

    result = analyze(args.raw, args.out)
    print(f"Przetworzono {len(result['runs'])} przebiegów -> {args.out}", file=sys.stderr)


if __name__ == "__main__":
    main()
