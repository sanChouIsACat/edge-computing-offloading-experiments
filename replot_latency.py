#!/usr/bin/env python3
"""Rebuild latency heatmaps from existing times.csv (no rerun)."""
from __future__ import annotations

import argparse
import csv
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent / "python"))

from nes_offline.plot import heatmap  # noqa: E402


def parse_time(value: str) -> float | None:
    return None if value in ("", "NA") else float(value)


def main() -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("directory", nargs="?", default="output/real-run/放置阶段耗时")
    args = parser.parse_args()
    directory = Path(args.directory)
    with (directory / "times.csv").open(newline="", encoding="utf-8") as handle:
        rows = list(csv.DictReader(handle))
    if not rows:
        print("no rows")
        return 1

    algorithms: list[str] = []
    for row in rows:
        if row["algorithm"] not in algorithms:
            algorithms.append(row["algorithm"])
    stations = sorted({int(row["stations"]) for row in rows})
    nodes = sorted({int(row["nodes"]) for row in rows})
    matrices: dict[str, list[list[float | None]]] = {
        algorithm: [[None for _ in stations] for _ in nodes] for algorithm in algorithms
    }
    labels: dict[str, list[list[str]]] = {
        algorithm: [["NA" for _ in stations] for _ in nodes] for algorithm in algorithms
    }
    times: list[float] = []
    for row in rows:
        row_index = nodes.index(int(row["nodes"]))
        column_index = stations.index(int(row["stations"]))
        value = parse_time(row["time_ms"])
        if value is None:
            labels[row["algorithm"]][row_index][column_index] = (
                "TO" if "timed out" in row["status"] else "NA"
            )
            continue
        times.append(value)
        matrices[row["algorithm"]][row_index][column_index] = value

    minimum = min(times) if times else 0.0
    maximum = max(times) if times else 1.0
    station_labels = [str(value) for value in stations]
    node_labels = [str(value) for value in nodes]
    for algorithm in algorithms:
        heatmap(
            directory / f"{algorithm}.pdf",
            f"{algorithm} placement time",
            station_labels,
            node_labels,
            matrices[algorithm],
            minimum,
            maximum,
            x_label="charging stations C",
            y_label="graph nodes N",
            colorbar_label="placement time (ms)",
            missing_labels=labels[algorithm],
        )
        stale = directory / f"{algorithm}.svg"
        if stale.exists():
            stale.unlink()
    print(f"rebuilt {len(algorithms)} charts in {directory}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
