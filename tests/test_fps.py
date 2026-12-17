"""A duplicated console record is valid; mixed captures are not."""
import json
from pathlib import Path
import sys
from tempfile import TemporaryDirectory

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))
from fps import load, phases


def line(phase, frames=120, fps=120):
    return (f"NT01_PHASE_FPS phase={phase} dur_ms=1000 sw_sub={frames} "
            f"sw_ret={frames} fps={fps} afps=120 p50=8333 p99=8750\n")


with TemporaryDirectory() as name:
    folder = Path(name)
    evidence = folder / "evidence.json"
    log = folder / "usb-kernel.log"
    complete = "".join(line(p) for p in phases)
    evidence.write_text(json.dumps({"panic": False}))
    log.write_text(complete * 2 + line("BT_SETTINGS"))
    assert load(folder) == dict.fromkeys(phases, (120, 8750, 1000, 120))
    for capture, panic in (
        (complete, True),
        (complete, None),
        (complete.split("\n", 1)[1], False),
        (complete + line(phases[1], 117, 117), False),
        (complete.replace("fps=120", "fps=85"), False),
    ):
        evidence.write_text(json.dumps({"panic": panic}))
        log.write_text(capture)
        try:
            load(folder)
        except ValueError:
            continue
        raise AssertionError("bad capture accepted")
print("Frame capture checks passed")
