"""Validate SM8650 / SM8550 TSENS v2 thermal sensor telemetry."""
import argparse
import json
from pathlib import Path
import re


def check(evidence, log):
    for key in ("panic", "a_panic", "meta_panic"):
        if evidence.get(key) is not False:
            raise ValueError(f"Unconfirmed boot health: {key}")
    rows = re.findall(
        r"QP_THERMAL soc=(\S+) n=(\d+) v=([0-9a-f]+)/([0-9a-f]+)/([0-9a-f]+) "
        r"active=(\d+) cpu=(-?\d+) gpu=(-?\d+) cpuss=(-?\d+) ddr=(-?\d+) nsp=(-?\d+) aoss=(-?\d+) peak=(-?\d+)",
        log,
    )
    if not rows:
        raise ValueError("Missing QP_THERMAL readings")
    soc, n, v0, v1, v2, active, cpu, gpu, cpuss, ddr, nsp, aoss, peak = rows[-1]
    active_i = int(active)
    cpu_i, gpu_i, peak_i = int(cpu), int(gpu), int(peak)
    if active_i < 20:
        raise ValueError(f"Too few active thermal sensors: {active_i}")
    for label, val in (("cpu", cpu_i), ("gpu", gpu_i), ("peak", peak_i)):
        if val < 10000 or val > 115000:
            raise ValueError(f"Implausible {label} temperature {val} mC")
    return (
        f"thermal ok ({soc}, samples={n}, active={active_i}, v={v0}/{v1}/{v2}, "
        f"cpu={cpu_i/1000:.1f}C, gpu={gpu_i/1000:.1f}C, peak={peak_i/1000:.1f}C)"
    )


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("artifact", type=Path)
    args = parser.parse_args()
    info = json.loads((args.artifact / "evidence.json").read_text())
    log = (args.artifact / "usb-kernel.log").read_text(errors="replace")
    print(info["run_tag"], check(info, log))
