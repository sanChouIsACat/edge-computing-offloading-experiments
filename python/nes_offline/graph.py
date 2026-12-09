"""Execution-graph generation and stable-only feasibility (Python orchestration)."""

from __future__ import annotations

import math
import random

from .config import GraphConfig, SpecSheet
from .model import Demand, Graph, TopologyInstance


def pins_for(graph: Graph, layout) -> dict[int, int]:
    pins: dict[int, int] = {}
    for index, source in enumerate(graph.sources, start=1):
        pins[source] = layout.charger_id(index)
    pins[graph.sink] = layout.cloud_id(graph.sink_cloud)
    return pins


def stable_first_fit(instance: TopologyInstance, graph: Graph) -> bool:
    remaining: dict[int, list[int]] = {}
    for node in instance.topology.nodes:
        remaining[node.id] = [node.compute, node.memory]
    pins = pins_for(graph, instance.layout)
    pending: list[int] = []
    for operator, demand in graph.operators.items():
        if operator in pins:
            host = pins[operator]
            if host not in remaining:
                return False
            capacity = remaining[host]
            if capacity[0] < demand.compute or capacity[1] < demand.memory:
                return False
            capacity[0] -= demand.compute
            capacity[1] -= demand.memory
        else:
            pending.append(operator)
    pending.sort(key=lambda op: (-graph.operators[op].compute, -graph.operators[op].memory, op))
    stable = [node for node in instance.topology.nodes if node.kind == "STABLE"]
    for operator in pending:
        demand = graph.operators[operator]
        placed = False
        for node in stable:
            capacity = remaining[node.id]
            if capacity[0] >= demand.compute and capacity[1] >= demand.memory:
                capacity[0] -= demand.compute
                capacity[1] -= demand.memory
                placed = True
                break
        if not placed:
            return False
    return True


def _sample_demand(specs: SpecSheet, rng: random.Random) -> Demand:
    template = specs.operator_specs[rng.randrange(len(specs.operator_specs))]
    return template.demand


def _attempt_once(
    config: GraphConfig, instance: TopologyInstance, specs: SpecSheet, seed: int
) -> Graph:
    rng = random.Random(seed)
    source_count = config.sources
    sink = config.nodes
    sources = list(range(1, source_count + 1))
    body = list(range(source_count + 1, config.nodes))

    operators: dict[int, Demand] = {}
    for operator in sources:
        operators[operator] = _sample_demand(specs, rng)
    for operator in body:
        operators[operator] = _sample_demand(specs, rng)
    operators[sink] = _sample_demand(specs, rng)

    edges: set[tuple[int, int]] = set()

    if config.mode == "chain":
        for source in sources:
            edges.add((source, body[0]))
        for lhs, rhs in zip(body, body[1:]):
            edges.add((lhs, rhs))
        edges.add((body[-1], sink))
    elif config.mode == "star":
        centre = body[0]
        for source in sources:
            edges.add((source, centre))
        for leaf in body[1:]:
            edges.add((centre, leaf))
            edges.add((leaf, sink))
        edges.add((centre, sink))
    elif config.mode == "bus":
        for lhs, rhs in zip(body, body[1:]):
            edges.add((lhs, rhs))
        edges.add((body[-1], sink))
        for index, source in enumerate(sources):
            tap = (index * len(body)) // len(sources)
            edges.add((source, body[min(tap, len(body) - 1)]))
    elif config.mode == "layered":
        body_count = len(body)
        requested_levels = int(math.ceil(math.sqrt(body_count + len(sources) + 1)))
        level_count = max(1, min(body_count, requested_levels))
        levels: list[list[int]] = [[] for _ in range(level_count)]
        for index, operator in enumerate(body):
            level = min(level_count - 1, (index * level_count) // max(1, body_count))
            levels[level].append(operator)
        for index, source in enumerate(sources):
            edges.add((source, levels[0][index % len(levels[0])]))
        for index, operator in enumerate(levels[0]):
            edges.add((sources[index % len(sources)], operator))
        fanout_limit = max(1, config.max_fanout)
        for level in range(level_count - 1):
            for child in levels[level + 1]:
                parent = levels[level][rng.randrange(len(levels[level]))]
                edges.add((parent, child))
            for parent in levels[level]:
                fanout = 1 + rng.randrange(fanout_limit)
                for _ in range(fanout):
                    child = levels[level + 1][rng.randrange(len(levels[level + 1]))]
                    edges.add((parent, child))
        for last in levels[-1]:
            edges.add((last, sink))
    else:
        raise ValueError(f"unknown graph mode: {config.mode}")

    ordered_edges = sorted(edges)
    return Graph(operators, ordered_edges, sources, sink, config.sink_cloud)


def generate_graph(config: GraphConfig, instance: TopologyInstance, specs: SpecSheet) -> Graph:
    if config.sources <= 0:
        raise ValueError("graph.sources must be positive")
    if config.nodes < config.sources + 2:
        raise ValueError("graph.nodes must be at least sources + 2")
    if config.sources > instance.layout.charger_count:
        raise ValueError("graph.sources exceeds charging stations")
    if not 1 <= config.sink_cloud <= instance.layout.cloud_count:
        raise ValueError("graph.sink_cloud is out of range")
    attempts = max(1, config.max_attempts)
    last_reason = ""
    for attempt in range(attempts):
        # splitmix-like mixing; Python's hash is not stable for this purpose.
        seed = (config.seed + (attempt + 1) * 0x9E3779B97F4A7C15) & 0xFFFFFFFFFFFFFFFF
        seed = (seed ^ (seed >> 30)) * 0xBF58476D1CE4E5B9 & 0xFFFFFFFFFFFFFFFF
        seed = (seed ^ (seed >> 27)) * 0x94D049BB133111EB & 0xFFFFFFFFFFFFFFFF
        seed ^= seed >> 31
        graph = _attempt_once(config, instance, specs, seed)
        if not config.require_feasible or stable_first_fit(instance, graph):
            return graph
        last_reason = f"attempt {attempt + 1} did not fit"
    raise RuntimeError(
        f"could not generate a feasible graph with nodes={config.nodes}, sources={config.sources}: {last_reason}"
    )
