"""Core instance model shared by the Python orchestration."""

from __future__ import annotations

from dataclasses import dataclass, field
from collections import deque


@dataclass(frozen=True)
class NodeSpec:
    id: int
    name: str
    kind: str  # "STABLE" | "TEMPORARY"
    compute: int
    memory: int
    cost: float


@dataclass(frozen=True)
class Link:
    frm: int
    to: int


@dataclass
class Topology:
    nodes: list[NodeSpec]
    links: list[Link]

    def __post_init__(self) -> None:
        self._by_id = {node.id: node for node in self.nodes}
        self._out: dict[int, list[int]] = {node.id: [] for node in self.nodes}
        for link in self.links:
            self._out.setdefault(link.frm, []).append(link.to)
        for targets in self._out.values():
            targets.sort()
        self._dist: dict[int, dict[int, int]] = {}

    def node(self, node_id: int) -> NodeSpec:
        return self._by_id[node_id]

    def contains(self, node_id: int) -> bool:
        return node_id in self._by_id

    def ids(self) -> list[int]:
        return [node.id for node in self.nodes]

    def distances(self, source: int) -> dict[int, int]:
        if source not in self._dist:
            dist = {source: 0}
            queue = deque([source])
            while queue:
                current = queue.popleft()
                for target in self._out.get(current, []):
                    if target not in dist:
                        dist[target] = dist[current] + 1
                        queue.append(target)
            self._dist[source] = dist
        return self._dist[source]

    def hop_distance(self, frm: int, to: int) -> int | None:
        if frm == to:
            return 0
        return self.distances(frm).get(to)


@dataclass(frozen=True)
class TopologyLayout:
    cloud_count: int
    edge_count: int
    charger_count: int
    cars_per_station: int
    stations_per_edge: int
    cloud_base: int = 1
    edge_base: int = 1
    charger_base: int = 1
    car_base: int = 1
    sink_cloud: int = 1
    edge_connects_station_cars: bool = False

    def cloud_id(self, index: int) -> int:
        if not 1 <= index <= self.cloud_count:
            raise ValueError("cloud index out of range")
        return self.cloud_base + index - 1

    def edge_id(self, index: int) -> int:
        if not 1 <= index <= self.edge_count:
            raise ValueError("edge index out of range")
        return self.edge_base + index - 1

    def charger_id(self, index: int) -> int:
        if not 1 <= index <= self.charger_count:
            raise ValueError("charger index out of range")
        return self.charger_base + index - 1

    def car_id(self, station: int, car: int) -> int:
        if not 1 <= station <= self.charger_count or not 1 <= car <= self.cars_per_station:
            raise ValueError("car index out of range")
        return self.car_base + (station - 1) * self.cars_per_station + (car - 1)

    def edge_of_station(self, station: int) -> int:
        return (station - 1) // self.stations_per_edge + 1

    def node_count(self) -> int:
        return self.cloud_count + self.edge_count + self.charger_count + self.charger_count * self.cars_per_station


@dataclass
class TopologyInstance:
    topology: Topology
    layout: TopologyLayout


@dataclass(frozen=True)
class Demand:
    compute: int
    memory: int


@dataclass
class Graph:
    operators: dict[int, Demand]
    edges: list[tuple[int, int]]
    sources: list[int]
    sink: int
    sink_cloud: int

    def __post_init__(self) -> None:
        self._consumers: dict[int, list[int]] = {operator: [] for operator in self.operators}
        self._producers: dict[int, list[int]] = {operator: [] for operator in self.operators}
        for producer, consumer in self.edges:
            self._consumers[producer].append(consumer)
            self._producers[consumer].append(producer)
        for values in (self._consumers, self._producers):
            for targets in values.values():
                targets.sort()

    def consumers_of(self, operator: int) -> list[int]:
        return self._consumers.get(operator, [])

    def producers_of(self, operator: int) -> list[int]:
        return self._producers.get(operator, [])

    def operator_ids(self) -> list[int]:
        return sorted(self.operators)


def make_layout(config) -> TopologyLayout:
    edge_count = (config.stations + config.stations_per_edge - 1) // config.stations_per_edge
    cloud_base = 1
    edge_base = cloud_base + config.cloud_nodes
    charger_base = edge_base + edge_count
    car_base = charger_base + config.stations
    return TopologyLayout(
        cloud_count=config.cloud_nodes,
        edge_count=edge_count,
        charger_count=config.stations,
        cars_per_station=config.cars_per_station,
        stations_per_edge=config.stations_per_edge,
        cloud_base=cloud_base,
        edge_base=edge_base,
        charger_base=charger_base,
        car_base=car_base,
        sink_cloud=config.sink_cloud,
        edge_connects_station_cars=config.edge_connects_station_cars,
    )
