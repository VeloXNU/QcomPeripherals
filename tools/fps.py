"""Compare the five standard touch phases by archived tag or capture directory."""

from pathlib import Path
import json
import re
import sys

artifacts = Path(__file__).resolve().parents[2] / "nt01-ipados18/hw/artifacts/qvanise"
phases = ("BOOT_UNLOCK", "NOTIF_DRAG", "APP_LIB", "CC_DRAG", "HOME_SWIPE")
record = re.compile(
    r"NT01_PHASE_FPS phase=(\w+) dur_ms=(\d+) sw_sub=\d+ sw_ret=(\d+) "
    r"fps=([\d.]+) .*? p99=(\d+)"
)


def load(tag):
    folder = Path(tag) if Path(tag).is_dir() else artifacts / tag
    if json.loads((folder / "evidence.json").read_text()).get("panic") is not False:
        raise ValueError(f"{tag}: no clean boot evidence")
    text = (folder / "usb-kernel.log").read_text(errors="replace")
    result = {}
    for phase, duration, frames, fps, p99 in record.findall(text):
        if phase not in phases:
            continue
        row = float(fps), int(p99), int(duration), int(frames)
        # The ring and USB console may both contain the same line.
        if result.setdefault(phase, row) != row:
            raise ValueError(f"{tag}: ambiguous capture for {phase}")
        if min(row) <= 0 or abs(row[0] - row[3] * 1000 / row[2]) > 0.25:
            raise ValueError(f"{tag}: inconsistent frame count for {phase}")
    missing = set(phases) - result.keys()
    if missing:
        raise ValueError(f"{tag}: missing {sorted(missing)}")
    return result


if __name__ == "__main__":
    base, trial = map(load, sys.argv[1:3])
    print("Phase          FPS(base,trial) p99_us(base,trial)  delta_FPS  delta_p99_us")
    for name in phases:
        a, b = base[name], trial[name]
        print(f"{name:14} {a[0]:5.1f} {b[0]:5.1f}    {a[1]:5} {b[1]:5}"
              f"          {b[0]-a[0]:+5.1f}       {b[1]-a[1]:+6}")
