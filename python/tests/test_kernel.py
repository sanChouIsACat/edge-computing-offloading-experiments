import sys
import tempfile
import unittest
from dataclasses import replace
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))

from nes_offline.config import load_templates
from nes_offline.evaluate import check_placement, placement_score
from nes_offline.graph import generate_graph
from nes_offline.instance import write_instance
from nes_offline.kernel import KernelError, run_kernel
from nes_offline.topology import generate_topology

PROJECT_ROOT = Path(__file__).resolve().parents[2]
KERNEL = PROJECT_ROOT / "build" / "kernel"


class KernelIntegrationTest(unittest.TestCase):
    @unittest.skipUnless(KERNEL.exists(), "C++ kernel not built")
    def test_all_algorithms(self):
        templates = load_templates(
            PROJECT_ROOT / "template" / "topology.yaml",
            PROJECT_ROOT / "template" / "specs.yaml",
            PROJECT_ROOT / "template" / "baseline_graph.yaml",
        )
        instance = generate_topology(replace(templates.topology, stations=2, cars_per_station=1), templates.specs)
        graph = generate_graph(replace(templates.graph, nodes=6, sources=1, mode="chain"), instance, templates.specs)
        with tempfile.TemporaryDirectory() as temporary:
            root = Path(temporary)
            instance_dir = root / "instance"
            write_instance(instance_dir, instance, graph, templates.placement, ilp_time_limit_s=10.0)
            for algorithm in ["MGPA", "ILP", "RTR-W", "MST-Greedy", "SOO", "NEMO-GEN", "CESP"]:
                output_dir = root / algorithm
                try:
                    result = run_kernel(instance_dir, output_dir, algorithm, kernel_bin=KERNEL)
                except KernelError as error:
                    self.fail(f"{algorithm} failed: {error}")
                self.assertIn(result.status, {"ok", "optimal"})
                self.assertEqual(len(result.placement), len(graph.operators))
                self.assertIsNone(check_placement(instance, graph, result.placement))
                python_score = placement_score(
                    instance, graph, result.placement, templates.placement.beta, templates.placement.hop_decay
                )
                self.assertIsNotNone(result.score)
                self.assertAlmostEqual(result.score, python_score, places=5)
                self.assertIsNotNone(result.normalized_score)
                self.assertGreaterEqual(result.normalized_score, 0.0)
                self.assertLessEqual(result.normalized_score, 1.0)


if __name__ == "__main__":
    unittest.main()
