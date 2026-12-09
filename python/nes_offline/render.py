"""Text visualisations matching the format in 离线实验详细安排.md."""

from __future__ import annotations

from .model import Graph, TopologyInstance


def render_topology(instance: TopologyInstance) -> str:
    lines = []
    for node in instance.topology.nodes:
        lines.append(
            f"{node.name}[内存：{node.memory}G，CPU核心数量：{node.compute}，运营成本：{node.cost}元/秒]"
        )
    for link in instance.topology.links:
        lines.append(f"{instance.topology.node(link.frm).name} -> {instance.topology.node(link.to).name}")
    return "\n".join(lines) + "\n"


def render_graph(graph: Graph) -> str:
    lines = []
    for operator in graph.operator_ids():
        demand = graph.operators[operator]
        lines.append(f"node_{operator}{{需求内存：{demand.memory}G，需求核心：{demand.compute}}}")
    for producer, consumer in graph.edges:
        lines.append(f"node_{producer} -> node_{consumer}")
    return "\n".join(lines) + "\n"


def render_placement(instance: TopologyInstance, graph: Graph, placement: dict[int, int]) -> str:
    lines = []
    for operator in graph.operator_ids():
        lines.append(f"node_{operator} -> {instance.topology.node(placement[operator]).name}")
    return "\n".join(lines) + "\n"
