import sys
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))

from nes_offline.config import load_templates
from nes_offline.topology import generate_topology


class TopologyTest(unittest.TestCase):
    def setUp(self):
        root = Path(__file__).resolve().parents[2]
        self.templates = load_templates(
            root / "template" / "topology.yaml",
            root / "template" / "specs.yaml",
            root / "template" / "baseline_graph.yaml",
        )

    def test_counts_and_connectivity(self):
        config = self.templates.topology
        config.stations = 4
        config.cars_per_station = 2
        config.stations_per_edge = 2
        instance = generate_topology(config, self.templates.specs)
        self.assertEqual(len(instance.topology.nodes), 16)
        self.assertEqual(len(instance.topology.links), 42)
        self.assertEqual(instance.layout.edge_count, 2)
        self.assertEqual(instance.topology.hop_distance(instance.layout.edge_id(1), instance.layout.edge_id(2)), 2)
        self.assertEqual(instance.topology.hop_distance(instance.layout.charger_id(1), instance.layout.car_id(1, 1)), 1)
        for source in instance.topology.ids():
            for target in instance.topology.ids():
                self.assertIsNotNone(instance.topology.hop_distance(source, target))

    def test_deterministic(self):
        config = self.templates.topology
        config.stations = 3
        first = generate_topology(config, self.templates.specs)
        second = generate_topology(config, self.templates.specs)
        self.assertEqual([node.compute for node in first.topology.nodes], [node.compute for node in second.topology.nodes])


if __name__ == "__main__":
    unittest.main()
