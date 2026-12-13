import sys
import tempfile
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))

from nes_offline.config import load_templates
from nes_offline.experiments import run_baseline, run_gap, run_latency

PROJECT_ROOT = Path(__file__).resolve().parents[2]
KERNEL = PROJECT_ROOT / "build" / "kernel"


@unittest.skipUnless(KERNEL.exists(), "C++ kernel not built")
class ExperimentTest(unittest.TestCase):
    def test_baseline_layout(self):
        templates = load_templates(
            PROJECT_ROOT / "template" / "topology.yaml",
            PROJECT_ROOT / "template" / "specs.yaml",
            PROJECT_ROOT / "template" / "baseline_graph.yaml",
        )
        with tempfile.TemporaryDirectory() as temporary:
            result = run_baseline(
                templates,
                "baseline-test",
                2,
                2,
                1,
                Path(temporary),
                kernel_bin=KERNEL,
                algorithms=["MGPA"],
            )
            experiment = result["experiment_dir"]
            self.assertTrue((experiment / "2.pdf").exists())
            self.assertTrue((experiment / "graph.txt").exists())
            self.assertFalse((experiment / "scores.csv").exists())
            sample = experiment / "2"
            self.assertTrue((sample / "topology.txt").exists())
            self.assertTrue((sample / "instance" / "nodes.csv").exists())
            self.assertTrue((sample / "metrics.csv").exists())
            self.assertTrue((sample / "MGPA" / "placement.csv").exists())
            self.assertFalse((sample / "graph.txt").exists())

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
                algorithms=["MGPA", "RTR-W"],
            )
            experiment = result["experiment_dir"]
            self.assertTrue((experiment / "times.csv").exists())
            self.assertTrue((experiment / "MGPA.pdf").exists())
            self.assertTrue((experiment / "RTR-W.pdf").exists())
            self.assertTrue((experiment / "2_4" / "topology.txt").exists())
            self.assertTrue((experiment / "2_4" / "MGPA" / "placement.txt").exists())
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
            self.assertTrue((experiment / "ILP.pdf").exists())
            self.assertTrue((experiment / "MGPA.pdf").exists())
            self.assertTrue((experiment / "gap.pdf").exists())
            self.assertTrue((experiment / "2_4" / "ILP" / "placement.txt").exists())
            for row in result["cells"]:
                self.assertEqual(row["status"], "ok")
                self.assertGreaterEqual(float(row["gap"]), -1e-6)


if __name__ == "__main__":
    unittest.main()
