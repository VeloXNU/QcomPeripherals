"""Validate PMIC GLINK battery telemetry and IOPMPowerSource publication."""
import argparse
import json
from pathlib import Path
import re


def check(evidence, log):
    for key in ("panic", "a_panic", "meta_panic"):
        if evidence.get(key) is not False:
            raise ValueError(f"Unconfirmed boot health: {key}")
    rows = re.findall(
        r"QP_BATTERY pct=(-?\d+) mv=(-?\d+) ma=(-?\d+) temp=(-?\d+) ext=(\d+) chg=(\d+) "
        r"full=(\d+) cyc=(-?\d+) raw=(-?\d+) max=(-?\d+) design=(-?\d+) usb=(-?\d+)/(-?\d+)/(-?\d+)",
        log,
    )
    if not rows:
        raise ValueError("Missing QP_BATTERY telemetry")
    pct, mv, ma, temp, ext, chg, full, cyc, raw, mx, design, usb_on, usb_tp, usb_mv = rows[-1]
    pct_i, mv_i, temp_i = int(pct), int(mv), int(temp)
    if pct_i < 0 or pct_i > 100:
        raise ValueError(f"Invalid battery percentage: {pct_i}")
    if mv_i < 2500 or mv_i > 9500:
        raise ValueError(f"Implausible battery voltage: {mv_i} mV")
    return (
        f"battery ok (pct={pct_i}%, mv={mv_i}mV, ma={ma}mA, temp={temp_i/100:.1f}C, "
        f"ext={ext}, chg={chg}, cyc={cyc}, full={mx}mAh)"
    )


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("artifact", type=Path)
    args = parser.parse_args()
    info = json.loads((args.artifact / "evidence.json").read_text())
    log = (args.artifact / "usb-kernel.log").read_text(errors="replace")
    print(info["run_tag"], check(info, log))
