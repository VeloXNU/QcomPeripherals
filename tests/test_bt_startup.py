"""Compare Bluetooth startup runs by event ordering and normalized stack signatures."""
from pathlib import Path
import re
import sys

base = Path(__file__).resolve().parents[2] / "nt01-ipados18/hw/artifacts/qvanise"


def signatures(log):
    # Kernel and USB log copies can interleave. Keep one set of frames per PC.
    samples = {}
    pc = None
    for m in re.finditer(r"[a-z]+-ubt bluetoothd: (?:pc=(0x[0-9a-f]+)|#([0-5]) fp=\S+ ret=(0x[0-9a-f]+))", log):
        if m[1]:
            pc = int(m[1], 16)
            samples.setdefault(pc, {})
        elif pc is not None:
            samples[pc][int(m[2])] = int(m[3], 16) - pc
    return [tuple(trace[i] for i in range(6)) for trace in samples.values() if len(trace) == 6]


def events(log):
    exits = {}
    for m in re.finditer(r"[a-z]+-exit: bluetoothd\[(\d+)\] status 0xb\b", log):
        exits.setdefault(m[1], m.start())
    registration = log.index("ctl_register com.apple.uart.sk.bluetooth error=0")
    assert "QW_BT ready en=1 err=0" in log
    before = sum(pos < registration for pos in exits.values())
    return before, len(exits) - before


if __name__ == "__main__":
    reference = None
    for tag in sys.argv[1:]:
        log = (base / tag / "usb-kernel.log").read_text(errors="replace")
        before, after = events(log)
        traces = signatures(log)
        if traces and reference is None:
            reference = traces[0]
        print(tag, "SIGSEGV before/after UART registration", before, after,
              "complete samples", len(traces), "same six frames as first",
              sum(t == reference for t in traces))
