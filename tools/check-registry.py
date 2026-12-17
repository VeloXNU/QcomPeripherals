"""Validate the unified PeripheralRegistry final state across all subsystems."""
import argparse
import json
from pathlib import Path
import re


def check(evidence, log, expect_haptics="disabled"):
    for key in ("panic", "a_panic", "meta_panic"):
        if evidence.get(key) is not False:
            raise ValueError(f"Unconfirmed boot health: {key}")
    rows = re.findall(
        r"QP_REGISTRY reason=(\S+) wifi=(\S+) bt=(\S+) audio=(\S+) "
        r"battery=(\S+) thermal=(\S+) sensor=(\S+) backlight=(\S+) haptics=(\S+)",
        log,
    )
    if not rows:
        raise ValueError("Missing QP_REGISTRY log snapshots")
    keys = ("reason", "wifi", "bt", "audio", "battery", "thermal", "sensor", "backlight", "haptics")
    last = dict(zip(keys, rows[-1]))
    required_ready = ("wifi", "bt", "audio", "battery", "thermal", "sensor", "backlight")
    not_ready = {k: last[k] for k in required_ready if last[k] != "ready"}
    if not_ready:
        raise ValueError(f"Subsystems not ready in final QP_REGISTRY ({last['reason']}): {not_ready}")
    if last["haptics"] != expect_haptics:
        raise ValueError(f"Unexpected haptics state {last['haptics']!r}, expected {expect_haptics!r}")
    return f"registry ok (snapshots={len(rows)}, last_reason={last['reason']}, haptics={last['haptics']})"


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("artifact", type=Path)
    parser.add_argument("--expect-haptics", default="disabled", choices=("disabled", "ready"))
    args = parser.parse_args()
    info = json.loads((args.artifact / "evidence.json").read_text())
    log = (args.artifact / "usb-kernel.log").read_text(errors="replace")
    print(info["run_tag"], check(info, log, expect_haptics=args.expect_haptics))
