import json
import os
from pathlib import Path
import subprocess
import sys
import tempfile
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
from firmware_size import HERE, markdown, report
from release_verify import CAPACITY


class FirmwareSizeTests(unittest.TestCase):
    def test_exact_thresholds(self):
        for size, expected in (
            (0, "error"), (1, "ok"),
            (CAPACITY * 90 // 100 - 1, "ok"),
            (CAPACITY * 90 // 100, "warning"),
            (CAPACITY * 95 // 100 - 1, "warning"),
            (CAPACITY * 95 // 100, "critical"),
            (CAPACITY, "critical"), (CAPACITY + 1, "error"),
        ):
            with self.subTest(size=size):
                data = report(size)
                self.assertEqual(data["status"], expected)
                self.assertEqual(data["capacity_bytes"], CAPACITY)
                self.assertEqual(data["remaining_bytes"], CAPACITY - size)

    def test_report_and_warning(self):
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            image = root / "firmware.bin"
            summary = root / "job.md"
            env = dict(os.environ, GITHUB_STEP_SUMMARY=str(summary))
            for size, expected, code in (
                (5773424, "ok", 0),
                (CAPACITY * 90 // 100, "warning", 0),
                (CAPACITY * 95 // 100, "critical", 0),
                (CAPACITY + 1, "error", 1),
            ):
                with self.subTest(size=size):
                    with image.open("wb") as file:
                        file.truncate(size)
                    output = root / "report"
                    run = subprocess.run(
                        [sys.executable, str(HERE / "firmware_size.py"), str(image), str(output)],
                        env=env, capture_output=True, text=True,
                    )
                    self.assertEqual(run.returncode, code)
                    data = json.loads((output / "size.json").read_text())
                    self.assertEqual(data["image_bytes"], size)
                    self.assertEqual(data["status"], expected)
                    self.assertIn(markdown(data, data["version"]), summary.read_text())
                    self.assertEqual("::warning" in run.stdout, expected in ("warning", "critical"))


if __name__ == "__main__":
    unittest.main()
