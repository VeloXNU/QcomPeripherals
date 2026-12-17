"""Check one archived run of the standard gestures followed by Bluetooth Settings."""
import argparse
from ipaddress import IPv4Address
from pathlib import Path
import re
import subprocess
import sys

tools = Path(__file__).resolve().parents[1] / "tools"
sys.path.insert(0, str(tools))
from fps import load, phases

parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument("folder", type=Path)
parser.add_argument("--reconnect", action="store_true",
                    help="expect a Wi-Fi off/on cycle between gestures and Bluetooth")
args = parser.parse_args()
folder = args.folder
load(folder)
text = (folder / "usb-kernel.log").read_text(errors="replace")
subprocess.run([sys.executable, tools / "check-bluetooth.py", folder, "--require-le"],
               check=True)


def after(marker, start=0):
    where = text.find(marker, start)
    if where < 0:
        sys.exit("Missing or out of sequence: " + marker)
    return where + len(marker)


joined = after("wifi-net: join finished: module result 0")
lease = after("wifi-net: dhcp in type 5 xid", joined)
if lease >= after(" TOUCH OK "):
    sys.exit("Expected automatic association before gestures")

cursor = after("QW_BT live st=2 svc=1")
for phase in phases:
    cursor = after("NT01_PHASE_FPS phase=" + phase + " ", cursor)
screens = ["qw_bt_sidebar", "qw_bt_panel", "qw_bt_settled"]
start = cursor
if args.reconnect:
    start = after(" SNAP OK id=5 ", cursor)
    sizes = [int(n) for n in re.findall(
        r"wifi-net: scan request: [^,\n]+, [^,\n]+, (\d+) networks held", text[:start])]
    if not sizes or sizes[0] != 0 or max(sizes) == 0:
        sys.exit("Expected new scan results before Wi-Fi toggle")
    off = after("wifi-net: power set 0", start)
    disabled = after(" SNAP OK id=6 ", off)
    on = after("wifi-net: power set 1", disabled)
    rejoined = after("wifi-net: join finished: module result 0", on)
    attempts = text[rejoined:].count("wifi-net: dhcp out type 1 xid")
    if "wifi-net: dhcp in type 5 xid" not in text[rejoined:]:
        peer_errors = text[rejoined:].count("failed to find the peer with peer_id 0")
        fallback = "en0 address 169.254." in text[rejoined:]
        sys.exit(f"Associated without DHCP ACK (discovers={attempts}, "
                 f"peer-zero completions={peer_errors}, link-local={fallback})")
    ack = after("wifi-net: dhcp in type 5 xid", rejoined)
    start = after(" SNAP OK id=7 ", ack)
    if ack >= after(" TOUCH OK ", on) or "wifi-net: join finished: module result 0" in text[off:on]:
        sys.exit("Expected automatic rejoin without another tap")
    screens[:0] = ["qw_autojoin", "qw_disabled", "qw_enabled"]
    stable = (text[lease:off-len("wifi-net: power set 0")], text[ack:])
    samples = re.findall(r"wifi-net: en0 address ([0-9.]+), packets in (\d+)", text[ack:])
    valid = [(ip, int(rx)) for ip, rx in samples if not IPv4Address(ip).is_link_local
             and not IPv4Address(ip).is_unspecified]
    if len(valid) < 2 or valid[-1][1] <= valid[0][1] or len(valid) != len(samples):
        sys.exit("No sustained post-rejoin IPv4 receive progress")
    print("Wi-Fi off/on and second association with DHCP before further input")
    print("Post-rejoin packets received between samples", valid[-1][1] - valid[0][1])
else:
    stable = (text[lease:],)
for section in stable:
    if "DEAUTH_LEAVING" in section or "wifi-net: power set 0" in section:
        sys.exit("Unexpected Wi-Fi disconnect")
panel = after(" SNAP OK id=%d " % (8 if args.reconnect else 5), start)
settled = after(" SNAP OK id=%d " % (10 if args.reconnect else 7), panel)


def discovery_counts(section):
    samples = re.findall(r"QW_BT live .*? disc=(\d+)/[0-9/]+ rep=(\d+)/(\d+)/(\d+)", section)
    if not samples:
        sys.exit("No Bluetooth sample in capture interval")
    inquiries, responses, le, extended = map(int, samples[-1])
    return inquiries, responses, le + extended


before = discovery_counts(text[:panel])
during = discovery_counts(text[panel:settled])
if during[0] <= before[0] or during[2] <= before[2]:
    sys.exit("Expected new inquiries and LE reports during Settings")
print("Settings inquiry / classic results / LE reports:",
      tuple(new - old for old, new in zip(before, during)))
for name in screens:
    if not (folder / "screenshots" / (name + ".png")).stat().st_size:
        sys.exit("Missing screenshot: " + name)
for section in (text[lease:cursor], text[panel:]):
    if not re.search(r"wifi: link freq 5\d{3}\b", section):
        sys.exit("No 5 GHz link sample in a required phase")
print("5 GHz autojoin, five frame samples, and Bluetooth discovery in Settings")
if "QW_BT live st=2 svc=1" not in text[settled:]:
    sys.exit("Incomplete capture: missing active Bluetooth sample after final screenshot")
print("Bluetooth still active after final screenshot")
