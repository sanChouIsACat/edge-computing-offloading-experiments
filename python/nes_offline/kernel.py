"""Invoke the C++ kernel and read its placement/metrics output."""

from __future__ import annotations

import csv
import os
import subprocess
from dataclasses import dataclass, field
from pathlib import Path

PROJECT_ROOT = Path(__file__).resolve().parents[2]


class KernelError(RuntimeError):
    pass


@dataclass
class KernelResult:
    algorithm: str
    status: str
    score: float | None
    normalized_score: float | None
    cost_max: float | None
    locality_max: float | None
    average_hops: float | None
    time_ms: float | None
    payment_total: float | None
    placement: dict[int, int]
    payments: list[dict] = field(default_factory=list)
    metrics: dict[str, str] = field(default_factory=dict)


def _parse_optional_float(value: str | None) -> float | None:
    if value is None or value == "" or value.upper() == "NA":
        return None
    return float(value)


def default_kernel_bin() -> Path:
    configured = os.environ.get("NES_KERNEL")
    return Path(configured) if configured else PROJECT_ROOT / "build" / "kernel"


def run_kernel(
    instance_dir: Path,
    output_dir: Path,
    algorithm: str,
    kernel_bin: Path | None = None,
    timeout: float | None = None,
    time_limit: float | None = None,
    mip_gap: float | None = None,
) -> KernelResult:
    binary = Path(kernel_bin) if kernel_bin is not None else default_kernel_bin()
    if not binary.exists():
        raise KernelError(f"kernel binary not found: {binary} (build it with cmake --build build)")
    output_dir.mkdir(parents=True, exist_ok=True)
    command = [str(binary), "--instance", str(instance_dir), "--algo", algorithm, "--out", str(output_dir)]
    if time_limit is not None:
        command += ["--time-limit", str(time_limit)]
    if mip_gap is not None:
        command += ["--mip-gap", str(mip_gap)]
    completed = subprocess.run(command, capture_output=True, text=True, timeout=timeout)
    if completed.returncode != 0:
        raise KernelError(
            f"kernel failed ({completed.returncode}) for {algorithm}: {completed.stderr.strip() or completed.stdout.strip()}"
        )

    metrics: dict[str, str] = {}
    metrics_path = output_dir / "metrics.csv"
    if metrics_path.exists():
        with metrics_path.open(newline="", encoding="utf-8") as file:
            for row in csv.DictReader(file):
                metrics[row["key"]] = row["value"]

    placement: dict[int, int] = {}
    placement_path = output_dir / "placement.csv"
    if placement_path.exists():
        with placement_path.open(newline="", encoding="utf-8") as file:
            for row in csv.DictReader(file):
                if row.get("operator") and row.get("node"):
                    placement[int(row["operator"])] = int(row["node"])

    payments: list[dict] = []
    payments_path = output_dir / "payments.csv"
    if payments_path.exists():
        with payments_path.open(newline="", encoding="utf-8") as file:
            for row in csv.DictReader(file):
                if not row.get("worker"):
                    continue
                payments.append(
                    {
                        "worker": int(row["worker"]),
                        "total": float(row["total"]),
                        "unit": float(row["unit"]),
                        "allocated_compute": int(row["allocated_compute"]),
                        "alpha": float(row["alpha"]),
                        "claimed_operators": [int(item) for item in row["claimed_operators"].split(";") if item],
                    }
                )

    return KernelResult(
        algorithm=metrics.get("algorithm", algorithm),
        status=metrics.get("status", "unknown"),
        score=_parse_optional_float(metrics.get("score")),
        normalized_score=_parse_optional_float(metrics.get("normalized_score")),
        cost_max=_parse_optional_float(metrics.get("cost_max")),
        locality_max=_parse_optional_float(metrics.get("locality_max")),
        average_hops=_parse_optional_float(metrics.get("avg_hops")),
        time_ms=_parse_optional_float(metrics.get("time_ms")),
        payment_total=_parse_optional_float(metrics.get("payment_total")),
        placement=placement,
        payments=payments,
        metrics=metrics,
    )
