"""Compare Pilang tensor kernels with PyTorch CPU operations."""

import argparse
import csv
import math
import re
import shutil
import statistics
import subprocess
import sys
import time
from datetime import datetime
from pathlib import Path


BASE_DIR = Path(__file__).resolve().parent.parent
WORKLOAD = Path(__file__).resolve().with_name("_tensor.pi")
RESULTS_FILE = Path(__file__).resolve().with_name("tensor_benchmark.csv")
DEFAULT_COMMAND = BASE_DIR / (
    "bin/pilang.exe" if sys.platform.startswith("win") else "bin/pilang"
)
BENCHMARKS = (
    "DENSE_F64_ADD_MS",
    "SCALAR_F64_MULTIPLY_MS",
    "BROADCAST_ADD_MS",
    "STRIDED_ADD_MS",
)
CONFIG_NAMES = ("vector_size", "matrix_size", "repetitions")
RESULT_COLUMNS = (
    "Timestamp",
    "Workload",
    "Pilang_median_ms",
    "PyTorch_median_ms",
    "PyTorch_over_Pilang",
    "PyTorch_version",
    "Pilang_executable",
    "Iterations",
    "Warmup_runs",
    "Vector_size",
    "Matrix_size",
    "Repetitions",
    "Notes",
)
def parse_args():
    parser = argparse.ArgumentParser(
        description="Compare Pilang tensor operations with PyTorch and save a text report."
    )
    parser.add_argument(
        "--optimized-command",
        default=str(DEFAULT_COMMAND),
        help="Pilang executable (default: bin/pilang[.exe]).",
    )
    parser.add_argument(
        "--iterations",
        type=int,
        default=5,
        help="Measured runs per implementation (default: 5).",
    )
    parser.add_argument(
        "--warmup",
        type=int,
        default=1,
        help="Unreported warm-up runs per implementation (default: 1).",
    )
    return parser.parse_args()


def resolve_command(command: str) -> str:
    path = Path(command).expanduser()
    if path.is_file():
        return str(path.resolve())

    resolved = shutil.which(command)
    if resolved:
        return resolved
    raise SystemExit(f"Pilang executable not found: {command}")


def read_workload_config() -> dict[str, int]:
    source = WORKLOAD.read_text(encoding="utf-8")
    config = {}
    for name in CONFIG_NAMES:
        match = re.search(rf"(?m)^\s*{name}\s*=\s*(\d+)\s*$", source)
        if not match:
            raise RuntimeError(f"Missing integer setting `{name}` in {WORKLOAD}")
        config[name] = int(match.group(1))
    return config


def run_pilang_once(command: str) -> dict[str, float]:
    result = subprocess.run(
        [command, str(WORKLOAD)],
        capture_output=True,
        text=True,
        encoding="utf-8",
        errors="replace",
        cwd=BASE_DIR,
    )
    if result.returncode != 0:
        output = result.stderr.strip() or result.stdout.strip() or "no output"
        raise RuntimeError(
            f"Pilang benchmark failed with exit code {result.returncode}:\n{output}"
        )

    values = {}
    for line in result.stdout.splitlines():
        parts = line.split()
        if len(parts) >= 2 and parts[0] in BENCHMARKS:
            try:
                elapsed_ms = float(parts[1])
            except ValueError as error:
                raise RuntimeError(f"Invalid Pilang benchmark output: {line}") from error
            if not math.isfinite(elapsed_ms) or elapsed_ms < 0:
                raise RuntimeError(f"Invalid Pilang benchmark duration: {line}")
            values[parts[0]] = elapsed_ms

    missing = [name for name in BENCHMARKS if name not in values]
    if missing:
        output = result.stdout.strip() or result.stderr.strip() or "no output"
        raise RuntimeError(
            f"Pilang did not report {', '.join(missing)}:\n{output}"
        )
    return values


def _time_torch_operation(operation, repetitions: int, expected: float) -> float:
    started = time.perf_counter()
    for _ in range(repetitions):
        output = operation()
    elapsed_ms = (time.perf_counter() - started) * 1000

    actual = output.reshape(-1)[0].item()
    if not math.isclose(actual, expected, rel_tol=1e-6, abs_tol=1e-9):
        raise RuntimeError(
            f"PyTorch benchmark result mismatch: expected {expected}, got {actual}"
        )
    return elapsed_ms


def run_pytorch_once(torch, config: dict[str, int]) -> dict[str, float]:
    vector_size = config["vector_size"]
    matrix_size = config["matrix_size"]
    repetitions = config["repetitions"]
    dtype = torch.float64

    left = torch.ones(vector_size, dtype=dtype)
    right = torch.ones(vector_size, dtype=dtype)
    matrix = torch.ones((matrix_size, matrix_size), dtype=dtype)
    row = torch.ones(matrix_size, dtype=dtype)
    strided_storage = torch.ones(vector_size * 2, dtype=dtype)
    strided = strided_storage[::2]

    return {
        "DENSE_F64_ADD_MS": _time_torch_operation(
            lambda: left + right, repetitions, 2.0
        ),
        "SCALAR_F64_MULTIPLY_MS": _time_torch_operation(
            lambda: left * 1.0001, repetitions, 1.0001
        ),
        "BROADCAST_ADD_MS": _time_torch_operation(
            lambda: matrix + row, repetitions, 2.0
        ),
        "STRIDED_ADD_MS": _time_torch_operation(
            lambda: right + strided, repetitions, 2.0
        ),
    }


def benchmark(command: str, torch, config: dict[str, int], iterations: int, warmup: int):
    samples = {
        implementation: {name: [] for name in BENCHMARKS}
        for implementation in ("Pilang", "PyTorch")
    }

    for run_index in range(warmup + iterations):
        order = ("Pilang", "PyTorch")
        if run_index % 2:
            order = tuple(reversed(order))
        for implementation in order:
            values = (
                run_pilang_once(command)
                if implementation == "Pilang"
                else run_pytorch_once(torch, config)
            )
            if run_index >= warmup:
                for name, elapsed_ms in values.items():
                    samples[implementation][name].append(elapsed_ms)
    return samples


def build_report(timestamp, command, torch_version, config, samples, iterations, warmup):
    lines = [
        "Pilang tensor kernels vs PyTorch CPU",
        f"Timestamp: {timestamp.isoformat(timespec='seconds')}",
        f"Pilang executable: {command}",
        f"PyTorch version: {torch_version} (CPU, float64, 1 thread)",
        f"Measured runs: {iterations}; warm-up runs: {warmup}",
        (
            "Workload: "
            f"vector={config['vector_size']}, "
            f"matrix={config['matrix_size']}x{config['matrix_size']}, "
            f"repetitions={config['repetitions']}"
        ),
        "Times are median milliseconds per workload run; startup is excluded for Pilang.",
        "Speedup is PyTorch time / Pilang time; values above 1 favor Pilang.",
        "",
    ]

    header = (
        f"{'Workload':<26}"
        f"{'Pilang (ms)':>15}"
        f"{'PyTorch (ms)':>16}"
        f"{'Speedup':>12}"
    )
    lines.extend((header, "-" * len(header)))

    for name in BENCHMARKS:
        pilang_ms = statistics.median(samples["Pilang"][name])
        pytorch_ms = statistics.median(samples["PyTorch"][name])
        speedup = pytorch_ms / pilang_ms if pilang_ms else math.inf
        speedup_text = f"{speedup:.2f}x" if math.isfinite(speedup) else "n/a"
        lines.append(
            f"{name:<26}{pilang_ms:>15.3f}{pytorch_ms:>16.3f}{speedup_text:>12}"
        )
    return "\n".join(lines) + "\n"


def append_history(timestamp, command, torch_version, config, samples, iterations, warmup):
    file_exists = RESULTS_FILE.is_file() and RESULTS_FILE.stat().st_size > 0
    if file_exists:
        with RESULTS_FILE.open("r", encoding="utf-8", newline="") as results_file:
            existing_columns = next(csv.reader(results_file), [])
        if tuple(existing_columns) != RESULT_COLUMNS:
            raise RuntimeError(
                f"Unexpected results table format in {RESULTS_FILE}; refusing to append."
            )

    with RESULTS_FILE.open("a", encoding="utf-8", newline="") as results_file:
        writer = csv.writer(results_file, lineterminator="\n")
        if not file_exists:
            writer.writerow(RESULT_COLUMNS)
        else:
            writer.writerow([])
        for name in BENCHMARKS:
            pilang_ms = statistics.median(samples["Pilang"][name])
            pytorch_ms = statistics.median(samples["PyTorch"][name])
            speedup = pytorch_ms / pilang_ms if pilang_ms else ""
            writer.writerow(
                (
                    timestamp.isoformat(timespec="microseconds"),
                    name,
                    f"{pilang_ms:.3f}",
                    f"{pytorch_ms:.3f}",
                    f"{speedup:.4f}" if speedup != "" else "",
                    torch_version,
                    command,
                    iterations,
                    warmup,
                    config["vector_size"],
                    config["matrix_size"],
                    config["repetitions"],
                    "CPU float64; PyTorch threads=1; strided workload uses stride 2",
                )
            )


def main():
    args = parse_args()
    if args.iterations < 1:
        raise SystemExit("--iterations must be at least 1.")
    if args.warmup < 0:
        raise SystemExit("--warmup cannot be negative.")
    if not WORKLOAD.is_file():
        raise SystemExit(f"Tensor benchmark workload not found: {WORKLOAD}")

    try:
        import torch
    except ImportError as error:
        raise SystemExit(
            "PyTorch is required for the comparison. Install it with "
            "`python -m pip install torch`."
        ) from error

    torch.set_num_threads(1)
    config = read_workload_config()
    command = resolve_command(args.optimized_command)

    try:
        samples = benchmark(command, torch, config, args.iterations, args.warmup)
    except RuntimeError as error:
        raise SystemExit(str(error)) from error

    timestamp = datetime.now().astimezone()
    report = build_report(
        timestamp,
        command,
        torch.__version__,
        config,
        samples,
        args.iterations,
        args.warmup,
    )
    try:
        append_history(
            timestamp,
            command,
            torch.__version__,
            config,
            samples,
            args.iterations,
            args.warmup,
        )
    except RuntimeError as error:
        raise SystemExit(str(error)) from error
    print(report, end="")
    print(f"\nSaved results to: {RESULTS_FILE}")


if __name__ == "__main__":
    main()
