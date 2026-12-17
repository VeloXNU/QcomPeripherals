"""Separate controller startup, Bluetooth service health and transport use."""
from pathlib import Path
import argparse
import re
import sys

parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument("folder", type=Path)
parser.add_argument("--require-le", action="store_true",
                    help="require stable service, scan commands and received LE reports")
parser.add_argument("--require-le-property", action="store_true",
                    help="require bluetoothd on the UART to resolve the product LE flag")
parser.add_argument("--require-test-service", action="store_true",
                    help="require a connectable report matching the compiled test UUID")
parser.add_argument("--require-acl", action="store_true",
                    help="require nonzero ACL TX and RX packet counts in the last sample")
args = parser.parse_args()
if args.require_test_service:
    args.require_le = True
folder = args.folder
text = (folder / "usb-kernel.log").read_text(errors="replace")
registration = re.search(r"ctl_register com.apple.uart.sk.bluetooth error=0\b", text)
controller = re.search(r"QW_BT ready en=1 err=0 .*?baud=3200000 fw=\S+", text)
published = re.search(r"QW_BT publish err=0\b", text)
connected = re.search(r"bluetooth sk\] connect unit=\d+ pid=\d+", text)
channel = re.search(r"bluetooth sk\] channel spec [^\n]*error=0\b", text)
exits = {}
for m in re.finditer(r"(?:[a-z]+-exit:|QW_BT exit) (bluetoothd|BlueTool|QcomBlueTool)\[(\d+)\] status[ =](0x[0-9a-f]+)", text):
    if int(m[3], 16):
        exits.setdefault((m[1], m[2]), m.start())
for service in ("bluetoothd", "BlueTool", "QcomBlueTool"):
    failures = [pos for (name, _), pos in exits.items() if name == service]
    print(service, "abnormal exits", len(failures), "following registration",
          sum(pos > registration.start() for pos in failures) if registration else "N/A")
for name, event in (("controller", controller), ("UART registration", registration),
                    ("publication marker", published), ("UART open", connected),
                    ("data channel", channel)):
    print(name, "observed" if event else "unconfirmed")
clients = set(re.findall(r"QW_BT_PROP bluetoothd\[(\d+)\]", text))
opens = set(re.findall(r"bluetooth sk\] connect unit=\d+ pid=(\d+)", text))
print("Observed daemon PIDs", len(clients), "UART client PIDs", len(opens))
if len(clients) > 1:
    print("Daemon restarted during capture")
# Each message may arrive both through the kernel ring and the USB console.
steps = dict.fromkeys(re.findall(
    r"setup #\d+ (?:op=[0-9a-f]{4} status=[0-9a-f]{2}|vendor=[0-9a-f]{4})", text))
for step in steps:
    print(step)
rejected = sorted(set(re.findall(r"host vendor=([0-9a-f]{4}) unsupported", text)))
if rejected:
    print("Vendor opcodes rejected locally", ", ".join(rejected))
summaries = set(re.findall(
    r"QW_BT close replies=\d+ last=[0-9a-f]{4} failures=\d+ first=[0-9a-f]{4}/[0-9a-f]{2} "
    r"final=[0-9a-f]{4}/[0-9a-f]{2} caps=[01] unadvertised=[0-9a-f]{4}/[0-9a-f]{2}(?: rejected_vendor=\d+)?", text))
for summary in sorted(summaries):
    print(summary)
samples = re.findall(
    r"QW_BT live st=\d+ svc=(\d+) act=(\d+/\d+/\d+/\d+) tx=\d+ rx=\d+ irq=\d+ "
    r"disc=(\d+/\d+/\d+/\d+/\d+) rep=(\d+/\d+/\d+)(?: acl=(\d+/\d+))? err=(\d+/\d+)", text)
if samples:
    service, activity, commands, reports, acl_packets, errors = samples[-1]
    print("Last service state", service, "power/state/connect/channel", activity)
    print("Inquiry/LE params/enable/extended params/enable", commands,
          "inquiry/LE/extended reports", reports,
          *(("ACL tx/rx", acl_packets) if acl_packets else ()),
          "line/DMA errors", errors)
    if service != "1":
        sys.exit("No active controller client in last sample")
if text.rfind("bluetooth sk] disconnect unit=") > text.rfind("bluetooth sk] connect unit="):
    sys.exit("UART client disconnected")
if published and (not registration or registration.start() > published.start()):
    sys.exit("Publication order not confirmed")
if len(clients) > 1 or len(opens) > 1 or exits or not all((controller, registration, connected, channel)):
    sys.exit("System Bluetooth not ready")
if args.require_le_property:
    results = set(re.findall(r"QW_BT_PROP bluetoothd\[(\d+)\] product bluetooth-le ok=([01])\b", text))
    if len(opens) != 1 or results != {(next(iter(opens)), "1")}:
        sys.exit("Missing or inconsistent bluetooth-le property on the UART client")
    print("Bluetooth service resolved product bluetooth-le")
if args.require_le:
    if not samples or not published or len(opens) != 1:
        sys.exit("Incomplete LE capture")
    if ("QW_BT close " in text or "bluetooth sk] disconnect unit=" in text
            or any(row[-1] != "0/0" for row in samples)):
        sys.exit("Controller closed or UART errors recorded")
    _, params, enable, ext_params, ext_enable = map(int, commands.split("/"))
    _, legacy, extended = map(int, reports.split("/"))
    if not ((params and enable) or (ext_params and ext_enable)):
        sys.exit("Missing LE scan command pair")
    if not (legacy or extended):
        sys.exit("No LE advertising reports received")
    print("Controller received LE reports. Settings visibility and pairing require separate evidence.")
else:
    print("Transport connected. Check discovery and pairing separately.")

if args.require_acl:
    if not samples or not acl_packets:
        sys.exit("Missing ACL packet counters")
    acl_tx, acl_rx = map(int, acl_packets.split("/"))
    if acl_tx <= 0 or acl_rx <= 0:
        sys.exit(f"Missing bidirectional ACL traffic (tx={acl_tx} rx={acl_rx})")
    print(f"ACL packets observed: tx={acl_tx} rx={acl_rx}")

if args.require_test_service:
    # Ring replay may duplicate a line. These are cumulative counters.
    rows = re.findall(r"test-service complete=(\d+) uuid128=(\d+) match=(\d+) "
                      r"connectable=(\d+) fragment=(\d+) malformed=(\d+)\b", text)
    if not rows:
        sys.exit("Missing service probe evidence")
    last = (0,) * 6
    for values in rows:
        row = tuple(map(int, values))
        complete, lists, matches, connectable, fragments, malformed = row
        if (any(a < b for a, b in zip(row, last)) or
                not connectable <= matches <= min(complete, lists)):
            sys.exit("Inconsistent service counters")
        last = row
    if not connectable:
        sys.exit("No matching connectable service seen")
    print(f"Last probe sample: {connectable} matching connectable reports, "
          f"{matches} total matches, {complete} complete, "
          f"{fragments} fragmented, {malformed} malformed. No connection inferred.")
