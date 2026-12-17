"""Check the two controllers separately from user-space Bluetooth pairing."""
from pathlib import Path
import json
import re
import sys

folder = Path(__file__).resolve().parents[2] / "nt01-ipados18/hw/artifacts/qvanise" / sys.argv[1]
assert json.loads((folder / "evidence.json").read_text())["panic"] is False
log = (folder / "usb-kernel.log").read_text(errors="replace")
assert "QW_WIFI_POWER complete=22" in log
assert re.search(r"QW_BT ready en=1 err=0 .*?baud=3200000 fw=\S+ owners=3\b", log)
assert "ctl_register com.apple.uart.sk.bluetooth error=0" in log
assert "QW_BT ready en=0" not in log
print("Controller firmware, UART registration and shared rail votes passed")
first, sep, after = log.partition(" TOUCH OK ")
assert sep and "wifi-net: join finished: module result 0" in first
assert "wifi-net: dhcp in type 5 xid" in first
assert "wifi: link freq 5" in after
assert "wifi-net: arp in op 2" in log and "wifi-net: arp out op 2" in log
print("Automatic join, DHCP, 5 GHz and two-way ARP passed")
exits = set(re.findall(r"[a-z]+-exit: bluetoothd\[(\d+)\] status 0xb", log))
print(f"bluetoothd abnormal exits (unique PIDs): {len(exits)}")
if exits:
    print("System Bluetooth unavailable. Controller success does not qualify pairing.")
    if "--require-daemon" in sys.argv:
        sys.exit(1)
if "--toggle" in sys.argv:
    remaining = after
    for event in ("wifi-net: power set 0", "wifi-net: power set 1",
                  "wifi-net: join finished: module result 0",
                  "wifi-net: dhcp in type 5 xid", "wifi: link freq 5"):
        _, found, remaining = remaining.partition(event)
        assert found, event
    print("Settings Wi-Fi toggle and second 5 GHz DHCP connection passed")
