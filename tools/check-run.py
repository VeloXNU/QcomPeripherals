"""Summarize association and station events without printing network identities."""

import json, re, sys
from pathlib import Path

folder = Path(sys.argv[1])
text = (folder / "usb-kernel.log").read_text(errors="replace")
if (folder / "evidence.json").is_file():
    if json.loads((folder / "evidence.json").read_text()).get("panic"):
        raise SystemExit("panic recorded")
events = re.compile(
    r"wifi-net: (?:join finished: module result (?P<joined>-?\d+)|power set (?P<power>[01])|scan request: .*?, (?P<scan>\d+) networks held|dhcp in type 5 xid (?P<lease>[a-f0-9]+))|wifi: link freq (?P<freq>\d+)"
)
seen = set()
for m in events.finditer(text):
    k, v = m.lastgroup, m[m.lastgroup]
    if k == "lease":
        if v in seen:
            continue
        seen.add(v)
        print("DHCP ACK")
    elif k == "freq":
        print(v, "MHz")
    elif k == "joined":
        print("join result", v)
    elif k == "power":
        print("radio", "on" if int(v) else "off")
    elif k == "scan":
        print("scan cache", v)
