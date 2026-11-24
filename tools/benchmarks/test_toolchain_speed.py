import json
import math
from pathlib import Path
import tempfile
import unittest

from toolchain_speed import benchmark, bytecode_count, invoke, native_count, summary, workload


class ToolchainSpeedTests(unittest.TestCase):
    def test_counts_exclude_metadata_labels_and_data(self):
        self.assertEqual(bytecode_count("AXBIN 1.7\nfunction[0] main\n  0 constant 0 0 0\n 1 RET 1 0 0\n"), 2)
        self.assertEqual(native_count(".code\nfoo:\n    branch:\n    DQ 0\n    mov rax, 1\n; 0 constant\n    ret\n"), 2)

    def test_summary_uses_median_and_reciprocal(self):
        result = summary([0.1, 0.3, 0.2], 100)
        self.assertEqual(result["median_seconds"], 0.2)
        self.assertEqual(result["units_per_second"], 500)
        self.assertEqual(result["min_seconds"], 0.1)

    def test_workload_exact_size_and_partial_function(self):
        for size in (1, 100, 101, 1000):
            source = workload(size)
            self.assertEqual(source.count("    x="), size)
            self.assertEqual(source.count("func work_"), math.ceil(size / 100))
            self.assertEqual(source, workload(size))
        with self.assertRaises(ValueError):
            workload(0)

    def test_failed_process_is_not_a_performance_sample(self):
        import sys
        with self.assertRaises(RuntimeError):
            invoke([sys.executable, "-c", "raise SystemExit(7)"])

    def test_published_samples_and_rates(self):
        root = Path(__file__).resolve().parents[2]
        data = json.loads((root / "docs/benchmarks/toolchain-20261124/results.json").read_text(encoding="utf-8"))
        self.assertEqual(len(data["rows"]), 15)
        for row in data["rows"]:
            self.assertEqual(len(row["samples_seconds"]), data["repeats"])
            checked = summary(row["samples_seconds"], row["units"])
            self.assertEqual(row["median_seconds"], checked["median_seconds"])
            self.assertAlmostEqual(row["units_per_second"], checked["units_per_second"])
            self.assertGreater(row["native_instructions"], 0)
            self.assertEqual(len(row["bytecode_sha256"]), 64)

    def test_real_toolchain_smoke(self):
        root = Path(__file__).resolve().parents[2]
        with tempfile.TemporaryDirectory(prefix="axiom-speed-test-") as directory:
            result = benchmark(root / "src/dist/bin", [13], 1, Path(directory))
            self.assertEqual(len(result["rows"]), 4)
            self.assertTrue(all(row["units_per_second"] > 0 for row in result["rows"]))
            self.assertTrue((Path(directory) / "results.json").is_file())
            self.assertTrue((Path(directory) / "results.csv").is_file())


if __name__ == "__main__":
    unittest.main()
