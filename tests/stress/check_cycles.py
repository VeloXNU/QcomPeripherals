"""Verify automatic re-association and DHCP, separately from host traffic."""
from pathlib import Path
import argparse
import re
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / "tools"))
from fps import load


def timestamp(section, event):
    found = re.search(r"^\[\s*([0-9.]+)\]: [^\n]*?wifi-net: " + re.escape(event), section, re.M)
    return float(found[1]) if found else None


def mapped_station(section):
    # Distinguish a firmware assignment from a missing-id completion.
    active = section.partition("wifi-net: power set 1")[2]
    before_join = active.partition("wifi-net: join finished: module result 0")[0]
    ids = re.findall(r"station map vdev [0-9]+ peer ([0-9]+)\b", before_join)
    return int(ids[0]) if len(ids) == 1 else None


def verify(folder, require_zero=False):
    load(folder)
    log = (folder / "usb-kernel.log").read_text(errors="replace")
    if "wifi-net: dhcp in type 5 xid" not in log.partition(" TOUCH OK ")[0]:
        raise ValueError("Missing boot DHCP before first input")
    markers = list(re.finditer(r" SNAP OK id=(\d+) ", log))
    if [int(m[1]) for m in markers] != list(range(1, 12)):
        raise ValueError("Expected 11 ordered screen captures")
    errors = []
    zero_covered = False
    for cycle in range(1, 4):
        before, off, on = markers[2*cycle+2:2*cycle+5]
        disabled = log[before.end():off.start()]
        enabled = log[off.end():on.start()]
        if "wifi-net: power set 0" not in disabled or "wifi-net: power set 1" not in enabled:
            errors.append(cycle)
            print("Cycle", cycle, "missing power transition")
            continue
        station = mapped_station(enabled)
        if station is not None:
            print(f"Cycle {cycle}: firmware peer {station}")
        start = timestamp(enabled, "power set 1")
        join = timestamp(enabled, "join finished: module result 0")
        lease = timestamp(enabled, "dhcp in type 5 xid")
        extra = enabled.partition("wifi-net: power set 1")[2].count(" TOUCH OK ")
        if None in (start, join, lease) or not start <= join <= lease or extra:
            errors.append(cycle)
            print("Cycle", cycle, "unconfirmed automatic DHCP", start, join, lease, extra)
            continue
        zero_covered |= station == 0
        print(f"Cycle {cycle}: associated in {join-start:.3f}s, DHCP ACK in {lease-start:.3f}s")
    if require_zero:
        if "failed to find the peer with peer_id 0" in log:
            raise ValueError("Lost peer zero during transfer")
        if not zero_covered:
            raise ValueError("No confirmed peer-zero cycle with DHCP")
    if errors:
        raise ValueError(f"Unverified cycles {errors}")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("folder", type=Path)
    parser.add_argument("--require-zero", action="store_true",
                        help="require an explicit zero mapping before a successful rejoin")
    args = parser.parse_args()
    verify(args.folder, args.require_zero)
