#!/usr/bin/env python3
"""Rebuild baseline comparison charts from existing metrics.csv files (no rerun)."""
from __future__ import annotations

import argparse
import csv
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent / "python"))

from nes_offline.plot import score_chart  # noqa: E402


def parse_score(value: str) -> float | None:
    return None if value in ("", "NA") else float(value)


def main() -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("directory", nargs="?", default="output/real-run/baseline对比")
    args = parser.parse_args()
    directory = Path(args.directory)
    count = 0
    for sample in sorted(
        (path for path in directory.iterdir() if path.is_dir() and path.name.isdigit()),
        key=lambda path: int(path.name),
    ):
        metrics = sample / "metrics.csv"
        if not metrics.exists():
            continue
        with metrics.open(newline="", encoding="utf-8") as handle:
            rows = list(csv.DictReader(handle))
        if not rows:
            continue
        score_chart(
            directory / f"{sample.name}.pdf",
            f"station {sample.name}",
            [row["algorithm"] for row in rows],
            [parse_score(row["normalized_score"]) for row in rows],
            [parse_score(row["raw_score"]) for row in rows],
        )
        stale = directory / f"{sample.name}.svg"
        if stale.exists():
            stale.unlink()
        count += 1
    print(f"rebuilt {count} charts in {directory}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
