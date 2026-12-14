"""Python orchestration for the baseline, latency and GAP experiments."""

from __future__ import annotations

import csv
import tempfile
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
from .parallel import KernelTask, run_tasks
from .plot import heatmap, score_chart
from .render import render_graph, render_placement, render_topology
from .topology import generate_topology

DEFAULT_BASELINE_ALGORITHMS = ["MGPA", "RTR-W", "MST-Greedy", "SOO", "NEMO-GEN", "CESP"]
# CESP is intentionally not in the gate: it is an expensive fallback. MGPA is skipped only when all of
# these cheaper baselines fail to produce a legal placement.
MGPA_GATING_ALGORITHMS = {"RTR-W", "MST-Greedy", "SOO", "NEMO-GEN"}
KERNEL_TIMEOUT_S = 60.0
LATENCY_MGPA_TIMEOUT_S = 10.0
LATENCY_CESP_TIMEOUT_S = 45.0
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
        entries: list[tuple[str, float | None, float | None]] = []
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
                entries.append((algorithm, None, None))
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
            entries.append((algorithm, normalized, raw_score))

        _write_metrics(sample_dir / "metrics.csv", sample_metrics)
        print(
            f"[baseline] C={stations}: "
            + ", ".join(
                f"{row['algorithm']}={row['normalized_score']}({row['status']})" for row in sample_metrics
            ),
            flush=True,
        )
        score_chart(
            experiment_dir / f"{stations}.pdf",
            f"station {stations}",
            [algorithm for algorithm, _, _ in entries],
            [normalized for _, normalized, _ in entries],
            [raw for _, _, raw in entries],
        )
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
    if templates.graph.repeats != 1:
        raise NotImplementedError("latency requires graph.repeats = 1")
    c_values = sample_values(c_start, c_end, samples)
    n_values = sample_values(node_start, node_end, samples)
    experiment_dir = output_dir / run_name / EXPERIMENT_DIR_NAMES["latency"]
    experiment_dir.mkdir(parents=True, exist_ok=True)

    topologies = {c: generate_topology(replace(templates.topology, stations=c), templates.specs) for c in c_values}
    non_mgpa = [algorithm for algorithm in algorithms if algorithm != "MGPA"]
    gating = [algorithm for algorithm in non_mgpa if algorithm in MGPA_GATING_ALGORITHMS]
    run_order = non_mgpa + (["MGPA"] if "MGPA" in algorithms else [])
    matrices: dict[str, list[list[float | None]]] = {
        algorithm: [[None for _ in c_values] for _ in n_values] for algorithm in algorithms
    }
    rows: list[dict] = []

    with tempfile.TemporaryDirectory() as temporary:
        root = Path(temporary)
        plans: list[dict] = []
        tasks: list[KernelTask] = []
        for column, stations in enumerate(c_values):
            instance = topologies[stations]
            for row, nodes in enumerate(n_values):
                try:
                    graph = generate_graph(
                        replace(templates.graph, nodes=nodes, seed=templates.graph.seed + nodes),
                        instance,
                        templates.specs,
                    )
                except Exception as exception:  # noqa: BLE001 - graph infeasible at this C is NA
                    for algorithm in algorithms:
                        rows.append(
                            {
                                "algorithm": algorithm,
                                "stations": stations,
                                "nodes": nodes,
                                "time_ms": "NA",
                                "raw_score": "NA",
                                "normalized_score": "NA",
                                "status": f"NA: graph: {exception}",
                            }
                        )
                    print(f"[latency] C={stations} N={nodes}: NA graph: {exception}", flush=True)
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
                else:
                    base = root / f"{stations}_{nodes}"
                instance_dir = base / "instance"
                write_instance(instance_dir, instance, graph, templates.placement)
                plan = {
                    "key": (stations, nodes),
                    "stations": stations,
                    "nodes": nodes,
                    "row": row,
                    "column": column,
                    "base": base,
                    "instance": instance,
                    "graph": graph,
                }
                plans.append(plan)
                for algorithm in non_mgpa:
                    tasks.append(
                        KernelTask(
                            key=plan["key"],
                            instance_dir=instance_dir,
                            output_dir=base / algorithm,
                            algorithm=algorithm,
                            timeout=1.0,
                        )
                    )

        non_mgpa_outcomes = run_tasks(tasks)
        gating_ok: dict[tuple, bool] = {}
        for plan in plans:
            key = plan["key"]
            gating_ok[key] = any(
                (outcome := non_mgpa_outcomes.get((key, algorithm))) is not None
                and outcome.result is not None
                and outcome.result.status == "ok"
                and outcome.result.time_ms is not None
                for algorithm in gating
            )

        mgpa_tasks: list[KernelTask] = []
        if "MGPA" in algorithms:
            for plan in plans:
                if gating and not gating_ok[plan["key"]]:
                    continue
                mgpa_tasks.append(
                    KernelTask(
                        key=plan["key"],
                        instance_dir=plan["base"] / "instance",
                        output_dir=plan["base"] / "MGPA",
                        algorithm="MGPA",
                        timeout=1.0,
                    )
                )
        all_outcomes = dict(non_mgpa_outcomes)
        all_outcomes.update(run_tasks(mgpa_tasks))

        for plan in plans:
            key = plan["key"]
            stations = plan["stations"]
            nodes = plan["nodes"]
            row = plan["row"]
            column = plan["column"]
            cell_metrics: list[str] = []
            for algorithm in algorithms:
                if algorithm == "MGPA" and gating and not gating_ok[key]:
                    rows.append(
                        {
                            "algorithm": algorithm,
                            "stations": stations,
                            "nodes": nodes,
                            "time_ms": "NA",
                            "raw_score": "NA",
                            "normalized_score": "NA",
                            "status": "NA: skipped (RTR-W/MST-Greedy/SOO/NEMO-GEN failed)",
                        }
                    )
                    cell_metrics.append("MGPA=NA(skipped)")
                    continue

                outcome = all_outcomes.get((key, algorithm))
                if outcome is None:
                    rows.append(
                        {
                            "algorithm": algorithm,
                            "stations": stations,
                            "nodes": nodes,
                            "time_ms": "NA",
                            "raw_score": "NA",
                            "normalized_score": "NA",
                            "status": "NA: no kernel result",
                        }
                    )
                    cell_metrics.append(f"{algorithm}=NA(no result)")
                    continue
                if outcome.error is not None or outcome.result is None:
                    rows.append(
                        {
                            "algorithm": algorithm,
                            "stations": stations,
                            "nodes": nodes,
                            "time_ms": "NA",
                            "raw_score": "NA",
                            "normalized_score": "NA",
                            "status": f"NA: {outcome.error}",
                        }
                    )
                    cell_metrics.append(f"{algorithm}=NA({outcome.error})")
                    continue

                result = outcome.result
                if result.status != "ok" or result.time_ms is None:
                    rows.append(
                        {
                            "algorithm": algorithm,
                            "stations": stations,
                            "nodes": nodes,
                            "time_ms": "NA",
                            "raw_score": "NA",
                            "normalized_score": "NA",
                            "status": f"NA: {result.status}",
                        }
                    )
                    cell_metrics.append(f"{algorithm}=NA({result.status})")
                    continue

                time_ms = result.time_ms
                matrices[algorithm][row][column] = time_ms
                rows.append(
                    {
                        "algorithm": algorithm,
                        "stations": stations,
                        "nodes": nodes,
                        "time_ms": f"{time_ms:.6f}",
                        "raw_score": "NA" if result.score is None else f"{result.score:.6f}",
                        "normalized_score": "NA" if result.normalized_score is None else f"{result.normalized_score:.6f}",
                        "status": result.status,
                    }
                )
                cell_metrics.append(f"{algorithm}={time_ms:.3f}ms")
                if debug and result.placement:
                    _write_text(plan["base"] / algorithm / "placement.txt", render_placement(plan["instance"], plan["graph"], result.placement))
            print(f"[latency] C={stations} N={nodes}: " + ", ".join(cell_metrics), flush=True)

    _write_metrics(experiment_dir / "times.csv", rows)
    station_labels = [str(value) for value in c_values]
    node_labels = [str(value) for value in n_values]
    all_times = [value for algorithm in algorithms for row in matrices[algorithm] for value in row if value is not None]
    minimum = min(all_times) if all_times else 0.0
    maximum = max(all_times) if all_times else 1.0
    missing_labels = {
        algorithm: [["NA" for _ in c_values] for _ in n_values] for algorithm in algorithms
    }
    for row in rows:
        if row["status"] != "ok":
            missing_labels[row["algorithm"]][n_values.index(row["nodes"])][
                c_values.index(row["stations"])
            ] = "TO" if "timed out" in row["status"] else "NA"
    for algorithm in algorithms:
        heatmap(
            experiment_dir / f"{algorithm}.pdf",
            f"{algorithm} placement time",
            station_labels,
            node_labels,
            matrices[algorithm],
            minimum,
            maximum,
            x_label="charging stations C",
            y_label="graph nodes N",
            colorbar_label="placement time (ms)",
            missing_labels=missing_labels[algorithm],
        )
    return {"experiment_dir": experiment_dir, "cells": rows}


def _is_infeasible(outcome, result) -> bool:
    """True only when the algorithm proved/observed infeasibility (graph, capacity, pins)."""
    markers = ("no feasible node", "pinned node has no capacity", "could not place", "infeasible")
    if result is not None:
        if result.status == "infeasible":
            return True
        text = result.status.lower()
        if any(marker in text for marker in markers):
            return True
    if outcome is not None and outcome.error is not None:
        text = outcome.error.lower()
        return any(marker in text for marker in markers)
    return False


def _failure_state(outcome, result) -> str:
    """NA means infeasible; every other missing result (timeout, kill, no_solution, ...) is TO."""
    return "NA" if _is_infeasible(outcome, result) else "TO"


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
    ilp_time_limit_s: float | None = None,
    accept_approximate: bool = True,
    mgpa_timeout: float = 10.0,
    flat_output: bool = False,
) -> dict:
    if templates.graph.repeats != 1:
        raise NotImplementedError("GAP requires graph.repeats = 1")
    effective_ilp_time_limit_s = (
        templates.ilp_time_limit_s if ilp_time_limit_s is None else ilp_time_limit_s
    )
    if effective_ilp_time_limit_s <= 0.0:
        raise ValueError("ILP time limit must be positive")
    if mgpa_timeout <= 0.0:
        raise ValueError("MGPA timeout must be positive")
    c_values = sample_values(c_start, c_end, samples)
    n_values = sample_values(node_start, node_end, samples)
    experiment_dir = (
        output_dir / EXPERIMENT_DIR_NAMES["gap"]
        if flat_output
        else output_dir / run_name / EXPERIMENT_DIR_NAMES["gap"]
    )
    experiment_dir.mkdir(parents=True, exist_ok=True)

    topologies = {c: generate_topology(replace(templates.topology, stations=c), templates.specs) for c in c_values}
    ilp_values = [[None for _ in c_values] for _ in n_values]
    mgpa_values = [[None for _ in c_values] for _ in n_values]
    gap_values = [[None for _ in c_values] for _ in n_values]
    ilp_states = [["NA" for _ in c_values] for _ in n_values]
    mgpa_states = [["NA" for _ in c_values] for _ in n_values]
    gap_states = [["NA" for _ in c_values] for _ in n_values]
    rows: list[dict] = []
    csv_rows: list[dict] = []

    def append_na(stations: int, nodes: int, status: str, state: str = "NA") -> None:
        column_index = c_values.index(stations)
        row_index = n_values.index(nodes)
        ilp_states[row_index][column_index] = state
        mgpa_states[row_index][column_index] = state
        gap_states[row_index][column_index] = state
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
                "ilp_status": "NA",
                "mgpa_status": "NA",
            }
        )
        for algorithm in ("ILP", "MGPA"):
            csv_rows.append(
                {
                    "algorithm": algorithm,
                    "stations": stations,
                    "nodes": nodes,
                    "score": "NA",
                    "raw_score": "NA",
                    "time_ms": "NA",
                    "gap": "NA",
                    "status": state,
                    "gap_status": state,
                    "ilp_status": "NA",
                    "mgpa_status": "NA",
                }
            )

    ilp_timeout = max(30.0, effective_ilp_time_limit_s + 60.0)
    with tempfile.TemporaryDirectory() as temporary:
        root = Path(temporary)
        plans: list[dict] = []
        tasks: list[KernelTask] = []
        for column, stations in enumerate(c_values):
            instance = topologies[stations]
            for row, nodes in enumerate(n_values):
                try:
                    graph = generate_graph(
                        replace(templates.graph, nodes=nodes, seed=templates.graph.seed + nodes),
                        instance,
                        templates.specs,
                    )
                except Exception as exception:  # noqa: BLE001 - graph infeasible at this C is NA
                    append_na(stations, nodes, f"NA: graph: {exception}")
                    print(f"[gap] C={stations} N={nodes}: NA graph: {exception}", flush=True)
                    continue

                if not total_capacity_possible(instance, graph):
                    append_na(stations, nodes, "NA: total F/M capacity")
                    print(f"[gap] C={stations} N={nodes}: NA total F/M capacity", flush=True)
                    continue

                if debug:
                    base = experiment_dir / f"{stations}_{nodes}"
                    base.mkdir(parents=True, exist_ok=True)
                    _write_experiment_text(base, instance, graph)
                else:
                    base = root / f"{stations}_{nodes}"
                instance_dir = base / "instance"
                write_instance(
                    instance_dir,
                    instance,
                    graph,
                    templates.placement,
                    ilp_time_limit_s=effective_ilp_time_limit_s,
                    ilp_mip_gap=templates.ilp_mip_gap,
                )
                plan = {
                    "key": (stations, nodes),
                    "stations": stations,
                    "nodes": nodes,
                    "row": row,
                    "column": column,
                    "base": base,
                    "instance": instance,
                    "graph": graph,
                }
                plans.append(plan)
                tasks.append(
                    KernelTask(
                        key=plan["key"],
                        instance_dir=instance_dir,
                        output_dir=base / "ILP",
                        algorithm="ILP",
                        timeout=ilp_timeout,
                        time_limit=effective_ilp_time_limit_s,
                        mip_gap=templates.ilp_mip_gap,
                    )
                )
                tasks.append(
                    KernelTask(
                        key=plan["key"],
                        instance_dir=instance_dir,
                        output_dir=base / "MGPA",
                        algorithm="MGPA",
                        timeout=mgpa_timeout,
                    )
                )

        outcomes = run_tasks(tasks)
        for plan in plans:
            key = plan["key"]
            stations = plan["stations"]
            nodes = plan["nodes"]
            row = plan["row"]
            column = plan["column"]
            ilp_outcome = outcomes.get((key, "ILP"))
            mgpa_outcome = outcomes.get((key, "MGPA"))
            ilp = ilp_outcome.result if ilp_outcome is not None and ilp_outcome.error is None else None
            mgpa = mgpa_outcome.result if mgpa_outcome is not None and mgpa_outcome.error is None else None
            ilp_optimal = ilp is not None and ilp.status == "optimal" and bool(ilp.placement)
            ilp_approximate = (
                accept_approximate
                and ilp is not None
                and ilp.status == "time_limit"
                and bool(ilp.placement)
            )
            ilp_ok = ilp_optimal or ilp_approximate
            mgpa_ok = mgpa is not None and mgpa.status == "ok" and bool(mgpa.placement)
            ilp_state = (
                "ok"
                if ilp_optimal
                else "approx"
                if ilp_approximate
                else _failure_state(ilp_outcome, ilp)
            )
            mgpa_state = "ok" if mgpa_ok else _failure_state(mgpa_outcome, mgpa)
            if not ilp_ok and not mgpa_ok:
                status = "NA: "
                if ilp_outcome is not None and ilp_outcome.error:
                    status += f"ILP {ilp_outcome.error}; "
                elif ilp is not None:
                    status += f"ILP {ilp.status}; "
                if mgpa_outcome is not None and mgpa_outcome.error:
                    status += f"MGPA {mgpa_outcome.error}"
                elif mgpa is not None:
                    status += f"MGPA {mgpa.status}"
                cell_state = "TO" if "TO" in (ilp_state, mgpa_state) else "NA"
                append_na(stations, nodes, status.rstrip("; "), cell_state)
                print(f"[gap] C={stations} N={nodes}: {cell_state} {status}", flush=True)
                continue

            ilp_raw = (
                placement_score(plan["instance"], plan["graph"], ilp.placement, templates.placement.beta, templates.placement.hop_decay)
                if ilp_ok
                else None
            )
            mgpa_raw = (
                placement_score(plan["instance"], plan["graph"], mgpa.placement, templates.placement.beta, templates.placement.hop_decay)
                if mgpa_ok
                else None
            )
            ilp_score = (
                normalized_placement_score(plan["instance"], plan["graph"], ilp.placement, templates.placement.beta, templates.placement.hop_decay)
                if ilp_ok
                else None
            )
            mgpa_score = (
                normalized_placement_score(plan["instance"], plan["graph"], mgpa.placement, templates.placement.beta, templates.placement.hop_decay)
                if mgpa_ok
                else None
            )
            gap = None
            if ilp_score is not None and mgpa_score is not None:
                gap = (ilp_score - mgpa_score) / abs(ilp_score) if abs(ilp_score) > 1e-9 else ilp_score - mgpa_score
                gap_values[row][column] = gap
            if ilp_score is not None:
                ilp_values[row][column] = ilp_score
            if mgpa_score is not None:
                mgpa_values[row][column] = mgpa_score
            if debug:
                if ilp_ok:
                    _write_text(plan["base"] / "ILP" / "placement.txt", render_placement(plan["instance"], plan["graph"], ilp.placement))
                if mgpa_ok:
                    _write_text(plan["base"] / "MGPA" / "placement.txt", render_placement(plan["instance"], plan["graph"], mgpa.placement))

            if gap is None:
                cell_state = "TO" if "TO" in (ilp_state, mgpa_state) else "NA"
            elif ilp_approximate:
                cell_state = "approx"
            else:
                cell_state = "ok"
            ilp_states[row][column] = ilp_state
            mgpa_states[row][column] = mgpa_state
            gap_states[row][column] = cell_state
            ilp_raw_status = ilp.status if ilp is not None else ilp_state
            mgpa_raw_status = mgpa.status if mgpa is not None else mgpa_state
            rows.append(
                {
                    "stations": stations,
                    "nodes": nodes,
                    "ilp_score": "NA" if ilp_score is None else f"{ilp_score:.6f}",
                    "mgpa_score": "NA" if mgpa_score is None else f"{mgpa_score:.6f}",
                    "ilp_raw_score": "NA" if ilp_raw is None else f"{ilp_raw:.6f}",
                    "mgpa_raw_score": "NA" if mgpa_raw is None else f"{mgpa_raw:.6f}",
                    "gap": "NA" if gap is None else f"{gap:.6f}",
                    "ilp_ms": "NA" if not ilp_ok or ilp.time_ms is None else f"{ilp.time_ms:.6f}",
                    "mgpa_ms": "NA" if not mgpa_ok or mgpa.time_ms is None else f"{mgpa.time_ms:.6f}",
                    "status": cell_state,
                    "ilp_status": ilp_raw_status,
                    "mgpa_status": mgpa_raw_status,
                }
            )
            for algorithm, algorithm_state, score, raw, time_ms in (
                ("ILP", ilp_state, ilp_score, ilp_raw, ilp.time_ms if ilp_ok else None),
                ("MGPA", mgpa_state, mgpa_score, mgpa_raw, mgpa.time_ms if mgpa_ok else None),
            ):
                csv_rows.append(
                    {
                        "algorithm": algorithm,
                        "stations": stations,
                        "nodes": nodes,
                        "score": "NA" if score is None else f"{score:.6f}",
                        "raw_score": "NA" if raw is None else f"{raw:.6f}",
                        "time_ms": "NA" if time_ms is None else f"{time_ms:.6f}",
                        "gap": "NA" if gap is None else f"{gap:.6f}",
                        "status": algorithm_state,
                        "gap_status": cell_state,
                        "ilp_status": ilp_raw_status,
                        "mgpa_status": mgpa_raw_status,
                    }
                )
            print(
                f"[gap] C={stations} N={nodes}: status={cell_state} ILP_state={ilp_state} MGPA_state={mgpa_state} "
                f"ILP={'-' if ilp_score is None else f'{ilp_score:.4f}'} "
                f"MGPA={'-' if mgpa_score is None else f'{mgpa_score:.4f}'} "
                f"gap={'-' if gap is None else f'{gap:.4f}'}",
                flush=True,
            )

    _write_metrics(experiment_dir / "gap.csv", csv_rows)
    station_labels = [str(value) for value in c_values]
    node_labels = [str(value) for value in n_values]
    for name, matrix, states, title, colorbar_label in (
        ("ILP", ilp_values, ilp_states, "ILP", "score"),
        ("MGPA", mgpa_values, mgpa_states, "MGPA", "score"),
        ("gap", gap_values, gap_states, "GAP", "score"),
    ):
        minimum, maximum = _matrix_range(matrix)
        missing_labels = [
            ["TO" if state == "TO" else "NA" for state in state_row] for state_row in states
        ]
        annotations = (
            [["AS" if state == "approx" else None for state in state_row] for state_row in states]
            if name in ("ILP", "gap")
            else None
        )
        heatmap(
            experiment_dir / f"{name}.pdf",
            title,
            station_labels,
            node_labels,
            matrix,
            minimum,
            maximum,
            x_label="charging stations C",
            y_label="graph nodes N",
            colorbar_label=colorbar_label,
            missing_labels=missing_labels,
            annotations=annotations,
        )
    return {"experiment_dir": experiment_dir, "cells": rows}
