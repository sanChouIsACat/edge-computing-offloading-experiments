import sys
import unittest
from dataclasses import replace
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))

from nes_offline.config import load_templates
from nes_offline.graph import generate_graph, stable_first_fit
from nes_offline.topology import generate_topology


class GraphTest(unittest.TestCase):
    def setUp(self):
        root = Path(__file__).resolve().parents[2]
        self.templates = load_templates(
            root / "template" / "topology.yaml",
            root / "template" / "specs.yaml",
            root / "template" / "baseline_graph.yaml",
        )
        self.instance = generate_topology(replace(self.templates.topology, stations=4), self.templates.specs)

    def test_chain(self):
        config = replace(self.templates.graph, nodes=8, mode="chain", sources=1)
        graph = generate_graph(config, self.instance, self.templates.specs)
        self.assertEqual(len(graph.operators), 8)
        self.assertEqual(len(graph.edges), 7)
        self.assertEqual(graph.sources, [1])
        self.assertEqual(graph.sink, 8)
        self.assertTrue(stable_first_fit(self.instance, graph))

    def test_modes(self):
        for mode, nodes in (("star", 7), ("bus", 6), ("layered", 12)):
            config = replace(self.templates.graph, nodes=nodes, mode=mode, sources=1)
            graph = generate_graph(config, self.instance, self.templates.specs)
            self.assertEqual(len(graph.operators), nodes)
            self.assertTrue(stable_first_fit(self.instance, graph))
            for operator in graph.operators:
                if operator not in graph.sources and operator != graph.sink:
                    self.assertTrue(graph.producers_of(operator))
                if operator != graph.sink:
                    self.assertTrue(graph.consumers_of(operator))


if __name__ == "__main__":
    unittest.main()
