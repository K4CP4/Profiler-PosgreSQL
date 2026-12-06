import itertools
import math

import pandas as pd
import pytest

import analyze
import loading
import metrics_stats as ms
import report
import visualization
from synthetic import write_run


@pytest.fixture
def run(tmp_path):
    write_run(tmp_path)
    return loading.load_run(next(tmp_path.iterdir()))


def test_load_run_converts_times_to_seconds_from_release(run):
    assert run.measure_start_s == 1.0
    assert run.measure_end_s == 3.0
    assert run.measure_seconds == 2.0
    # Odczyt Dockera przesunięty o 1 ms względem żądania: na osi profilera t_s = request + 1 ms.
    assert run.resources["t_s"].iloc[1] == pytest.approx(0.0 + 0.001)
    assert run.queries["latency_ms"].max() == 1000.0


def test_window_excludes_warmup_and_cooldown(run):
    window = ms.window_queries(run)

    assert len(window) == 204
    assert window["latency_ms"].max() == 200.0


def test_query_summary_uses_only_successful_operations_for_latency(run):
    s = ms.query_summary(run)

    assert s["operations"] == 204
    assert s["errors"] == 4
    assert s["error_rate"] == pytest.approx(4 / 204)
    assert s["throughput_ops"] == pytest.approx(100.0)  # 200 udanych w 2 s
    assert s["p50_ms"] == 100.0
    assert s["p95_ms"] == 190.0
    assert s["p99_ms"] == 198.0
    assert s["mean_ms"] == pytest.approx(100.5)


def test_resource_rates_derive_cores_io_and_memory(run):
    rates = ms.resource_rates(run)

    assert rates["cpu_cores"].tolist() == pytest.approx([1.0] * len(rates))
    assert rates["cpu_pct_of_limit"].iloc[0] == pytest.approx(50.0)  # 1 rdzeń z limitu 2
    assert rates["io_write_mb_s"].iloc[0] == pytest.approx(10.0)
    assert rates["memory_working_set_mb"].iloc[0] == pytest.approx(80.0)  # 100 MB - 20 MB nieaktywnego cache


def test_run_summary_has_resources_monitoring_and_profiler_overhead(run):
    row = ms.summarize_run(run)

    assert row["cpu_cores_mean"] == pytest.approx(1.0)
    assert row["io_write_mb_s_mean"] == pytest.approx(10.0)
    assert row["monitor_docker"] is True and row["monitor_interval_ms"] == 500
    assert row["profiler_cpu_cores"] == pytest.approx(3.0)
    assert row["profiler_workload_cpu_cores"] == pytest.approx(2.5)
    assert row["profiler_docker_sampler_cpu_pct"] == pytest.approx(1.0)
    assert row["profiler_max_rss_mb"] == pytest.approx(20.0)
    assert not any(key.startswith("pg_") or "pg_sampler" in key for key in row)


def test_run_without_monitoring_has_query_metrics_but_no_resources(tmp_path):
    write_run(tmp_path, monitoring=False)
    run = loading.load_run(next(tmp_path.iterdir()))

    row = ms.summarize_run(run)
    line = ms.timeline(run)

    assert row["monitor_docker"] is False
    assert row["throughput_ops"] == pytest.approx(100.0)
    assert "cpu_cores_mean" not in row
    assert line["cpu_cores"].isna().all()


def test_timeline_aligns_queries_with_resources(run):
    line = ms.timeline(run, bin_s=1.0)

    assert list(line.columns) == ["t_s", "ops_per_s", "p95_ms", "cpu_cores", "memory_working_set_mb", "io_write_mb_s", "phase"]
    measure = line[line["phase"] == "measure"]
    assert measure["ops_per_s"].sum() == pytest.approx(100.0 * 2)  # 200 udanych w 2 przedziałach
    assert measure["cpu_cores"].iloc[0] == pytest.approx(1.0)
    assert set(line["phase"]) == {"warmup", "measure", "cooldown"}


def test_aggregate_repetitions_computes_mean_std_and_ci(tmp_path):
    for repetition, ok_ops in enumerate([100, 110, 90], start=1):
        write_run(tmp_path, repetition=repetition, ok_ops=ok_ops, error_ops=0)
    runs = pd.DataFrame([ms.summarize_run(loading.load_run(p)) for p in loading.discover_runs(tmp_path)])

    row = ms.aggregate_repetitions(runs).iloc[0]

    assert row["repetitions"] == 3
    assert row["throughput_ops"] == pytest.approx(50.0)  # (50 + 55 + 45) / 3
    assert row["throughput_ops_std"] == pytest.approx(5.0)
    assert row["throughput_ops_ci95"] == pytest.approx(4.303 * 5.0 / math.sqrt(3))


def test_aggregate_single_repetition_has_no_confidence_interval(run):
    agg = ms.aggregate_repetitions(pd.DataFrame([ms.summarize_run(run)]))

    assert math.isnan(agg["throughput_ops_ci95"].iloc[0])


def test_discover_runs_ignores_incomplete_directories(tmp_path):
    write_run(tmp_path)
    (tmp_path / "20260101T000000Z-x.partial").mkdir()
    (tmp_path / "empty").mkdir()

    assert len(loading.discover_runs(tmp_path / "raw_missing")) == 0
    assert len(loading.discover_runs(tmp_path)) == 1


def test_timeline_selection_limits_plots_when_there_are_too_many():
    def frame(databases):
        combos = itertools.product(databases, ["nf1", "nf2", "nf3"], visualization.SCENARIO_LABELS, [1, 2], [1, 2])
        runs = pd.DataFrame(combos, columns=["database", "schema_variant", "scenario", "threads", "repetition"])
        return runs.assign(run_id=[f"r{i}" for i in range(len(runs))])

    few = visualization.select_timeline_runs(frame(["sklep"]))
    assert len(few) == 9 and set(few["threads"]) == {2} and set(few["repetition"]) == {1}

    many = visualization.select_timeline_runs(frame(["sklep", "pilka"]))
    assert len(many) == 6 and set(many["scenario"]) == {"join_read"}


def test_full_pipeline_writes_tables_plots_and_pdf_report(tmp_path):
    raw = tmp_path / "raw"
    raw.mkdir()
    for variant in ("nf3", "nf1"):
        for scenario in ("join_read", "write_tx"):
            for threads in (1, 2):
                for repetition in (1, 2):
                    write_run(raw, variant=variant, scenario=scenario, threads=threads, repetition=repetition,
                              ok_ops=100 * threads + (50 if variant == "nf1" else 0))  # fmt: skip

    processed = tmp_path / "processed"
    result = analyze.analyze(raw, processed)

    assert len(result["runs"]) == 16
    assert len(result["aggregated"]) == 8
    assert sorted(p.name for p in processed.iterdir()) == ["aggregated.csv", "runs.csv", "timelines.csv.gz"]

    path = report.build_report(processed, tmp_path / "results", raw)

    assert path.name == "report.pdf" and path.read_bytes().startswith(b"%PDF") and path.stat().st_size > 10_000
    plots = tmp_path / "results" / "plots"
    assert (plots / "throughput_join_read_c2_m1024.png").stat().st_size > 1000
    assert (plots / "variants_t2_c2_m1024.png").exists()
    assert (plots / "timeline_sklep_nf1_write_tx_t2.png").exists()
