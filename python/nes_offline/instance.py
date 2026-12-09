"""Write the shared kernel instance (CSV + params). This is the only interface between Python and C++."""

from __future__ import annotations

import csv
from pathlib import Path

from .config import PlacementConfig
from .graph import pins_for
from .model import Graph, TopologyInstance


def write_instance(
    directory: Path,
    instance: TopologyInstance,
    graph: Graph,
    placement: PlacementConfig,
    ilp_time_limit_s: float | None = None,
    ilp_mip_gap: float | None = None,
) -> Path:
    directory.mkdir(parents=True, exist_ok=True)
    topology = instance.topology

    with (directory / "nodes.csv").open("w", newline="", encoding="utf-8") as file:
        writer = csv.writer(file)
        writer.writerow(["id", "name", "kind", "compute", "memory", "cost"])
        for node in topology.nodes:
            writer.writerow([node.id, node.name, node.kind, node.compute, node.memory, node.cost])

    with (directory / "links.csv").open("w", newline="", encoding="utf-8") as file:
        writer = csv.writer(file)
        writer.writerow(["from", "to"])
        for link in topology.links:
            writer.writerow([link.frm, link.to])

    with (directory / "operators.csv").open("w", newline="", encoding="utf-8") as file:
        writer = csv.writer(file)
        writer.writerow(["id", "compute", "memory"])
        for operator in graph.operator_ids():
            demand = graph.operators[operator]
            writer.writerow([operator, demand.compute, demand.memory])

    with (directory / "edges.csv").open("w", newline="", encoding="utf-8") as file:
        writer = csv.writer(file)
        writer.writerow(["producer", "consumer"])
        for producer, consumer in graph.edges:
            writer.writerow([producer, consumer])

    with (directory / "pins.csv").open("w", newline="", encoding="utf-8") as file:
        writer = csv.writer(file)
        writer.writerow(["operator", "node"])
        for operator, node in sorted(pins_for(graph, instance.layout).items()):
            writer.writerow([operator, node])

    lines = [
        f"beta={placement.beta}",
        f"hop_decay={placement.hop_decay}",
        f"alpha_bar={placement.alpha_bar}",
        f"bid_step={placement.bid_step}",
    ]
    if ilp_time_limit_s is not None:
        lines.append(f"ilp_time_limit_s={ilp_time_limit_s}")
    if ilp_mip_gap is not None:
        lines.append(f"ilp_mip_gap={ilp_mip_gap}")
    (directory / "params.txt").write_text("\n".join(lines) + "\n", encoding="utf-8")
    return directory
