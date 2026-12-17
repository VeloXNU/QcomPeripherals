"""Compute rates only from completed, verified client requests, never server sends."""
from collections import defaultdict
from pathlib import Path
import argparse
import re

parser = argparse.ArgumentParser()
parser.add_argument("log", type=Path)
args = parser.parse_args()
raw = args.log.read_bytes()
text = raw.decode("utf-16" if raw.startswith(b"\xff\xfe") else "utf-8-sig")
groups = defaultdict(list)
peers = set()
for line in text.splitlines():
    result = re.fullmatch(r"([0-9.]+) (\S+) status/([0-9-]+) 0 gatt (\d+) (\d+)", line)
    if not result:
        continue
    timestamp, peer, path, verified, bad = result.groups()
    peers.add(peer)
    phase, *fields = map(int, path.split("-"))
    if phase == 13 and len(fields) == 14:
        fields = fields[:8]  # radio probe counters are separate from transfer counts
    if len(fields) != 8:
        raise ValueError("invalid status format")
    groups[phase].append((float(timestamp), *fields, int(verified), int(bad)))
if len(peers) != 1:
    raise SystemExit(f"Expected one reporting tablet, got {len(peers)}")

errors = []
for phase, label in ((1,"download"),(12,"BLE"),(3,"phase 3 download"),(13,"phase 3 BLE")):
    if not groups[phase] or not groups[phase+1]:
        errors.append(f"{label} incomplete")
        continue
    begin, end = groups[phase][0], groups[phase][-1]
    if begin[1] or end[1] < (52000 if phase%10==3 else 24000):
        errors.append(f"{label} missing endpoint")
        continue
    duration = end[1]/1000
    if phase < 10:
        count = end[2] - begin[2]
        failed = end[3] - begin[3]
        print(f"{label}: {duration:.3f}s, {count*8} MiB verified, "
              f"{count*8388608*8/1e6/duration:.2f} Mbps, failures={failed}")
        if failed or count <= 0:
            errors.append(label)
    else:
        reads, writes, failed, drops, received, invalid = (end[i]-begin[i] for i in range(5,11))
        # At most one echo can straddle a sample boundary. Count only
        # sequences whose read and both write confirmations fit the phase.
        complete = max(0, min(end[i] for i in (5, 6, 9)) - max(begin[i] for i in (5, 6, 9)))
        print(f"{label}: {duration:.3f}s, reads={reads}, writes={writes}, "
              f"host verified={received}, {complete*148/duration:.1f} verified B/s, "
              f"errors={failed}/{invalid}, drops={drops}, stage={end[4]}")
        if failed or invalid or drops or not complete or min(reads,writes,received)<=0 or end[4]!=24:
            errors.append(label)
if groups[3] and groups[13]:
    overlap = min(groups[p][-1][0] for p in (3,13))-max(groups[p][0][0] for p in (3,13))
    print(f"Overlapping phase windows: {max(0,overlap):.2f}s")
    if overlap < 45:
        errors.append("short overlap")
    # Use complete sample intervals inside each window, not merely overlapping timers.
    start = max(groups[p][0][0] for p in (3,13))
    def advanced(phase, columns, left):
        rows = [r for r in groups[phase] if left <= r[0] <= left + 11]
        return (len(rows) >= 2 and
                min(rows[-1][i] for i in columns) > max(rows[0][i] for i in columns))

    active = sum(advanced(3, (2,), t) and advanced(13, (5,6,9), t)
                 for t in (start + 11*i for i in range(4)))
    print(f"Concurrent progress in {active}/4 eleven-second windows")
    if active != 4:
        errors.append("sustained concurrent progress")
if errors:
    raise SystemExit("Not verified: " + ", ".join(errors))
