import math

import numpy as np
import pandas as pd
import pytest

import overhead
import pgbench_baseline as pb


def runs_frame():
    rows = []
    # Bez monitoringu: 1000 op/s, z monitoringiem co 100 ms: 970 op/s (istotnie mniej), co 1000 ms: bez zmiany.
    for docker, interval, base in [(False, 1000, 1000.0), (True, 1000, 1001.0), (True, 100, 970.0)]:
        for repetition, noise in enumerate([-5.0, 0.0, 5.0], start=1):
            rows.append({
                "database": "sklep", "schema_variant": "nf3", "scenario": "join_read", "threads": 8,
                "cpu_limit": 2.0, "memory_limit_mb": 1024, "repetition": repetition,
                "monitor_docker": docker, "monitor_interval_ms": interval,
                "throughput_ops": base + noise, "p50_ms": 1.0, "p95_ms": 2.0 + (0.2 if interval == 100 else 0) + noise / 1000,
                "p99_ms": 3.0, "cpu_cores_mean": 2.0, "profiler_cpu_cores": 1.0,
                "profiler_docker_sampler_cpu_pct": 0.1 if docker else 0.0,
                "profiler_max_rss_mb": 20.0, "profiler_cpu_us_per_op": 50.0,
            })  # fmt: skip
    return pd.DataFrame(rows)


def test_monitoring_labels():
    assert overhead.monitoring_label(False, 1000) == "bez monitoringu"
    assert overhead.monitoring_label(True, 100) == "Docker, co 100 ms"


def test_welch_difference_matches_manual_computation():
    diff, half = overhead.welch_difference(970, 5, 3, 1000, 5, 3)

    assert diff == -30
    se = math.sqrt(25 / 3 + 25 / 3)
    assert half == pytest.approx(2.776 * se)  # df = 4 -> t = 2.776


def test_overhead_table_flags_only_real_slowdown():
    ordered = overhead.overhead_table(runs_frame())
    assert ordered["monitoring"].tolist() == ["bez monitoringu", "Docker, co 1000 ms", "Docker, co 100 ms"]
    table = ordered.set_index("monitoring")

    assert table.loc["bez monitoringu", "throughput_ops_delta_pct"] != table.loc["bez monitoringu", "throughput_ops_delta_pct"]  # NaN
    slow = table.loc["Docker, co 100 ms"]
    assert slow["throughput_ops_delta_pct"] == pytest.approx(-3.0)
    assert overhead.is_significant(slow["throughput_ops_delta_pct"], slow["throughput_ops_delta_ci95_pct"])
    same = table.loc["Docker, co 1000 ms"]
    assert same["throughput_ops_delta_pct"] == pytest.approx(0.1)
    assert not overhead.is_significant(same["throughput_ops_delta_pct"], same["throughput_ops_delta_ci95_pct"])


def test_pgbench_comparison_and_pdf_report(tmp_path):
    runs = runs_frame()
    runs_csv = tmp_path / "runs.csv"
    runs.to_csv(runs_csv, index=False)
    pgbench = pd.DataFrame([{
        "database": "sklep", "schema_variant": "nf3", "scenario": "join_read", "threads": 8, "cpu_limit": 2.0,
        "memory_limit_mb": 1024, "repetition": r, "throughput_ops": 1010.0, "p50_ms": 1.0, "p95_ms": 1.9, "p99_ms": 2.5,
    } for r in (1, 2)])  # fmt: skip
    pgbench_csv = tmp_path / "pgbench.csv"
    pgbench.to_csv(pgbench_csv, index=False)

    comp = overhead.pgbench_comparison(runs, pgbench)
    assert comp["throughput_ratio"].iloc[0] == pytest.approx(1000 / 1010)

    path = overhead.build_report(runs_csv, pgbench_csv, tmp_path / "out")
    assert path.name == "overhead.pdf" and path.read_bytes().startswith(b"%PDF")
    assert (tmp_path / "out" / "plots" / "pgbench_comparison.png").exists()
    assert (tmp_path / "out" / "plots" / "monitoring_sklep_nf3_join_read_t8_c2_m1024.png").exists()


def test_pgbench_script_replaces_parameters_with_random_values_from_generators():
    queries = (
        "-- name: single\n-- opis\nSELECT * FROM t WHERE id = $1::int;\n\n"
        "-- name: join_read\nSELECT 1 WHERE x = $1::bigint AND y = $2;\n"
    )
    sql = pb.extract_query(queries, "single")
    sizes = {"rows": "100*scale", "fixed": 7}
    args = [{"kind": "int", "min": 1, "max": "rows"}]

    assert sql == "SELECT * FROM t WHERE id = $1::int"
    assert pb.build_script(sql, args, sizes, 5) == "\\set a1 random(1, 500)\nSELECT * FROM t WHERE id = :a1;\n"
    two = pb.build_script(
        pb.extract_query(queries, "join_read"), [args[0], {"kind": "int", "min": 2, "max": "fixed"}], sizes, 1
    )
    assert "random(2, 7)" in two and ":a2" in two and "$" not in two
    with pytest.raises(SystemExit):
        pb.build_script(sql, [{"kind": "date", "from": "2020-01-01", "days": 3}], sizes, 1)
    with pytest.raises(KeyError):
        pb.extract_query(queries, "missing")


def test_pgbench_scripts_are_built_for_every_database_and_variant():
    import json
    from pathlib import Path

    bazy = Path(__file__).resolve().parents[2] / "bazy"
    databases = sorted(p for p in bazy.iterdir() if (p / "baza.json").exists())
    assert {p.name for p in databases} >= {"sklep", "pilka", "iot"}
    for base in databases:
        manifest = json.loads((base / "baza.json").read_text(encoding="utf-8"))
        for variant in ("nf3", "nf2", "nf1"):
            queries = (base / variant / "queries.sql").read_text(encoding="utf-8")
            for scenario in pb.SCENARIOS:
                scripts = pb.operation_scripts(manifest, scenario, queries, 3)
                assert scripts and all(weight > 0 and "$" not in text for _, weight, text in scripts)


def test_pgbench_log_parsing_and_summary(tmp_path):
    log = tmp_path / "log.1"
    log.write_text("\n".join(f"0 {i} {i * 100} 0 1795970172 0" for i in range(1, 101)) + "\n")

    latencies = pb.parse_log([log])
    summary = pb.summarize(latencies, 2.0)

    assert latencies[0] == pytest.approx(0.1)  # 100 us
    assert summary["transactions"] == 100
    assert summary["throughput_ops"] == 50.0
    assert summary["p95_ms"] == pytest.approx(9.5)
    assert np.isclose(summary["mean_ms"], 5.05)
