"""Compare the staged iOS 18 service tree with the final, packed test image."""
import argparse
from hashlib import sha256
from pathlib import Path
from test_bt_addon18 import read_addon


def verify(payloads, service):
    files = read_addon(payloads)
    prefix = "nt01-wifi/"
    programs = {f"bin/{item.name}" for item in (service / "bin").iterdir() if item.is_file()}
    if "bin/unixnu-wpa_supplicant" not in programs:
        raise ValueError("Missing network supplicant")
    actual = {name[len(prefix):] for name in files if name.startswith(prefix + "bin/")}
    if actual != programs:
        raise ValueError(f"Service program mismatch: {sorted(actual ^ programs)}")
    config = {"xpc/launchd.plist", "xpc/launchd.plist.sig",
              "daemons/org.unixnu.wifi.supplicant.plist", "etc/wifi/wpa_supplicant.conf"}
    for name in sorted(programs | config):
        mode, raw = files[prefix + name]
        if mode != (0o755 if name in programs else 0o644) or raw != (service / name).read_bytes():
            raise ValueError(f"Staged service differs from image: {name}")
        print(sha256(raw).hexdigest(), name)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("payloads", type=Path)
    parser.add_argument("service", type=Path)
    args = parser.parse_args()
    verify(args.payloads, args.service)
