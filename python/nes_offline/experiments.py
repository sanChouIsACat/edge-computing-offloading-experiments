"""Python orchestration for the baseline, latency and GAP experiments."""

from __future__ import annotations

import csv
import statistics
import tempfile
from contextlib import nullcontext
from dataclasses import replace
from pathlib import Path

from .config import Templates
from .evaluate import (
    average_hops,
    check_placement,
    normalized_placement_score,
    placement_score,
    total_capacity_possible,
)
from .graph import generate_graph
from .instance import write_instance
from .kernel import run_kernel
from .plot import bar_chart, heatmap
from .render import render_graph, render_placement, render_topology
from .topology import generate_topology

DEFAULT_BASELINE_ALGORITHMS = ["MGPA", "RTR-W", "MST-Greedy", "SOO", "NEMO-GEN", "CESP"]
KERNEL_TIMEOUT_S = 60.0
GAP_KERNEL_TIMEOUT_S = 120.0

# CLI 用简称；output 的实验目录用文档里的实验全名。
EXPERIMENT_DIR_NAMES = {
    "baseline": "baseline对比",
    "latency": "放置阶段耗时",
    "gap": "最优GAP",
}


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
    if c_step <= 0 or c_end < c_start:
        raise ValueError("baseline: invalid stations range/step")
    algorithms = algorithms or list(DEFAULT_BASELINE_ALGORITHMS)
    if templates.graph.repeats != 1:
        raise NotImplementedError("baseline repeats > 1 will be ported with the full experiment matrix")
    if c_start < templates.graph.sources:
        raise ValueError("c_start must be at least graph.sources")

    experiment_dir = output_dir / run_name / EXPERIMENT_DIR_NAMES["baseline"]
    experiment_dir.mkdir(parents=True, exist_ok=True)

    first_topology = generate_topology(replace(templates.topology, stations=c_start), templates.specs)
    graph = generate_graph(templates.graph, first_topology, templates.specs)
    _write_text(experiment_dir / "graph.txt", render_graph(graph))

    summary: list[dict] = []
    c_values = list(range(c_start, c_end + 1, c_step))
    for stations in c_values:
        instance = generate_topology(replace(templates.topology, stations=stations), templates.specs)
        sample_dir = experiment_dir / str(stations)
        instance_dir = sample_dir / "instance"
        write_instance(instance_dir, instance, graph, templates.placement)
        _write_text(sample_dir / "topology.txt", render_topology(instance))

        sample_metrics: list[dict] = []
        entries: list[tuple[str, float | None]] = []
        for algorithm in algorithms:
            output_algo = sample_dir / algorithm
            try:
                result = run_kernel(
                    instance_dir, output_algo, algorithm, kernel_bin=kernel_bin, timeout=KERNEL_TIMEOUT_S
                )
            except Exception as exception:  # noqa: BLE001 - the orchestration records NA
                summary.append(
                    {
                        "algorithm": algorithm,
                        "stations": stations,
                        "raw_score": "NA",
                        "normalized_score": "NA",
                        "time_ms": "NA",
                        "status": f"NA: {exception}",
                    }
                )
                sample_metrics.append(
                    {
                        "algorithm": algorithm,
                        "raw_score": "NA",
                        "normalized_score": "NA",
                        "time_ms": "NA",
                        "status": f"NA: {exception}",
                    }
                )
                entries.append((algorithm, None))
                continue

            raw_score = result.score
            normalized = result.normalized_score
            status = result.status
            if status == "ok" and result.placement:
                reason = check_placement(instance, graph, result.placement)
                if reason is not None:
                    status = f"invalid: {reason}"
                    raw_score = None
                    normalized = None
                else:
                    raw_score = placement_score(
                        instance, graph, result.placement, templates.placement.beta, templates.placement.hop_decay
                    )
                    normalized = normalized_placement_score(
                        instance, graph, result.placement, templates.placement.beta, templates.placement.hop_decay
                    )
                    hops = average_hops(instance, graph, result.placement)
                    if result.score is not None and abs(result.score - raw_score) > 1e-6 * max(1.0, abs(raw_score)):
                        raise RuntimeError(
                            f"kernel/Python raw score mismatch for {algorithm} stations={stations}: "
                            f"{result.score} vs {raw_score}"
                        )
                    if result.normalized_score is not None and abs(result.normalized_score - normalized) > 1e-6:
                        raise RuntimeError(
                            f"kernel/Python normalized score mismatch for {algorithm} stations={stations}: "
                            f"{result.normalized_score} vs {normalized}"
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
                                "raw_score": raw_score,
                                "normalized_score": normalized,
                                "avg_hops": hops,
                                "time_ms": result.time_ms,
                                "status": status,
                            }
                        ],
                    )
            else:
                raw_score = None
                normalized = None

            summary.append(
                {
                    "algorithm": algorithm,
                    "stations": stations,
                    "raw_score": "NA" if raw_score is None else f"{raw_score:.6f}",
                    "normalized_score": "NA" if normalized is None else f"{normalized:.6f}",
                    "time_ms": "NA" if result.time_ms is None else f"{result.time_ms:.6f}",
                    "status": status,
                }
            )
            sample_metrics.append(
                {
                    "algorithm": algorithm,
                    "raw_score": "NA" if raw_score is None else f"{raw_score:.6f}",
                    "normalized_score": "NA" if normalized is None else f"{normalized:.6f}",
                    "time_ms": "NA" if result.time_ms is None else f"{result.time_ms:.6f}",
                    "status": status,
                }
            )
            entries.append((algorithm, normalized))

        _write_metrics(sample_dir / "metrics.csv", sample_metrics)
        print(
            f"[baseline] C={stations}: "
            + ", ".join(
                f"{row['algorithm']}={row['normalized_score']}({row['status']})" for row in sample_metrics
            ),
            flush=True,
        )
        bar_chart(experiment_dir / f"{stations}.svg", f"stations={stations} normalized W", entries)
    return {
        "experiment_dir": experiment_dir,
        "stations": c_values,
        "summary": summary,
    }


def _matrix_range(matrix: list[list[float | None]]) -> tuple[float, float]:
    values = [value for row in matrix for value in row if value is not None]
    if not values:
        return 0.0, 1.0
    return min(values), max(values)


def _write_experiment_text(base: Path, instance, graph) -> None:
    _write_text(base / "topology.txt", render_topology(instance))
    _write_text(base / "graph.txt", render_graph(graph))


def run_latency(
    templates: Templates,
    run_name: str,
    c_start: int,
    c_end: int,
    node_start: int,
    node_end: int,
    samples: int,
    debug: bool,
    output_dir: Path,
    kernel_bin: Path | None = None,
    algorithms: list[str] | None = None,
) -> dict:
    algorithms = algorithms or list(DEFAULT_BASELINE_ALGORITHMS)
    if templates.graph.repeats <= 0:
        raise ValueError("graph.repeats must be positive")
    c_values = sample_values(c_start, c_end, samples)
    n_values = sample_values(node_start, node_end, samples)
    experiment_dir = output_dir / run_name / EXPERIMENT_DIR_NAMES["latency"]
    experiment_dir.mkdir(parents=True, exist_ok=True)

    topologies = {c: generate_topology(replace(templates.topology, stations=c), templates.specs) for c in c_values}
    # Generate the fixed graph at the largest C so that large-N graphs are feasible; small-C cells then
    # legitimately show NA when the graph cannot fit.
    graph_topology = topologies[c_values[-1]]
    graphs: dict[int, object | None] = {}
    failures: dict[int, str] = {}
    for nodes in n_values:
        try:
            graphs[nodes] = generate_graph(
                replace(templates.graph, nodes=nodes, seed=templates.graph.seed + nodes),
                graph_topology,
                templates.specs,
            )
        except Exception as exception:  # noqa: BLE001 - infeasible rows are NA
            graphs[nodes] = None
            failures[nodes] = str(exception)
            print(f"[latency] graph N={nodes} infeasible: {exception}", flush=True)

    matrices: dict[str, list[list[float | None]]] = {
        algorithm: [[None for _ in c_values] for _ in n_values] for algorithm in algorithms
    }
    rows: list[dict] = []
    for column, stations in enumerate(c_values):
        instance = topologies[stations]
        for row, nodes in enumerate(n_values):
            graph = graphs[nodes]
            if graph is None:
                for algorithm in algorithms:
                    rows.append(
                        {
                            "algorithm": algorithm,
                            "stations": stations,
                            "nodes": nodes,
                            "time_ms": "NA",
                            "raw_score": "NA",
                            "normalized_score": "NA",
                            "status": f"NA: {failures[nodes]}",
                        }
                    )
                continue

            if not total_capacity_possible(instance, graph):
                for algorithm in algorithms:
                    rows.append(
                        {
                            "algorithm": algorithm,
                            "stations": stations,
                            "nodes": nodes,
                            "time_ms": "NA",
                            "raw_score": "NA",
                            "normalized_score": "NA",
                            "status": "NA: total F/M capacity",
                        }
                    )
                print(f"[latency] C={stations} N={nodes}: NA total F/M capacity", flush=True)
                continue

            if debug:
                base = experiment_dir / f"{stations}_{nodes}"
                base.mkdir(parents=True, exist_ok=True)
                _write_experiment_text(base, instance, graph)
                context = nullcontext(base)
            else:
                context = tempfile.TemporaryDirectory()

            with context as base_value:
                base = Path(base_value)
                instance_dir = base / "instance"
                write_instance(instance_dir, instance, graph, templates.placement)
                cell_metrics: list[str] = []
                for algorithm in algorithms:
                    output_algo = base / algorithm
                    times: list[float] = []
                    score: float | None = None
                    normalized: float | None = None
                    status = "ok"
                    for _ in range(templates.graph.repeats):
                        try:
                            result = run_kernel(
                                instance_dir, output_algo, algorithm, kernel_bin=kernel_bin, timeout=KERNEL_TIMEOUT_S
                            )
                        except Exception as exception:  # noqa: BLE001 - kernel failures are NA
                            status = f"NA: {exception}"
                            break
                        if result.status != "ok" or result.time_ms is None:
                            status = f"NA: {result.status}"
                            break
                        times.append(result.time_ms)
                        score = result.score
                        normalized = result.normalized_score
                        if debug and result.placement:
                            _write_text(output_algo / "placement.txt", render_placement(instance, graph, result.placement))
                    time_ms = statistics.median(times) if status == "ok" and len(times) == templates.graph.repeats else None
                    if time_ms is not None:
                        matrices[algorithm][row][column] = time_ms
                    rows.append(
                        {
                            "algorithm": algorithm,
                            "stations": stations,
                            "nodes": nodes,
                            "time_ms": "NA" if time_ms is None else f"{time_ms:.6f}",
                            "raw_score": "NA" if score is None or time_ms is None else f"{score:.6f}",
                            "normalized_score": "NA" if normalized is None or time_ms is None else f"{normalized:.6f}",
                            "status": status,
                        }
                    )
                    cell_metrics.append(
                        f"{algorithm}={rows[-1]['normalized_score']}({status})"
                    )
                print(f"[latency] C={stations} N={nodes}: " + ", ".join(cell_metrics), flush=True)

    _write_metrics(experiment_dir / "times.csv", rows)
    # Per-cell progress is printed below in the loop; keep aggregation after.
    station_labels = [str(value) for value in c_values]
    node_labels = [str(value) for value in n_values]
    all_times = [value for algorithm in algorithms for row in matrices[algorithm] for value in row if value is not None]
    minimum = min(all_times) if all_times else 0.0
    maximum = max(all_times) if all_times else 1.0
    for algorithm in algorithms:
        heatmap(
            experiment_dir / f"{algorithm}.svg",
            f"{algorithm} placement time",
            station_labels,
            node_labels,
            matrices[algorithm],
            minimum,
            maximum,
            x_label="charging stations C",
            y_label="graph nodes N",
            colorbar_label="placement time (ms)",
        )
    return {"experiment_dir": experiment_dir, "cells": rows}


def run_gap(
    templates: Templates,
    run_name: str,
    c_start: int,
    c_end: int,
    node_start: int,
    node_end: int,
    samples: int,
    debug: bool,
    output_dir: Path,
    kernel_bin: Path | None = None,
) -> dict:
    if templates.graph.repeats != 1:
        raise NotImplementedError("GAP requires graph.repeats = 1")
    c_values = sample_values(c_start, c_end, samples)
    n_values = sample_values(node_start, node_end, samples)
    experiment_dir = output_dir / run_name / EXPERIMENT_DIR_NAMES["gap"]
    experiment_dir.mkdir(parents=True, exist_ok=True)

    topologies = {c: generate_topology(replace(templates.topology, stations=c), templates.specs) for c in c_values}
    # Generate the fixed graph at the largest C so that large-N graphs are feasible; small-C cells then
    # legitimately show NA when the graph cannot fit.
    graph_topology = topologies[c_values[-1]]
    graphs: dict[int, object | None] = {}
    failures: dict[int, str] = {}
    for nodes in n_values:
        try:
            graphs[nodes] = generate_graph(
                replace(templates.graph, nodes=nodes, seed=templates.graph.seed + nodes),
                graph_topology,
                templates.specs,
            )
        except Exception as exception:  # noqa: BLE001 - infeasible rows are NA
            graphs[nodes] = None
            failures[nodes] = str(exception)
            print(f"[gap] graph N={nodes} infeasible: {exception}", flush=True)

    ilp_values = [[None for _ in c_values] for _ in n_values]
    mgpa_values = [[None for _ in c_values] for _ in n_values]
    gap_values = [[None for _ in c_values] for _ in n_values]
    rows: list[dict] = []
    csv_rows: list[dict] = []
    for column, stations in enumerate(c_values):
        instance = topologies[stations]
        for row, nodes in enumerate(n_values):
            graph = graphs[nodes]
            if graph is None:
                rows.append(
                    {
                        "stations": stations,
                        "nodes": nodes,
                        "ilp_score": "NA",
                        "mgpa_score": "NA",
                        "ilp_raw_score": "NA",
                        "mgpa_raw_score": "NA",
                        "gap": "NA",
                        "ilp_ms": "NA",
                        "mgpa_ms": "NA",
                        "status": f"NA: {failures[nodes]}",
                    }
                )
                for csv_algorithm in ("ILP", "MGPA"):
                    csv_rows.append(
                        {
                            "algorithm": csv_algorithm,
                            "stations": stations,
                            "nodes": nodes,
                            "score": "NA",
                            "raw_score": "NA",
                            "time_ms": "NA",
                            "gap": "NA",
                            "status": f"NA: {failures[nodes]}",
                        }
                    )
                continue

            if not total_capacity_possible(instance, graph):
                rows.append(
                    {
                        "stations": stations,
                        "nodes": nodes,
                        "ilp_score": "NA",
                        "mgpa_score": "NA",
                        "ilp_raw_score": "NA",
                        "mgpa_raw_score": "NA",
                        "gap": "NA",
                        "ilp_ms": "NA",
                        "mgpa_ms": "NA",
                        "status": "NA: total F/M capacity",
                    }
                )
                for csv_algorithm in ("ILP", "MGPA"):
                    csv_rows.append(
                        {
                            "algorithm": csv_algorithm,
                            "stations": stations,
                            "nodes": nodes,
                            "score": "NA",
                            "raw_score": "NA",
                            "time_ms": "NA",
                            "gap": "NA",
                            "status": "NA: total F/M capacity",
                        }
                    )
                print(f"[gap] C={stations} N={nodes}: NA total F/M capacity", flush=True)
                continue

            if debug:
                base = experiment_dir / f"{stations}_{nodes}"
                base.mkdir(parents=True, exist_ok=True)
                _write_experiment_text(base, instance, graph)
                context = nullcontext(base)
            else:
                context = tempfile.TemporaryDirectory()

            with context as base_value:
                base = Path(base_value)
                instance_dir = base / "instance"
                write_instance(
                    instance_dir,
                    instance,
                    graph,
                    templates.placement,
                    ilp_time_limit_s=templates.ilp_time_limit_s,
                    ilp_mip_gap=templates.ilp_mip_gap,
                )
                try:
                    mgpa = run_kernel(
                        instance_dir, base / "MGPA", "MGPA", kernel_bin=kernel_bin, timeout=GAP_KERNEL_TIMEOUT_S
                    )
                    ilp = run_kernel(
                        instance_dir,
                        base / "ILP",
                        "ILP",
                        kernel_bin=kernel_bin,
                        timeout=GAP_KERNEL_TIMEOUT_S,
                        time_limit=templates.ilp_time_limit_s,
                        mip_gap=templates.ilp_mip_gap,
                    )
                except Exception as exception:  # noqa: BLE001 - kernel failures are NA
                    rows.append(
                        {
                            "stations": stations,
                            "nodes": nodes,
                            "ilp_score": "NA",
                            "mgpa_score": "NA",
                            "ilp_raw_score": "NA",
                            "mgpa_raw_score": "NA",
                            "gap": "NA",
                            "ilp_ms": "NA",
                            "mgpa_ms": "NA",
                            "status": f"NA: {exception}",
                        }
                    )
                    for csv_algorithm in ("ILP", "MGPA"):
                        csv_rows.append(
                            {
                                "algorithm": csv_algorithm,
                                "stations": stations,
                                "nodes": nodes,
                                "score": "NA",
                                "raw_score": "NA",
                                "time_ms": "NA",
                                "gap": "NA",
                                "status": f"NA: {exception}",
                            }
                        )
                    continue

                status = "ok"
                if mgpa.status != "ok" or not mgpa.placement:
                    status = f"NA: mgpa {mgpa.status}"
                elif ilp.status != "optimal" or not ilp.placement:
                    status = f"NA: ilp {ilp.status}"

                if status == "ok":
                    mgpa_raw = placement_score(
                        instance, graph, mgpa.placement, templates.placement.beta, templates.placement.hop_decay
                    )
                    ilp_raw = placement_score(
                        instance, graph, ilp.placement, templates.placement.beta, templates.placement.hop_decay
                    )
                    mgpa_score = normalized_placement_score(
                        instance, graph, mgpa.placement, templates.placement.beta, templates.placement.hop_decay
                    )
                    ilp_score = normalized_placement_score(
                        instance, graph, ilp.placement, templates.placement.beta, templates.placement.hop_decay
                    )
                    gap = (ilp_score - mgpa_score) / abs(ilp_score) if abs(ilp_score) > 1e-9 else ilp_score - mgpa_score
                    mgpa_values[row][column] = mgpa_score
                    ilp_values[row][column] = ilp_score
                    gap_values[row][column] = gap
                    if debug:
                        _write_text(base / "MGPA" / "placement.txt", render_placement(instance, graph, mgpa.placement))
                        _write_text(base / "ILP" / "placement.txt", render_placement(instance, graph, ilp.placement))
                    rows.append(
                        {
                            "stations": stations,
                            "nodes": nodes,
                            "ilp_score": f"{ilp_score:.6f}",
                            "mgpa_score": f"{mgpa_score:.6f}",
                            "ilp_raw_score": f"{ilp_raw:.6f}",
                            "mgpa_raw_score": f"{mgpa_raw:.6f}",
                            "gap": f"{gap:.6f}",
                            "ilp_ms": "NA" if ilp.time_ms is None else f"{ilp.time_ms:.6f}",
                            "mgpa_ms": "NA" if mgpa.time_ms is None else f"{mgpa.time_ms:.6f}",
                            "status": status,
                        }
                    )
                    csv_rows.append(
                        {
                            "algorithm": "ILP",
                            "stations": stations,
                            "nodes": nodes,
                            "score": f"{ilp_score:.6f}",
                            "raw_score": f"{ilp_raw:.6f}",
                            "time_ms": "NA" if ilp.time_ms is None else f"{ilp.time_ms:.6f}",
                            "gap": f"{gap:.6f}",
                            "status": status,
                        }
                    )
                    csv_rows.append(
                        {
                            "algorithm": "MGPA",
                            "stations": stations,
                            "nodes": nodes,
                            "score": f"{mgpa_score:.6f}",
                            "raw_score": f"{mgpa_raw:.6f}",
                            "time_ms": "NA" if mgpa.time_ms is None else f"{mgpa.time_ms:.6f}",
                            "gap": f"{gap:.6f}",
                            "status": status,
                        }
                    )
                else:
                    rows.append(
                        {
                            "stations": stations,
                            "nodes": nodes,
                            "ilp_score": "NA",
                            "mgpa_score": "NA",
                            "ilp_raw_score": "NA",
                            "mgpa_raw_score": "NA",
                            "gap": "NA",
                            "ilp_ms": "NA",
                            "mgpa_ms": "NA",
                            "status": status,
                        }
                    )
                    for csv_algorithm in ("ILP", "MGPA"):
                        csv_rows.append(
                            {
                                "algorithm": csv_algorithm,
                                "stations": stations,
                                "nodes": nodes,
                                "score": "NA",
                                "raw_score": "NA",
                                "time_ms": "NA",
                                "gap": "NA",
                                "status": status,
                            }
                        )

    _write_metrics(experiment_dir / "gap.csv", csv_rows)
    station_labels = [str(value) for value in c_values]
    node_labels = [str(value) for value in n_values]
    for name, matrix, title, colorbar_label in (
        ("ILP", ilp_values, "ILP normalized W", "normalized W (dimensionless, 0-1)"),
        ("MGPA", mgpa_values, "MGPA normalized W", "normalized W (dimensionless, 0-1)"),
        ("gap", gap_values, "GAP of normalized W", "relative gap (dimensionless)"),
    ):
        minimum, maximum = _matrix_range(matrix)
        heatmap(
            experiment_dir / f"{name}.svg",
            title,
            station_labels,
            node_labels,
            matrix,
            minimum,
            maximum,
            x_label="charging stations C",
            y_label="graph nodes N",
            colorbar_label=colorbar_label,
        )
    return {"experiment_dir": experiment_dir, "cells": rows}
