"""Python orchestration: baseline comparison (latency/GAP will be ported in the next step)."""

from __future__ import annotations

import csv
import shutil
from dataclasses import replace
from pathlib import Path

from .config import Templates
from .evaluate import average_hops, check_placement, placement_score
from .graph import generate_graph, pins_for
from .instance import write_instance
from .kernel import KernelResult, run_kernel
from .model import Graph, TopologyInstance
from .plot import bar_chart
from .render import render_graph, render_placement, render_topology
from .topology import generate_topology


def sample_values(start: int, end: int, count: int) -> list[int]:
    if start > end:
        raise ValueError("sample range start must not exceed end")
    if count <= 0:
        raise ValueError("samples must be positive")
    if count == 1:
        return [start]
    values: list[int] = []
    for index in range(count):
        ratio = index / (count - 1)
        value = int(round(start + (end - start) * ratio))
        if not values or values[-1] != value:
            values.append(value)
    return values


def _write_text(path: Path, text: str) -> None:
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_text(text, encoding="utf-8")


def _write_metrics(path: Path, rows: list[dict]) -> None:
    path.parent.mkdir(parents=True, exist_ok=True)
    if not rows:
        return
    with path.open("w", newline="", encoding="utf-8") as file:
        writer = csv.DictWriter(file, fieldnames=list(rows[0].keys()))
        writer.writeheader()
        writer.writerows(rows)


def run_baseline(
    templates: Templates,
    run_name: str,
    c_start: int,
    c_end: int,
    c_step: int,
    output_dir: Path,
    kernel_bin: Path | None = None,
    algorithms: list[str] | None = None,
) -> dict:
    if c_step <= 0:
        raise ValueError("c_step must be positive")
    algorithms = algorithms or ["mgpa", "b1", "b2", "b3", "b4", "b5"]
    if templates.graph.repeats != 1:
        raise NotImplementedError("baseline repeats > 1 will be ported with the full experiment matrix")
    if c_start < templates.graph.sources:
        raise ValueError("c_start must be at least graph.sources")

    experiment_dir = output_dir / run_name / "baseline"
    experiment_dir.mkdir(parents=True, exist_ok=True)

    first_topology = generate_topology(replace(templates.topology, stations=c_start), templates.specs)
    graph = generate_graph(templates.graph, first_topology, templates.specs)
    _write_text(experiment_dir / "graph.txt", render_graph(graph))

    summary: list[dict] = []
    c_values = list(range(c_start, c_end + 1, c_step))
    for stations in c_values:
        instance = generate_topology(replace(templates.topology, stations=stations), templates.specs)
        sample_dir = experiment_dir / f"stations_{stations}"
        instance_dir = sample_dir / "instance"
        write_instance(instance_dir, instance, graph, templates.placement)
        _write_text(sample_dir / "topology.txt", render_topology(instance))
        _write_text(sample_dir / "graph.txt", render_graph(graph))

        entries: list[tuple[str, float | None]] = []
        for algorithm in algorithms:
            output_algo = sample_dir / algorithm
            try:
                result = run_kernel(instance_dir, output_algo, algorithm, kernel_bin=kernel_bin)
            except Exception as exception:  # noqa: BLE001 - the orchestration records NA
                summary.append(
                    {
                        "algorithm": algorithm,
                        "stations": stations,
                        "score": "NA",
                        "time_ms": "NA",
                        "status": f"NA: {exception}",
                    }
                )
                entries.append((algorithm, None))
                continue

            score = result.score
            status = result.status
            if status == "ok" and result.placement:
                reason = check_placement(instance, graph, result.placement)
                if reason is not None:
                    status = f"invalid: {reason}"
                    score = None
                else:
                    score = placement_score(instance, graph, result.placement, templates.placement.beta, templates.placement.hop_decay)
                    hops = average_hops(instance, graph, result.placement)
                    if result.score is not None and abs(result.score - score) > 1e-6 * max(1.0, abs(score)):
                        raise RuntimeError(
                            f"kernel/Python score mismatch for {algorithm} stations={stations}: "
                            f"{result.score} vs {score}"
                        )
                    _write_text(
                        output_algo / "placement.txt",
                        render_placement(instance, graph, result.placement),
                    )
                    _write_metrics(
                        output_algo / "python_metrics.csv",
                        [
                            {
                                "algorithm": algorithm,
                                "stations": stations,
                                "score": score,
                                "avg_hops": hops,
                                "time_ms": result.time_ms,
                                "status": status,
                            }
                        ],
                    )
            else:
                score = None

            summary.append(
                {
                    "algorithm": algorithm,
                    "stations": stations,
                    "score": "NA" if score is None else f"{score:.6f}",
                    "time_ms": "NA" if result.time_ms is None else f"{result.time_ms:.6f}",
                    "status": status,
                }
            )
            entries.append((algorithm, score))

        bar_chart(experiment_dir / f"{stations}.svg", f"stations={stations}", entries)

    _write_metrics(experiment_dir / "scores.csv", summary)
    return {
        "experiment_dir": experiment_dir,
        "stations": c_values,
        "summary": summary,
    }


def run_latency(*args, **kwargs) -> dict:
    raise NotImplementedError("latency orchestration will be ported to Python in the next step")


def run_gap(*args, **kwargs) -> dict:
    raise NotImplementedError("gap orchestration will be ported to Python in the next step")
