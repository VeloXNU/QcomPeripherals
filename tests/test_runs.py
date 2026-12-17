"""Offline assertions for the 22G100 settings test sequence, using existing captures."""

from pathlib import Path
import json, re, sys

base = Path(__file__).resolve().parents[2] / "nt01-ipados18/hw/artifacts/qvanise"


def read(tag):
    run = base / tag
    ev = json.loads((run / "evidence.json").read_text())
    assert ev["panic"] is False
    return (run / "usb-kernel.log").read_text(errors="replace")


def ordered(text, *events):
    for event in events:
        assert event in text, "Missing event " + event
        text = text.partition(event)[2]
    return text


def cache_sizes(text):
    return [int(n) for n in re.findall(
        r"wifi-net: scan request: [^,\n]+, [^,\n]+, (\d+) networks held", text)]


scan = read("0x6ba219a2")
first_page = ordered(scan, " SNAP OK id=1 ")
early, separator, refresh = first_page.partition(" SNAP OK id=2 ")
assert separator
refresh, separator, _ = refresh.partition(" SNAP OK id=3 ")
assert separator
assert cache_sizes(scan)[0] == 0
assert 0 < max(cache_sizes(early)) < max(cache_sizes(refresh))
for name in ("qw_wifi_initial", "qw_wifi_scan", "qw_wifi_refresh"):
    assert (base / "0x6ba219a2" / "screenshots" / (name + ".png")).stat().st_size
print("Settings scan grew from empty through two refresh intervals")

join = "wifi-net: join finished: module result 0"
ack = "wifi-net: dhcp in type 5 xid"
up = "wifi: link freq 5"
touch = " TOUCH OK "
first = read("0x6bae8b80")
ordered(first, touch, join, ack, up)
auto = read("0x6ba8b3c3")
ordered(auto, join, ack, touch)
assert up in auto
print("5 GHz join, DHCP and next-boot autojoin passed")
toggle = read("0x6baecdaa")
after = ordered(
    toggle,
    join,
    ack,
    "wifi-net: power set 0",
    "wifi-net: power set 1",
    join,
    ack,
    "DEAUTH_LEAVING",
)
assert join not in after and ack not in after and max(cache_sizes(after)) > 0
print("Off, on, reconnect, local disassociation and rescan passed")
forgotten = read("0x6ba304c3")
assert max(cache_sizes(forgotten)) > 0
assert " SNAP OK " in forgotten and join not in forgotten and ack not in forgotten
print("No rejoin after forgetting and rebooting")
if len(sys.argv) > 1:
    again = read(sys.argv[1])
    before, sep, after = again.partition(" SNAP OK ")
    assert sep and join not in before and ack not in before
    ordered(after, touch, join, ack)
    print("No association before the new selection, manual rejoin passed")

if len(sys.argv) > 2:
    final = read(sys.argv[2])
    ordered(final, join, ack, touch)
    assert up in final
    print("Final 5 GHz automatic connection passed")
