"""Verify both queried channel formats and an empty-to-populated dual-band scan."""
from pathlib import Path
import argparse
import json
import re


def verify(log):
    plans = re.findall(r"wifi-net: station channels (\d+) bands (\d+)", log)
    if not plans or int(plans[-1][0]) < 2 or plans[-1][1] != "3":
        raise ValueError("Missing dual-band channel snapshot")
    for op, length in [(254,4824), (207,10016)]:
        replies = re.findall(rf"type {op} get len {length} val \d+ -> (\d+) \(len {length} ", log)
        if not replies or set(replies) != {"0"}:
            raise ValueError(f"Unconfirmed channel request {op}: {replies}")
    before, start, results = log.partition("wifi-net: scan request: scan type 1, ssid length 0, 0 networks held")
    if not start or "wifi-net: scan result " in before:
        raise ValueError("Missing initial uncached scan")
    frequencies = sorted(set(map(int, re.findall(r"wifi-net: scan result \d+: (\d+) MHz", results))))
    if not (any(2412 <= f <= 2484 for f in frequencies) and any(5005 <= f <= 5895 for f in frequencies)):
        raise ValueError("Expected both bands in returned records")
    print("Channel snapshots", plans, "scan MHz", frequencies)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("artifact", type=Path)
    folder = parser.parse_args().artifact
    if json.loads((folder / "evidence.json").read_text()).get("panic") is not False:
        raise ValueError("No clean boot evidence")
    verify((folder / "usb-kernel.log").read_text(errors="replace"))
