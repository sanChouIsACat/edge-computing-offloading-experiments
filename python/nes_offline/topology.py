"""Physical topology generation (Python orchestration; the C++ kernel only consumes the instance)."""

from __future__ import annotations

import random

from .config import NodeSpecTemplate, SpecSheet, TopologyConfig
from .model import Link, NodeSpec, Topology, TopologyInstance, make_layout


def _pick(templates: list[NodeSpecTemplate], rng: random.Random) -> NodeSpecTemplate:
    return templates[rng.randrange(len(templates))]


def generate_topology(config: TopologyConfig, specs: SpecSheet) -> TopologyInstance:
    if config.cloud_nodes <= 0 or config.stations <= 0 or config.stations_per_edge <= 0:
        raise ValueError("topology needs positive cloud_nodes/stations/stations_per_edge")
    if not 1 <= config.sink_cloud <= config.cloud_nodes:
        raise ValueError("sink_cloud is out of range")

    layout = make_layout(config)
    rng = random.Random(config.seed)
    nodes: list[NodeSpec] = []
    for index in range(1, layout.cloud_count + 1):
        template = _pick(specs.cloud_specs, rng)
        nodes.append(NodeSpec(layout.cloud_id(index), f"cloud_{index}", "STABLE", template.compute, template.memory, specs.cloud_alpha))
    for index in range(1, layout.edge_count + 1):
        template = _pick(specs.edge_specs, rng)
        nodes.append(NodeSpec(layout.edge_id(index), f"edge_{index}", "STABLE", template.compute, template.memory, specs.edge_alpha))
    for station in range(1, layout.charger_count + 1):
        template = _pick(specs.charger_specs, rng)
        nodes.append(NodeSpec(layout.charger_id(station), f"charger_{station}", "STABLE", template.compute, template.memory, specs.charger_alpha))
        for car in range(1, layout.cars_per_station + 1):
            template = _pick(specs.car_specs, rng)
            nodes.append(
                NodeSpec(
                    layout.car_id(station, car),
                    f"car_{station}_{car}",
                    "TEMPORARY",
                    template.compute,
                    template.memory,
                    specs.car_alpha,
                )
            )

    links: list[Link] = []

    def add_undirected(lhs: int, rhs: int) -> None:
        links.append(Link(lhs, rhs))
        links.append(Link(rhs, lhs))

    for lhs in range(1, layout.cloud_count + 1):
        for rhs in range(lhs + 1, layout.cloud_count + 1):
            add_undirected(layout.cloud_id(lhs), layout.cloud_id(rhs))
    for cloud in range(1, layout.cloud_count + 1):
        for edge in range(1, layout.edge_count + 1):
            add_undirected(layout.cloud_id(cloud), layout.edge_id(edge))
    for station in range(1, layout.charger_count + 1):
        edge = layout.edge_of_station(station)
        add_undirected(layout.edge_id(edge), layout.charger_id(station))
        for car in range(1, layout.cars_per_station + 1):
            add_undirected(layout.charger_id(station), layout.car_id(station, car))
            if config.edge_connects_station_cars:
                add_undirected(layout.edge_id(edge), layout.car_id(station, car))
        for lhs in range(1, layout.cars_per_station + 1):
            for rhs in range(lhs + 1, layout.cars_per_station + 1):
                add_undirected(layout.car_id(station, lhs), layout.car_id(station, rhs))

    return TopologyInstance(Topology(nodes, links), layout)
