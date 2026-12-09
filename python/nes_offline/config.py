"""YAML template loading. The C++ kernel no longer parses YAML; this is Python-only orchestration."""

from __future__ import annotations

from dataclasses import dataclass, field
from pathlib import Path

import yaml

from .model import Demand


@dataclass(frozen=True)
class NodeSpecTemplate:
    id: str
    compute: int
    memory: int


@dataclass(frozen=True)
class OperatorSpecTemplate:
    id: str
    demand: Demand


@dataclass
class SpecSheet:
    cloud_specs: list[NodeSpecTemplate]
    edge_specs: list[NodeSpecTemplate]
    charger_specs: list[NodeSpecTemplate]
    car_specs: list[NodeSpecTemplate]
    cloud_alpha: float = 1.0
    edge_alpha: float = 1.0
    charger_alpha: float = 1.0
    car_alpha: float = 0.1
    operator_specs: list[OperatorSpecTemplate] = field(default_factory=list)


@dataclass
class TopologyConfig:
    cloud_nodes: int = 2
    stations: int = 8
    cars_per_station: int = 2
    stations_per_edge: int = 2
    sink_cloud: int = 1
    seed: int = 1
    edge_connects_station_cars: bool = False


@dataclass
class GraphConfig:
    nodes: int = 10
    mode: str = "layered"
    sources: int = 1
    sink_cloud: int = 1
    seed: int = 1
    max_fanout: int = 2
    require_feasible: bool = True
    max_attempts: int = 64
    repeats: int = 1


@dataclass
class PlacementConfig:
    beta: float = 0.5
    hop_decay: float = 0.5
    alpha_bar: float = 1.0
    bid_step: float = 0.1


@dataclass
class Templates:
    topology: TopologyConfig
    specs: SpecSheet
    graph: GraphConfig
    placement: PlacementConfig
    ilp_time_limit_s: float = 30.0
    ilp_mip_gap: float = 0.0


def _read_node_spec(node: dict, fallback_id: str) -> NodeSpecTemplate:
    if "cpu" in node:
        compute = int(node["cpu"])
    elif "compute" in node:
        compute = int(node["compute"])
    else:
        raise ValueError(f"node spec {fallback_id} has no cpu/compute")
    if "memory_gb" in node:
        memory = int(node["memory_gb"])
    elif "memory" in node:
        memory = int(node["memory"])
    else:
        raise ValueError(f"node spec {fallback_id} has no memory_gb/memory")
    return NodeSpecTemplate(str(node.get("id", fallback_id)), compute, memory)


def _read_specs(root: dict, key: str, fallback: str) -> list[NodeSpecTemplate]:
    if key not in root:
        raise ValueError(f"specs.yaml has no {key}")
    value = root[key]
    if isinstance(value, list):
        return [_read_node_spec(item, f"{fallback}_{index + 1}") for index, item in enumerate(value)]
    return [_read_node_spec(value, fallback)]


def load_spec_sheet(root: dict) -> SpecSheet:
    specs = SpecSheet(
        cloud_specs=_read_specs(root, "cloud_spec", "cloud"),
        edge_specs=_read_specs(root, "edge_spec", "edge"),
        charger_specs=_read_specs(root, "charger_specs", "charger"),
        car_specs=_read_specs(root, "car_specs", "car"),
    )
    alpha = root.get("alpha", {})
    specs.cloud_alpha = float(alpha.get("cloud", 1.0))
    specs.edge_alpha = float(alpha.get("edge", 1.0))
    specs.charger_alpha = float(alpha.get("charger", 1.0))
    specs.car_alpha = float(alpha.get("car", 0.1))
    for index, entry in enumerate(root.get("operator_specs", [])):
        spec_id = str(entry.get("id", f"op_{index + 1}"))
        if "compute" in entry:
            compute = int(entry["compute"])
        elif "cpu" in entry:
            compute = int(entry["cpu"])
        else:
            raise ValueError(f"operator spec {spec_id} has no compute")
        if "memory_gb" in entry:
            memory = int(entry["memory_gb"])
        elif "memory" in entry:
            memory = int(entry["memory"])
        else:
            raise ValueError(f"operator spec {spec_id} has no memory_gb")
        specs.operator_specs.append(OperatorSpecTemplate(spec_id, Demand(compute, memory)))
    if not specs.operator_specs:
        # Fallback to the original specs.yaml single operator_demand entry.
        entry = root.get("operator_demand", {})
        compute = int(entry.get("compute", entry.get("cpu", 1)))
        memory_bytes = int(entry.get("memory_bytes", entry.get("memory", 0)))
        memory = (memory_bytes + (1 << 30) - 1) // (1 << 30) if memory_bytes > 0 else 0
        specs.operator_specs.append(OperatorSpecTemplate("operator", Demand(compute, memory)))
    return specs


def _topology_value(root: dict, primary: str, fallback: str) -> int:
    if primary in root:
        return int(root[primary])
    if fallback in root:
        return int(root[fallback])
    raise ValueError(f"topology.yaml is missing {primary} (or legacy {fallback})")


def load_topology_config(root: dict) -> TopologyConfig:
    return TopologyConfig(
        cloud_nodes=_topology_value(root, "A", "cloud_nodes"),
        stations=_topology_value(root, "C", "stations"),
        cars_per_station=_topology_value(root, "D", "cars_per_station"),
        stations_per_edge=_topology_value(root, "E", "stations_per_edge"),
        sink_cloud=int(root.get("sink_cloud", 1)),
        seed=int(root.get("seed", 1)),
        edge_connects_station_cars=bool(root.get("edge_connects_station_cars", False)),
    )


def load_graph_config(root: dict) -> GraphConfig:
    return GraphConfig(
        nodes=int(root["nodes"]),
        mode=str(root["mode"]).lower(),
        # The experiment YAML only carries nodes/mode; the rest are kernel-side defaults.
        sources=int(root.get("sources", 1)),
        sink_cloud=int(root.get("sink_cloud", 0)),
        seed=int(root.get("seed", 1)),
        max_fanout=int(root.get("max_fanout", 2)),
        require_feasible=bool(root.get("require_feasible", True)),
        max_attempts=int(root.get("max_attempts", 64)),
        repeats=int(root.get("repeats", 1)),
    )


def load_placement_config(root: dict) -> PlacementConfig:
    node = root.get("placement", {})
    config = PlacementConfig(
        beta=float(node.get("beta", 0.5)),
        hop_decay=float(node.get("hop_decay", 0.5)),
        alpha_bar=float(node.get("alpha_bar", 1.0)),
        bid_step=float(node.get("bid_step", 0.1)),
    )
    if not 0.0 <= config.beta <= 1.0:
        raise ValueError("placement.beta must be in [0,1]")
    if not 0.0 < config.hop_decay <= 1.0:
        raise ValueError("placement.hop_decay must be in (0,1]")
    if config.alpha_bar < 0.0 or config.bid_step <= 0.0:
        raise ValueError("bad payment grid")
    return config


def load_templates(topology_path: Path, specs_path: Path, graph_path: Path) -> Templates:
    topology_root = yaml.safe_load(topology_path.read_text(encoding="utf-8"))
    specs_root = yaml.safe_load(specs_path.read_text(encoding="utf-8"))
    graph_root = yaml.safe_load(graph_path.read_text(encoding="utf-8"))
    topology = load_topology_config(topology_root)
    specs = load_spec_sheet(specs_root)
    graph = load_graph_config(graph_root)
    if "sink_cloud" not in graph_root:
        graph.sink_cloud = topology.sink_cloud
    placement = load_placement_config(specs_root)
    if topology.sink_cloud != graph.sink_cloud:
        raise ValueError("topology.sink_cloud and graph.sink_cloud must match")
    if graph.sources > topology.stations:
        raise ValueError("graph.sources must not exceed topology.stations")
    return Templates(
        topology=topology,
        specs=specs,
        graph=graph,
        placement=placement,
        ilp_time_limit_s=float(graph_root.get("ilp_time_limit_s", 30.0)),
        ilp_mip_gap=float(graph_root.get("ilp_mip_gap", 0.0)),
    )
