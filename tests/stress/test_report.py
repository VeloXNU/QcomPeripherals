"""Synthetic fixtures only. Never count these as device evidence."""
from pathlib import Path
import subprocess
import sys
import tempfile
import unittest


def evaluate(stalled=False, truncated=False, probes=False, partial=False):
    rows = []
    for mode in (0, 10):
        start = 0
        for phase, duration in enumerate((24, 24, 52, 0), 1):
            for t in sorted(set(range(0, duration, 3)) | {duration}):
                w = min(t, 4) if stalled and phase == 3 else t
                if truncated and mode and phase == 4:
                    continue
                if partial and mode and phase == 2:
                    # Read 1 preceded the phase, while write 2 is still pending.
                    rows.append(f"{start+t}.0 tablet status/12-{1000*t}-0-0-24-{1+int(t>0)}-{int(t>0)}-0-0 0 gatt {int(t>0)} 0")
                    continue
                extra = "-2-2-2-2-2-1" if probes and phase+mode == 13 else ""
                rows.append(f"{start+t}.0 tablet status/{phase+mode}-{1000*t}-{t}-0-24-{w}-{w}-0-0{extra} 0 gatt {w} 0")
            start += duration
    with tempfile.TemporaryDirectory() as folder:
        log = Path(folder) / "host.log"
        log.write_text("\n".join(rows), encoding="utf-16")
        return subprocess.run([sys.executable, Path(__file__).with_name("report.py"), log],
                              capture_output=True, text=True)


class ReportTests(unittest.TestCase):
    def test_progress(self):
        self.assertEqual(evaluate().returncode, 0)
        self.assertEqual(evaluate(probes=True).returncode, 0)

    def test_partial_boundary(self):
        result = evaluate(partial=True)
        self.assertNotEqual(result.returncode, 0)
        self.assertIn("0.0 verified B/s", result.stdout)
        self.assertIn("Not verified: BLE", result.stderr)

    def test_stalled(self):
        self.assertIn("sustained concurrent progress", evaluate(stalled=True).stderr)

    def test_missing_end(self):
        self.assertIn("incomplete", evaluate(truncated=True).stderr)


if __name__ == "__main__":
    unittest.main()
