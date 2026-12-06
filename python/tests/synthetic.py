"""Generator sztucznych przebiegów w formacie zapisywanym przez profiler (do testów)."""

from __future__ import annotations

import gzip
import json
from pathlib import Path

NS = 1_000_000_000
MB = 1024 * 1024
UNIX_ANCHOR_NS = 1_700_000_000 * NS
RELEASE_NS = 5_000 * NS  # dowolna wartość zegara monotonicznego


def write_run(
    raw_dir: Path,
    *,
    variant: str = "nf3",
    scenario: str = "join_read",
    threads: int = 2,
    cpu_limit: float = 2.0,
    memory_mb: int = 1024,
    repetition: int = 1,
    ok_ops: int = 200,
    error_ops: int = 4,
    warmup_s: float = 1.0,
    measure_s: float = 2.0,
    cooldown_s: float = 1.0,
    cpu_cores: float = 1.0,
    io_write_mb_s: float = 10.0,
    monitoring: bool = True,
) -> Path:
    """Tworzy przebieg o znanych wartościach.

    W oknie pomiarowym: `ok_ops` udanych operacji o opóźnieniach 1..ok_ops ms oraz `error_ops`
    błędów. Poza oknem: operacje o opóźnieniu 1000 ms, które analiza musi pominąć.
    Zasoby: stałe zużycie `cpu_cores` rdzeni, zapis `io_write_mb_s` MB/s, working set 80 MB.
    """
    run_id = f"20260101T000000Z-sklep-{variant}-{scenario}-t{threads}-c{cpu_limit:g}-m{memory_mb}-r{repetition}"
    path = raw_dir / run_id
    path.mkdir(parents=True)

    end_s = warmup_s + measure_s + cooldown_s
    metadata = {
        "schema_version": 1,
        "run_id": run_id,
        "experiment": "synthetic",
        "parameters": {
            "database": "sklep",
            "schema_variant": variant,
            "scenario": scenario,
            "threads": threads,
            "cpu_limit": cpu_limit,
            "memory_limit_mb": memory_mb,
            "repetition": repetition,
        },
        "phases": {
            "release_ns": RELEASE_NS,
            "warmup_end_rel_ns": int(warmup_s * NS),
            "measure_end_rel_ns": int((warmup_s + measure_s) * NS),
            "end_rel_ns": int(end_s * NS),
        },
        "clock_anchor": {"steady_ns": RELEASE_NS, "unix_ns": UNIX_ANCHOR_NS},
        "container": {"id": "x", "cpus": cpu_limit, "memory_bytes": memory_mb * MB},
        "environment": {"cpu_model": "test cpu", "logical_cpus": 4},
        "workload": {"operations_total": ok_ops + error_ops + 50},
        "profiler_usage": {
            "wall_s": end_s,
            "process_user_cpu_s": 2.0 * end_s,
            "process_system_cpu_s": 1.0 * end_s,
            "workload_threads_cpu_s": 2.5 * end_s,
            "docker_sampler_cpu_s": 0.01 * end_s,
            "max_rss_kb": 20480,
        },
        "config": {"monitoring": {"interval_ms": 500, "enabled": monitoring}},
        "postgres_version": "PostgreSQL 18 on test",
        "docker_version": "Docker test",
    }
    (path / "metadata.json").write_text(json.dumps(metadata), encoding="utf-8")

    rows = ["thread,operation,start_ns,latency_ns,rows,outcome"]
    window_start = int(warmup_s * NS)
    step = int(measure_s * NS / (ok_ops + error_ops))
    for i in range(ok_ops):
        rows.append(f"{i % threads},join_read,{window_start + i * step},{(i + 1) * 1_000_000},1,ok")
    for i in range(error_ops):
        rows.append(f"0,write_tx,{window_start + (ok_ops + i) * step},500000,0,deadlock")
    for i in range(25):  # warm-up
        rows.append(f"0,join_read,{i * 1_000_000},{1000 * 1_000_000},1,ok")
    for i in range(25):  # cool-down
        rows.append(f"0,join_read,{int((warmup_s + measure_s) * NS) + i * 1_000_000},{1000 * 1_000_000},1,ok")
    _write_gz(path / "queries.csv.gz", rows)

    res = [
        "request_ns,response_ns,docker_read_unix_ns,cpu_total_ns,memory_usage_bytes,"
        "memory_inactive_file_bytes,blkio_read_bytes,blkio_write_bytes"
    ]
    interval = 0.5
    n_samples = int((end_s + interval) / interval) + 1 if monitoring else 0
    for k in range(n_samples):
        t = -interval + k * interval
        elapsed = k * interval
        values = [
            int(t * NS), int(t * NS) + 2_000_000, UNIX_ANCHOR_NS + int(t * NS) + 1_000_000,
            int(cpu_cores * elapsed * NS), 100 * MB, 20 * MB, 0, int(io_write_mb_s * elapsed * MB),
        ]  # fmt: skip
        res.append(",".join(map(str, values)))
    _write_gz(path / "resources.csv.gz", res)
    return path


def _write_gz(path: Path, lines: list[str]) -> None:
    with gzip.open(path, "wt", encoding="utf-8") as handle:
        handle.write("\n".join(lines) + "\n")
