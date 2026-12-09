"""Python-side W evaluation and legality checks. The C++ kernel computes the same values for cross-checking."""

from __future__ import annotations

import math

from .graph import pins_for
from .model import Graph, Topology, TopologyInstance


def locality_weight(topology: Topology, frm: int, to: int, hop_decay: float) -> float:
    if frm == to:
        return 1.0
    distance = topology.hop_distance(frm, to)
    if distance is None:
        return 0.0
    return math.pow(hop_decay, float(distance))


def operator_score(
    topology: Topology,
    graph: Graph,
    placement: dict[int, int],
    operator: int,
    node: int,
    node_cost: float,
    beta: float,
    hop_decay: float,
) -> float:
    consumers_per_node: dict[int, int] = {}
    for consumer in graph.consumers_of(operator):
        host = placement[consumer]
        consumers_per_node[host] = consumers_per_node.get(host, 0) + 1
    locality = 0.0
    for target, count in consumers_per_node.items():
        locality += locality_weight(topology, node, target, hop_decay) / float(count + 1)
    demand = graph.operators[operator]
    locality_max = locality_upper_bound(graph)
    maximum_cost = max((spec.cost for spec in topology.nodes), default=0.0)
    cost_max = sum(demand.compute for demand in graph.operators.values()) * maximum_cost
    locality_term = beta * locality / locality_max if locality_max > 0.0 else 0.0
    cost_term = (
        (1.0 - beta) * float(demand.compute) * node_cost / cost_max if cost_max > 0.0 else 0.0
    )
    return locality_term - cost_term


def placement_score(
    instance: TopologyInstance, graph: Graph, placement: dict[int, int], beta: float, hop_decay: float
) -> float:
    total = 0.0
    for operator in sorted(graph.operators):
        node = placement[operator]
        total += operator_score(
            instance.topology, graph, placement, operator, node, instance.topology.node(node).cost, beta, hop_decay
        )
    return total


def cost_upper_bound(graph: Graph, instance: TopologyInstance) -> float:
    if not instance.topology.nodes:
        return 0.0
    maximum_cost = max(node.cost for node in instance.topology.nodes)
    return sum(demand.compute for demand in graph.operators.values()) * maximum_cost


def locality_upper_bound(graph: Graph) -> float:
    return float(len(graph.edges))


def normalized_placement_score(
    instance: TopologyInstance, graph: Graph, placement: dict[int, int], beta: float, hop_decay: float
) -> float:
    # W is normalized to [-(1-beta), beta]; the affine normalization is W + (1-beta).
    score = placement_score(instance, graph, placement, beta, hop_decay)
    return max(0.0, min(1.0, score + (1.0 - beta)))


def total_capacity_possible(instance: TopologyInstance, graph: Graph) -> bool:
    """Necessary condition for any placement: total demand must fit total node capacity."""
    demand_compute = sum(demand.compute for demand in graph.operators.values())
    demand_memory = sum(demand.memory for demand in graph.operators.values())
    capacity_compute = sum(node.compute for node in instance.topology.nodes)
    capacity_memory = sum(node.memory for node in instance.topology.nodes)
    return demand_compute <= capacity_compute and demand_memory <= capacity_memory


def average_hops(instance: TopologyInstance, graph: Graph, placement: dict[int, int]) -> float:
    if not graph.edges:
        return 0.0
    total = 0.0
    for producer, consumer in graph.edges:
        frm = placement[producer]
        to = placement[consumer]
        if frm == to:
            continue
        distance = instance.topology.hop_distance(frm, to)
        if distance is None:
            raise ValueError("placement makes an edge unreachable")
        total += float(distance)
    return total / float(len(graph.edges))


def check_placement(instance: TopologyInstance, graph: Graph, placement: dict[int, int]) -> str | None:
    """Returns None when legal, otherwise a human-readable reason."""
    if set(placement) != set(graph.operators):
        return "placement does not cover every operator"
    pins = pins_for(graph, instance.layout)
    used: dict[int, list[int]] = {}
    for operator in graph.operator_ids():
        node = placement[operator]
        if not instance.topology.contains(node):
            return f"operator {operator} uses an unknown node"
        if operator in pins and pins[operator] != node:
            return f"operator {operator} was moved away from its pin"
        demand = graph.operators[operator]
        capacity = used.setdefault(node, [0, 0])
        capacity[0] += demand.compute
        capacity[1] += demand.memory
        for consumer in graph.consumers_of(operator):
            consumer_node = placement[consumer]
            if node != consumer_node and instance.topology.hop_distance(node, consumer_node) is None:
                return "operator edge is unreachable"
    for node, capacity in used.items():
        spec = instance.topology.node(node)
        if capacity[0] > spec.compute or capacity[1] > spec.memory:
            return f"node {node} exceeds its capacity"
    return None
