"""Punkt odniesienia: to samo zapytanie wykonane standardowym narzędziem pgbench.

pgbench pochodzi z obrazu postgres:18 (uruchamianego w osobnym kontenerze w sieci hosta, więc
łączy się z bazą tak samo jak profiler: przez 127.0.0.1:5432). Operacje scenariusza join_read (jedyny
obsługiwany: odczyt z parametrami całkowitymi) są czytane z bazy/<baza>/baza.json, a ich zapytania
z bazy/<baza>/<wariant>/queries.sql; każda operacja to jeden skrypt pgbench z wagą ze scenariusza. Wynik jest porównywalny z przebiegami
profilera o tych samych parametrach (baza, wariant, scenariusz, liczba wątków, limity kontenera).

Uruchamiane przez aplikację (Ocena narzutu); zmienne PGHOST/PGPORT/PGUSER/PGPASSWORD pochodzą wtedy
z pliku .env. Ręcznie: python pgbench_baseline.py --database sklep --variant nf3 --scenario join_read
"""

from __future__ import annotations

import argparse
import json
import os
import re
import subprocess
import sys
import tempfile
from pathlib import Path

import numpy as np
import pandas as pd

SCENARIOS = ("join_read",)


def extract_query(queries_sql: str, name: str) -> str:
    """Treść zapytania `name` z pliku w formacie '-- name: <nazwa>' (bez komentarzy i końcowego ';')."""
    sections = re.split(r"^-- name:\s*(\S+)\s*$", queries_sql, flags=re.MULTILINE)
    for index in range(1, len(sections), 2):
        if sections[index] == name:
            lines = [line for line in sections[index + 1].splitlines() if not line.startswith("--")]
            return "\n".join(lines).strip().rstrip(";").strip()
    raise KeyError(f"Brak zapytania '{name}'")


def resolve_bound(sizes: dict, bound, scale: int) -> int:
    """Granica generatora: liczba albo nazwa rozmiaru z sekcji sizes ('N*scale' lub liczba)."""
    if isinstance(bound, int):
        return bound
    size = sizes[bound]
    if isinstance(size, int):
        return size
    return int(size.split("*")[0]) * scale


def build_script(sql: str, args: list[dict], sizes: dict, scale: int) -> str:
    """Skrypt pgbench: parametry $n zastąpione losowymi liczbami całkowitymi z zakresów generatorów."""
    lines = []
    for number, arg in enumerate(args, start=1):
        if not isinstance(arg, dict) or arg.get("kind") != "int":
            raise SystemExit("pgbench obsługuje tylko operacje z parametrami całkowitymi (kind: int)")
        low, high = resolve_bound(sizes, arg["min"], scale), resolve_bound(sizes, arg["max"], scale)
        lines.append(f"\\set a{number} random({low}, {high})")
        sql = re.sub(rf"\${number}(::\w+)?", f":a{number}", sql)
    return "\n".join(lines) + f"\n{sql};\n"


def operation_scripts(manifest: dict, scenario: str, queries_sql: str, scale: int) -> list[tuple[str, int, str]]:
    """Dla scenariusza: lista (operacja, waga, skrypt pgbench)."""
    scripts = []
    for name, weight in manifest["scenarios"][scenario].items():
        operation = manifest["operations"][name]
        if "query" not in operation or operation.get("write"):
            raise SystemExit(f"operacja '{name}' nie jest pojedynczym zapytaniem odczytu")
        sql = extract_query(queries_sql, operation["query"])
        scripts.append((name, weight, build_script(sql, operation.get("args", []), manifest["sizes"], scale)))
    return scripts


def parse_log(paths: list[Path]) -> np.ndarray:
    """Opóźnienia transakcji w ms z logów pgbench (kolumna 3 = mikrosekundy)."""
    values: list[int] = []
    for path in paths:
        with open(path, encoding="utf-8") as handle:
            for line in handle:
                fields = line.split()
                if len(fields) >= 3:
                    values.append(int(fields[2]))
    return np.asarray(values, dtype=float) / 1000.0


def summarize(latencies_ms: np.ndarray, duration_s: float) -> dict[str, float]:
    p50, p95, p99 = np.percentile(latencies_ms, [50, 95, 99], method="inverted_cdf")
    return {
        "transactions": int(len(latencies_ms)),
        "throughput_ops": len(latencies_ms) / duration_s,
        "mean_ms": float(latencies_ms.mean()),
        "p50_ms": float(p50),
        "p95_ms": float(p95),
        "p99_ms": float(p99),
    }


def container_limits(name: str) -> tuple[float, int]:
    out = subprocess.run(
        ["docker", "inspect", name, "--format", "{{.HostConfig.NanoCpus}} {{.HostConfig.Memory}}"],
        check=True, capture_output=True, text=True,
    ).stdout.split()  # fmt: skip
    return int(out[0]) / 1e9, int(out[1]) // (1024 * 1024)


def run_pgbench(
    scripts: list[tuple[Path, int]], clients: int, seconds: int, log_dir: Path | None, image: str, variant: str,
    database: str,
) -> str:
    env = os.environ
    command = [
        "docker", "run", "--rm", "--network", "host", "-e", "PGPASSWORD",
        "-e", f"PGOPTIONS=-c search_path={variant},public",  # jak w sesjach profilera
        "-v", f"{scripts[0][0].parent}:/work",
    ]  # fmt: skip
    if log_dir is not None:
        command += ["-v", f"{log_dir}:/out"]
    command += [
        image, "pgbench", "-h", env.get("PGHOST", "127.0.0.1"), "-p", env.get("PGPORT", "5432"),
        "-U", env["PGUSER"], "-d", database, "-n", "-M", "prepared",
        "-c", str(clients), "-j", str(clients), "-T", str(seconds),
    ]  # fmt: skip
    for script, weight in scripts:
        command += ["-f", f"/work/{script.name}@{weight}"]
    if log_dir is not None:
        command += ["--log", "--log-prefix", "/out/log"]
    result = subprocess.run(command, capture_output=True, text=True)
    if result.returncode != 0:
        raise SystemExit(f"pgbench zakończył się błędem ({result.returncode}):\n{result.stderr or result.stdout}")
    return result.stdout


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--database", default="sklep", help="badana baza (katalog w --bazy-dir)")
    parser.add_argument("--variant", default="nf3")
    parser.add_argument("--scenario", default="join_read", choices=SCENARIOS)
    parser.add_argument("--threads", default="1,4,8", help="liczby klientów oddzielone przecinkami")
    parser.add_argument("--duration", type=int, default=20)
    parser.add_argument("--warmup", type=int, default=5)
    parser.add_argument("--repetitions", type=int, default=3)
    parser.add_argument("--scale", type=int, default=1, help="skala danych (zakres identyfikatorów)")
    parser.add_argument("--container", default="profiler-db")
    parser.add_argument("--image", default="postgres:18")
    parser.add_argument("--bazy-dir", type=Path, default=Path("bazy"))
    parser.add_argument("--out", type=Path, default=Path("wyniki/narzut/processed/pgbench.csv"))
    parser.add_argument("--overwrite", action="store_true", help="nadpisz plik wyników zamiast dopisywać")
    args = parser.parse_args()

    base = args.bazy_dir / args.database
    manifest = json.loads((base / "baza.json").read_text(encoding="utf-8"))
    queries_sql = (base / args.variant / "queries.sql").read_text(encoding="utf-8")
    operations = operation_scripts(manifest, args.scenario, queries_sql, args.scale)
    database = f"profiler_{manifest['id']}"
    cpu, memory = container_limits(args.container)
    rows = []

    with tempfile.TemporaryDirectory() as tmp:
        work = Path(tmp)
        scripts = []
        for name, weight, text in operations:
            path = work / f"{name}.sql"
            path.write_text(text, encoding="utf-8")
            scripts.append((path, weight))

        for clients in (int(t) for t in args.threads.split(",")):
            run_pgbench(scripts, clients, args.warmup, None, args.image, args.variant, database)
            for repetition in range(1, args.repetitions + 1):
                log_dir = work / f"log_{clients}_{repetition}"
                log_dir.mkdir()
                run_pgbench(scripts, clients, args.duration, log_dir, args.image, args.variant, database)
                latencies = parse_log(sorted(log_dir.glob("log.*")))
                row = {
                    "tool": "pgbench", "database": args.database, "schema_variant": args.variant,
                    "scenario": args.scenario, "threads": clients, "cpu_limit": cpu, "memory_limit_mb": memory,
                    "repetition": repetition, **summarize(latencies, args.duration),
                }  # fmt: skip
                rows.append(row)
                print(f"t={clients} r={repetition}: {row['throughput_ops']:.0f} op/s, p95 {row['p95_ms']:.3f} ms", file=sys.stderr)

    args.out.parent.mkdir(parents=True, exist_ok=True)
    frame = pd.DataFrame(rows)
    if args.out.exists() and not args.overwrite:
        frame = pd.concat([pd.read_csv(args.out), frame], ignore_index=True)
    frame.to_csv(args.out, index=False)
    print(f"Zapisano {len(rows)} wierszy -> {args.out}", file=sys.stderr)


if __name__ == "__main__":
    main()
