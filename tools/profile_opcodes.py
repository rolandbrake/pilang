"""Aggregate opcode-profile histograms over a representative Pilang workload set."""

import argparse
import json
import re
import statistics
import subprocess
import sys
from collections import defaultdict
from pathlib import Path


BASE_DIR = Path(__file__).resolve().parent.parent
BENCHMARK_DIR = BASE_DIR / "benchmark"
DEFAULT_COMMAND = BASE_DIR / (
    "bin/pilang-profile.exe" if sys.platform.startswith("win") else "bin/pilang-profile"
)
ROW_RE = re.compile(
    r"^([A-Z_]+)\s+(\d+)\s+([0-9]+(?:\.[0-9]+)?)\s+([0-9]+(?:\.[0-9]+)?)%$"
)


def parse_args():
    parser = argparse.ArgumentParser(
        description=(
            "Run the instrumented interpreter over multiple scripts and aggregate "
            "opcode execution counts and handler time."
        )
    )
    parser.add_argument(
        "paths",
        nargs="*",
        type=Path,
        help="Pilang files or directories to profile (default: benchmark/**/*.pi).",
    )
    parser.add_argument(
        "--command",
        type=Path,
        default=DEFAULT_COMMAND,
        help="Profiler executable (default: bin/pilang-profile[.exe]).",
    )
    parser.add_argument(
        "--iterations",
        type=int,
        default=3,
        help="Measured runs per script (default: 3).",
    )
    parser.add_argument(
        "--warmup",
        type=int,
        default=1,
        help="Unreported warm-up runs per script (default: 1).",
    )
    parser.add_argument(
        "--filter",
        help="Only profile paths containing this text.",
    )
    parser.add_argument(
        "--json",
        type=Path,
        help="Write the aggregate and per-workload results as JSON.",
    )
    parser.add_argument(
        "--fail-fast",
        action="store_true",
        help="Stop at the first workload that exits unsuccessfully.",
    )
    return parser.parse_args()


def collect_scripts(paths: list[Path], filter_text: str | None) -> list[Path]:
    roots = paths or [BENCHMARK_DIR]
    scripts = set()

    for root in roots:
        path = root if root.is_absolute() else BASE_DIR / root
        if path.is_file() and path.suffix == ".pi":
            scripts.add(path.resolve())
        elif path.is_dir():
            scripts.update(child.resolve() for child in path.rglob("*.pi"))
        else:
            raise SystemExit(f"No Pilang file or directory found: {root}")

    result = sorted(scripts)
    if filter_text:
        needle = filter_text.lower()
        result = [path for path in result if needle in str(path.relative_to(BASE_DIR)).lower()]
    return result


def parse_profile(output: str) -> dict[str, dict[str, float | int]]:
    rows = {}
    in_profile = False

    for raw_line in output.splitlines():
        line = raw_line.strip()
        if line.startswith("Opcode profile "):
            in_profile = True
            continue
        if not in_profile or not line or line.startswith("Opcode"):
            continue

        match = ROW_RE.match(line)
        if not match:
            continue

        opcode, count, total_ms, _ = match.groups()
        if opcode == "TOTAL":
            continue
        rows[opcode] = {"count": int(count), "total_ms": float(total_ms)}

    if not rows:
        raise RuntimeError("Profiler output did not contain an opcode histogram.")
    return rows


def run_profile(command: Path, script: Path) -> dict[str, dict[str, float | int]]:
    result = subprocess.run(
        [str(command), str(script)],
        capture_output=True,
        text=True,
        encoding="utf-8",
        errors="replace",
        cwd=BASE_DIR,
    )
    if result.returncode != 0:
        message = result.stderr.strip() or result.stdout.strip() or "no output"
        raise RuntimeError(f"exit {result.returncode}:\n{message}")
    return parse_profile(result.stdout)


def merge_rows(target, rows):
    for opcode, row in rows.items():
        target[opcode]["count"] += row["count"]
        target[opcode]["total_ms"] += row["total_ms"]


def summarise(rows):
    total_count = sum(row["count"] for row in rows.values())
    total_ms = sum(row["total_ms"] for row in rows.values())
    summary = []
    for opcode, row in rows.items():
        count = row["count"]
        elapsed = row["total_ms"]
        summary.append(
            {
                "opcode": opcode,
                "count": count,
                "count_percent": count * 100.0 / total_count if total_count else 0.0,
                "total_ms": elapsed,
                "time_percent": elapsed * 100.0 / total_ms if total_ms else 0.0,
                "mean_ns": elapsed * 1_000_000.0 / count if count else 0.0,
            }
        )
    return sorted(summary, key=lambda row: row["count"], reverse=True), total_count, total_ms


def print_summary(summary, total_count, total_ms, measured_runs):
    print("\nAggregated opcode profile")
    print(f"Measured workload runs: {measured_runs}")
    print(
        f"{'Opcode':<20}{'Executions':>14}{'Freq %':>10}"
        f"{'Total ms':>12}{'Time %':>10}{'Mean ns':>12}"
    )
    print("-" * 78)
    for row in summary:
        print(
            f"{row['opcode']:<20}{row['count']:>14,}{row['count_percent']:>9.2f}%"
            f"{row['total_ms']:>12.3f}{row['time_percent']:>9.2f}%{row['mean_ns']:>12.1f}"
        )
    print("-" * 78)
    print(f"{'TOTAL':<20}{total_count:>14,}{100.0:>9.2f}%{total_ms:>12.3f}{100.0:>9.2f}%")


def main():
    args = parse_args()
    if args.iterations < 1:
        raise SystemExit("--iterations must be at least 1.")
    if args.warmup < 0:
        raise SystemExit("--warmup cannot be negative.")

    command = args.command.resolve()
    if not command.is_file():
        raise SystemExit(
            f"Profiler executable not found: {command}\n"
            "Build it first with `make profile`."
        )

    scripts = collect_scripts(args.paths, args.filter)
    if not scripts:
        raise SystemExit("No Pilang scripts matched.")

    aggregate = defaultdict(lambda: {"count": 0, "total_ms": 0.0})
    workloads = {}
    failures = []
    measured_runs = 0

    for script in scripts:
        label = script.relative_to(BASE_DIR).as_posix()
        print(f"Profiling {label}...", flush=True)
        try:
            for _ in range(args.warmup):
                run_profile(command, script)

            samples = []
            workload_rows = defaultdict(lambda: {"count": 0, "total_ms": 0.0})
            for _ in range(args.iterations):
                rows = run_profile(command, script)
                merge_rows(workload_rows, rows)
                samples.append(sum(row["total_ms"] for row in rows.values()))
                measured_runs += 1

            merge_rows(aggregate, workload_rows)
            workloads[label] = {
                "runs": args.iterations,
                "median_opcode_ms": statistics.median(samples),
                "opcodes": summarise(workload_rows)[0],
            }
        except RuntimeError as error:
            failures.append({"path": label, "error": str(error)})
            print(f"  skipped: {error}", file=sys.stderr)
            if args.fail_fast:
                break

    summary, total_count, total_ms = summarise(aggregate)
    if summary:
        print_summary(summary, total_count, total_ms, measured_runs)

    if args.json:
        output = args.json if args.json.is_absolute() else BASE_DIR / args.json
        output.parent.mkdir(parents=True, exist_ok=True)
        output.write_text(
            json.dumps(
                {
                    "command": str(command),
                    "iterations": args.iterations,
                    "warmup": args.warmup,
                    "measured_runs": measured_runs,
                    "aggregate": summary,
                    "workloads": workloads,
                    "failures": failures,
                },
                indent=2,
            )
            + "\n",
            encoding="utf-8",
        )
        print(f"\nWrote JSON report: {output.relative_to(BASE_DIR)}")

    if failures:
        print(f"\n{len(failures)} workload(s) failed.", file=sys.stderr)
        raise SystemExit(1)
    if not summary:
        raise SystemExit("No workload completed successfully.")


if __name__ == "__main__":
    main()
