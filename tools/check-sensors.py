"""Validate ADSP QRTR + SSC sensor discovery and live sensor samples."""
import argparse
import json
from pathlib import Path
import re


def check(evidence, log):
    for key in ("panic", "a_panic", "meta_panic"):
        if evidence.get(key) is not False:
            raise ValueError(f"Unconfirmed boot health: {key}")
    qrtr = re.findall(r"QP_QRTR stage=(\d+) node=(-?\d+) svcs=(\d+) text=([^\n]*)", log)
    if not qrtr:
        raise ValueError("Missing QP_QRTR events")
    stage, node, svcs, text = qrtr[-1]
    if int(stage) < 3 or int(svcs) < 1:
        raise ValueError(f"Incomplete QRTR service discovery: {qrtr[-1]}")

    ssc = re.findall(
        r"QP_SSC lookup=(\d+) sub=(\d+) ack=(\d+) status=0x([0-9a-f]+) "
        r"types=0x([0-9a-f]+) found=0x([0-9a-f]+) reason=0x([0-9a-f]+) event=(\d+)",
        log,
    )
    if not ssc:
        raise ValueError("Missing QP_SSC telemetry")
    found_mask = int(ssc[-1][5], 16)
    if found_mask == 0:
        raise ValueError(f"No SSC sensors found: {ssc[-1]}")

    samples = re.findall(
        r"QP_SENSOR stream=(\w+) n=(\d+) cnt=(\d+) ts=(\d+) v=(-?\d+),(-?\d+),(-?\d+)",
        log,
    )
    if not samples:
        raise ValueError("Missing live QP_SENSOR samples")
    streams = sorted({row[0] for row in samples})
    return f"sensors ok (qrtr_svcs={svcs}, found=0x{found_mask:x}, streams={streams}, samples={len(samples)})"


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("artifact", type=Path)
    args = parser.parse_args()
    info = json.loads((args.artifact / "evidence.json").read_text())
    log = (args.artifact / "usb-kernel.log").read_text(errors="replace")
    print(info["run_tag"], check(info, log))
