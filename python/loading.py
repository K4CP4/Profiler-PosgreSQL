"""Wczytywanie surowych wyników przebiegu zapisanych przez profiler."""

from __future__ import annotations

import json
from dataclasses import dataclass
from pathlib import Path

import pandas as pd

NS = 1e9


@dataclass
class Run:
    """Jeden przebieg pomiarowy: metadane oraz dwie tabele z czasem w sekundach od release_ns."""

    path: Path
    metadata: dict
    queries: pd.DataFrame
    resources: pd.DataFrame

    @property
    def run_id(self) -> str:
        return self.metadata["run_id"]

    @property
    def parameters(self) -> dict:
        return self.metadata["parameters"]

    @property
    def measure_start_s(self) -> float:
        return self.metadata["phases"]["warmup_end_rel_ns"] / NS

    @property
    def measure_end_s(self) -> float:
        return self.metadata["phases"]["measure_end_rel_ns"] / NS

    @property
    def end_s(self) -> float:
        return self.metadata["phases"]["end_rel_ns"] / NS

    @property
    def measure_seconds(self) -> float:
        return self.measure_end_s - self.measure_start_s


def _read_csv(base: Path) -> pd.DataFrame:
    for suffix in (".csv.gz", ".csv"):
        candidate = base.with_name(base.name + suffix)
        if candidate.exists():
            return pd.read_csv(candidate)
    raise FileNotFoundError(f"Brak pliku {base}.csv(.gz)")


def _docker_time_to_release_s(unix_ns: pd.Series, anchor: dict, release_ns: int) -> pd.Series:
    """Czas odczytu liczników przez demona Docker na osi profilera (s od release_ns)."""
    return (unix_ns - anchor["unix_ns"] + (anchor["steady_ns"] - release_ns)) / NS


def load_run(path: str | Path) -> Run:
    path = Path(path)
    with open(path / "metadata.json", encoding="utf-8") as handle:
        metadata = json.load(handle)

    queries = _read_csv(path / "queries")
    queries["start_s"] = queries["start_ns"] / NS
    queries["latency_ms"] = queries["latency_ns"] / 1e6

    resources = _read_csv(path / "resources")
    resources["t_s"] = _docker_time_to_release_s(
        resources["docker_read_unix_ns"],
        metadata["clock_anchor"],
        metadata["phases"]["release_ns"],
    )

    return Run(path, metadata, queries, resources)


def discover_runs(raw_dir: str | Path) -> list[Path]:
    """Katalogi ukończonych przebiegów (z metadata.json, także w podkatalogach), posortowane po nazwie.

    Katalogi *.partial (niedokończony zapis) są pomijane.
    """
    raw_dir = Path(raw_dir)
    if not raw_dir.is_dir():
        return []
    found = (p.parent for p in raw_dir.rglob("metadata.json") if not p.parent.name.endswith(".partial"))
    return sorted(found, key=lambda p: p.name)


def load_runs(raw_dir: str | Path) -> list[Run]:
    return [load_run(p) for p in discover_runs(raw_dir)]
