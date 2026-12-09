import sys
import unittest
from dataclasses import replace
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))

from nes_offline.config import load_templates
from nes_offline.evaluate import average_hops, check_placement, placement_score
from nes_offline.graph import generate_graph
from nes_offline.topology import generate_topology


class EvaluateTest(unittest.TestCase):
    def test_chain_score(self):
        root = Path(__file__).resolve().parents[2]
        templates = load_templates(
            root / "template" / "topology.yaml",
            root / "template" / "specs.yaml",
            root / "template" / "baseline_graph.yaml",
        )
        instance = generate_topology(replace(templates.topology, stations=3), templates.specs)
        graph = generate_graph(replace(templates.graph, nodes=4, mode="chain", sources=1), instance, templates.specs)
        placement = {1: instance.layout.charger_id(1), 2: instance.layout.cloud_id(1), 3: instance.layout.cloud_id(1), 4: instance.layout.cloud_id(1)}
        self.assertIsNone(check_placement(instance, graph, placement))
        score = placement_score(instance, graph, placement, templates.placement.beta, templates.placement.hop_decay)
        self.assertIsInstance(score, float)
        self.assertGreaterEqual(average_hops(instance, graph, placement), 0.0)


if __name__ == "__main__":
    unittest.main()
