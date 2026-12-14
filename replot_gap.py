#!/usr/bin/env python3
"""Rebuild GAP heatmaps from existing gap.csv (no rerun)."""
from __future__ import annotations

import argparse
import csv
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent / "python"))

from nes_offline.plot import heatmap  # noqa: E402


def parse_value(value: str) -> float | None:
    return None if value in ("", "NA") else float(value)


def main() -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("directory", nargs="?", default="output/最优GAP")
    args = parser.parse_args()
    directory = Path(args.directory)
    with (directory / "gap.csv").open(newline="", encoding="utf-8") as handle:
        rows = list(csv.DictReader(handle))
    if not rows:
        print("no rows")
        return 1

    cells = {(row["algorithm"], int(row["stations"]), int(row["nodes"])): row for row in rows}
    stations = sorted({int(row["stations"]) for row in rows})
    nodes = sorted({int(row["nodes"]) for row in rows})
    station_labels = [str(value) for value in stations]
    node_labels = [str(value) for value in nodes]

    specs = [
        ("ILP", "ILP", "score"),
        ("MGPA", "MGPA", "score"),
        ("GAP", "GAP", "score"),
    ]
    for name, title, colorbar_label in specs:
        matrix: list[list[float | None]] = [[None for _ in stations] for _ in nodes]
        labels: list[list[str]] = [["NA" for _ in stations] for _ in nodes]
        annotations: list[list[str | None]] = [[None for _ in stations] for _ in nodes]
        for row_index, node in enumerate(nodes):
            for column_index, station in enumerate(stations):
                if name == "GAP":
                    source = cells[("ILP", station, node)]
                    value = parse_value(source["gap"])
                    state = source.get("gap_status", "NA")
                else:
                    source = cells[(name, station, node)]
                    value = parse_value(source["score"])
                    state = source.get("status", "NA")
                if value is None:
                    labels[row_index][column_index] = "TO" if state == "TO" else "NA"
                else:
                    matrix[row_index][column_index] = value
                    if name in ("ILP", "GAP") and state == "approx":
                        annotations[row_index][column_index] = "AS"

        values = [value for row in matrix for value in row if value is not None]
        minimum = min(values) if values else 0.0
        maximum = max(values) if values else 1.0
        heatmap(
            directory / f"{name.lower() if name == 'GAP' else name}.pdf",
            title,
            station_labels,
            node_labels,
            matrix,
            minimum,
            maximum,
            x_label="charging stations C",
            y_label="graph nodes N",
            colorbar_label=colorbar_label,
            missing_labels=labels,
            annotations=annotations if name in ("ILP", "GAP") else None,
        )
        stale = directory / f"{name.lower() if name == 'GAP' else name}.svg"
        if stale.exists():
            stale.unlink()
    print(f"rebuilt GAP charts in {directory}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
