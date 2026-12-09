import sys
import tempfile
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))

from nes_offline.config import load_templates
from nes_offline.experiments import run_gap, run_latency

PROJECT_ROOT = Path(__file__).resolve().parents[2]
KERNEL = PROJECT_ROOT / "build" / "kernel"


@unittest.skipUnless(KERNEL.exists(), "C++ kernel not built")
class ExperimentTest(unittest.TestCase):
    def test_latency(self):
        templates = load_templates(
            PROJECT_ROOT / "template" / "topology.yaml",
            PROJECT_ROOT / "template" / "specs.yaml",
            PROJECT_ROOT / "template" / "latency_graph.yaml",
        )
        with tempfile.TemporaryDirectory() as temporary:
            result = run_latency(
                templates,
                "latency-test",
                2,
                2,
                4,
                4,
                1,
                True,
                Path(temporary),
                kernel_bin=KERNEL,
                algorithms=["mgpa", "b1"],
            )
            experiment = result["experiment_dir"]
            self.assertTrue((experiment / "times.csv").exists())
            self.assertTrue((experiment / "mgpa.svg").exists())
            self.assertTrue((experiment / "b1.svg").exists())
            self.assertTrue((experiment / "stations_2_nodes_4" / "topology.txt").exists())
            self.assertTrue((experiment / "stations_2_nodes_4" / "mgpa" / "placement.txt").exists())
            self.assertTrue(all(row["status"] == "ok" for row in result["cells"]))

    def test_gap(self):
        templates = load_templates(
            PROJECT_ROOT / "template" / "topology.yaml",
            PROJECT_ROOT / "template" / "specs.yaml",
            PROJECT_ROOT / "template" / "gap_graph.yaml",
        )
        with tempfile.TemporaryDirectory() as temporary:
            result = run_gap(
                templates,
                "gap-test",
                2,
                2,
                4,
                4,
                1,
                True,
                Path(temporary),
                kernel_bin=KERNEL,
            )
            experiment = result["experiment_dir"]
            self.assertTrue((experiment / "gap.csv").exists())
            self.assertTrue((experiment / "ILP.svg").exists())
            self.assertTrue((experiment / "MGPA.svg").exists())
            self.assertTrue((experiment / "gap.svg").exists())
            self.assertTrue((experiment / "stations_2_nodes_4" / "ilp" / "placement.txt").exists())
            for row in result["cells"]:
                self.assertEqual(row["status"], "ok")
                self.assertGreaterEqual(float(row["gap"]), -1e-6)


if __name__ == "__main__":
    unittest.main()
