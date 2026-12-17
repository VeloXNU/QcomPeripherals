import contextlib
import io
import unittest
from reconnect_report import summarize


class Recovery(unittest.TestCase):
    def check(self, epochs=4, end=True, corrupt=0, extra="", stalled=False):
        rows = []
        for i in range(1, epochs + 1):
            for j in (0, 1):
                rows.append(f"{i*10+j*4}.0 tablet status/5-{30000*i+j*1000}-{i}-{10*i+j}-0-{corrupt} 0 gatt 1 0")
                n = 1 if stalled else i*2+j
                rows.append(f"{i*10+j*2+1}.0 tablet status/13-{i*30000+j}-0-0-24-{n}-{n}-0-0{extra} 0 gatt {n} 0")
        if end:
            rows.append(f"45.0 tablet status/6-137100-{epochs}-45-0-{corrupt} 0 gatt 1 0")
        rows.append(f"46.0 tablet status/14-0-0-0-24-{n}-{n}-0-0 0 gatt {n} 0")
        with contextlib.redirect_stdout(io.StringIO()) as output:
            issues = summarize("\n".join(rows).encode("utf-16"))
        return issues, output.getvalue()

    def test_queues(self):
        self.assertIn("No queue telemetry", self.check()[1])
        issues, output = self.check(extra="-4-4-4-4-4-1")
        self.assertFalse(issues)
        self.assertIn("state callbacks=1", output)
        for bad in ("-1", "-1-2-1-1-1-0", "-1-1-1-2-1-0"):
            with self.assertRaises(ValueError):
                self.check(extra=bad)

    def test_stalled(self):
        self.assertIn("missing concurrent progress", self.check(stalled=True)[0])

    def test_complete(self):
        self.assertEqual(self.check()[0], [])

    def test_lost_link(self):
        issues, report = self.check(3, False)
        self.assertEqual(len(issues), 2)
        self.assertIn("lower bound", report)

    def test_corruption(self):
        self.assertIn("data corruption", self.check(corrupt=1)[0])
