"""Summarize verified downloads across three controlled Settings power cycles."""
from collections import defaultdict
from pathlib import Path
import argparse
import re


def summarize(raw):
    lines = raw.decode("utf-16" if raw.startswith(b"\xff\xfe") else "utf-8-sig").splitlines()
    windows = defaultdict(list)
    issues = []
    final = None
    bluetooth = []
    progress = None
    intervals = defaultdict(list)
    payload = []
    terminal = None
    last = [0] * 5
    for line in lines:
        match = re.fullmatch(r"[0-9.]+ \S+ status/([0-9-]+) 0 gatt (\d+) (\d+)", line)
        if not match:
            continue
        phase, *fields = map(int, match[1].split("-"))
        stamp = float(line.split()[0])
        if phase == 14:
            if len(fields) != 8 or terminal:
                raise ValueError("Invalid final Bluetooth sample")
            terminal = (*fields, int(match[2]), int(match[3]))
        if phase == 13:
            if terminal:
                raise ValueError("Bluetooth telemetry after final sample")
            if len(fields) == 14:
                counters = fields[8:]
                started, replies, snapshots, delegate, main, callbacks = counters
                if (not snapshots <= replies <= started <= 31 or max(delegate, main) > started
                        or (progress and any(a < b for a, b in zip(counters, progress)))):
                    raise ValueError("Invalid startup counters")
                progress = counters
            elif len(fields) != 8 or progress:
                raise ValueError("Invalid BLE telemetry layout")
            payload.append((stamp, fields[4], fields[5], int(match[2])))
            bluetooth.append((*fields[:8], int(match[2]), int(match[3])))
        if phase not in (5, 6):
            continue
        ms, epoch, blocks, errors, corrupt = fields
        if final or any(a < b for a, b in zip(fields, last)):
            raise ValueError("Mixed runs or counter regression")
        last = fields
        intervals[epoch].append((stamp, blocks))
        windows[epoch].append((ms, blocks))
        if phase == 6:
            final = fields
    # Use Windows receive time because the two client clocks start independently.
    active = []
    for link, samples in intervals.items():
        for i, (t, blocks) in enumerate(samples):
            nearby = [(end, n) for end, n in samples[i+1:] if 0 < end-t <= 5 and n > blocks]
            if not nearby:
                continue
            rows = [row for row in payload if t <= row[0] <= nearby[-1][0]]
            if (len(rows) >= 2 and rows[-1][0] > rows[0][0]
                    and min(rows[-1][1:]) > max(rows[0][1:])):
                active.append(link)
                break
    print(f"Links with concurrent progress within 5 s: {len(active)}/{len(intervals)}")
    if not final or final[0] < 137000:
        issues.append("missing final tablet counters")
    if list(windows) != [1, 2, 3, 4]:
        issues.append("expected initial link and three reacquisitions")
    for epoch, rows in windows.items():
        dt = (rows[-1][0] - rows[0][0]) / 1000
        count = rows[-1][1] - rows[0][1]
        if dt <= 0 or count <= 0:
            issues.append(f"no verified progress on link {epoch}")
            continue
        rate = count * 8388608 * 8 / 1e6 / dt
        print(f"Link {epoch}: {count*8} MiB between samples in {dt:.3f}s, {rate:.2f} Mbps")
    ms, _, blocks, errors, corrupt = last
    label = "Tablet total" if final else "Last received sample (lower bound)"
    print(f"{label}: {blocks*8} MiB in {ms/1000:.3f}s including outages, "
          f"unsuccessful requests={errors}, corrupt blocks={corrupt}")
    if corrupt:
        issues.append("data corruption")
    if progress:
        print(f"Startup probes={started}, authorization replies={replies}, snapshots={snapshots}, "
              f"delegate ticks={delegate}, main ticks={main}, state callbacks={callbacks}")
    else:
        print("No queue telemetry")
    if bluetooth:
        _, _, _, stage, reads, writes, failed, drops, received, invalid = terminal or bluetooth[-1]
        print(f"BLE stage={stage}, reads={reads}, acknowledged={writes}, Windows={received}, "
              f"errors={failed}/{invalid}, drops={drops}")
        if not (stage == 24 and min(reads,writes,received)>0 and not (failed or drops or invalid)):
            issues.append("BLE transfer")
        elif not terminal:
            issues.append("missing final Bluetooth counters")
        elif len(active) != len(intervals):
            issues.append("missing concurrent progress")
    else:
        issues.append("no BLE telemetry")
    return issues


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("log", type=Path)
    issues = summarize(parser.parse_args().log.read_bytes())
    if issues:
        raise SystemExit("Not verified: " + ", ".join(issues))
